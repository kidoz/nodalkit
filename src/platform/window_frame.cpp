#include "window_impl.h"
#ifdef __APPLE__
#include "macos/macos_backend.h"
#elif defined(__linux__)
#include "linux/wayland_backend.h"
#endif
#include <cmath>
#include <limits>
#include <nk/platform/application.h>
#include <nk/render/render_node.h>

namespace nk {

namespace {

[[nodiscard]] bool rect_is_empty(Rect rect) {
    return rect.width <= 0.0F || rect.height <= 0.0F;
}

[[nodiscard]] Rect intersect_rect(Rect lhs, Rect rhs) {
    const float x0 = std::max(lhs.x, rhs.x);
    const float y0 = std::max(lhs.y, rhs.y);
    const float x1 = std::min(lhs.right(), rhs.right());
    const float y1 = std::min(lhs.bottom(), rhs.bottom());
    return {
        x0,
        y0,
        std::max(0.0F, x1 - x0),
        std::max(0.0F, y1 - y0),
    };
}

[[nodiscard]] bool rects_overlap_or_touch(Rect lhs, Rect rhs) {
    return lhs.x <= rhs.right() && lhs.right() >= rhs.x && lhs.y <= rhs.bottom() &&
           lhs.bottom() >= rhs.y;
}

[[nodiscard]] Rect union_rect(Rect lhs, Rect rhs) {
    const float x0 = std::min(lhs.x, rhs.x);
    const float y0 = std::min(lhs.y, rhs.y);
    const float x1 = std::max(lhs.right(), rhs.right());
    const float y1 = std::max(lhs.bottom(), rhs.bottom());
    return {
        x0,
        y0,
        std::max(0.0F, x1 - x0),
        std::max(0.0F, y1 - y0),
    };
}

[[nodiscard]] std::vector<Rect> collect_damage_regions(std::span<Widget* const> widgets,
                                                       Size viewport) {
    const Rect viewport_rect{0.0F, 0.0F, viewport.width, viewport.height};
    std::vector<Rect> merged;
    merged.reserve(widgets.size());

    auto append_damage = [&](Rect damage) {
        if (rect_is_empty(damage)) {
            return;
        }

        bool merged_existing = false;
        for (auto& existing : merged) {
            if (rects_overlap_or_touch(existing, damage)) {
                existing = union_rect(existing, damage);
                merged_existing = true;
                break;
            }
        }

        if (!merged_existing) {
            merged.push_back(damage);
        }
    };

    for (auto* widget : widgets) {
        if (widget == nullptr || !widget->is_visible()) {
            continue;
        }

        for (const auto& damage : widget->debug_damage_regions()) {
            append_damage(intersect_rect(damage, viewport_rect));
        }
        for (const auto& preserved : widget->debug_preserved_damage_regions()) {
            append_damage(intersect_rect(preserved, viewport_rect));
        }
        if (widget->debug_has_previous_allocation()) {
            append_damage(intersect_rect(widget->debug_previous_allocation(), viewport_rect));
        }
    }

    for (std::size_t outer = 0; outer < merged.size(); ++outer) {
        for (std::size_t inner = outer + 1; inner < merged.size();) {
            if (rects_overlap_or_touch(merged[outer], merged[inner])) {
                merged[outer] = union_rect(merged[outer], merged[inner]);
                merged.erase(merged.begin() + static_cast<std::ptrdiff_t>(inner));
            } else {
                ++inner;
            }
        }
    }

    return merged;
}

void append_damage_region(std::vector<Rect>& merged, Rect damage) {
    if (rect_is_empty(damage)) {
        return;
    }

    bool merged_existing = false;
    for (auto& existing : merged) {
        if (rects_overlap_or_touch(existing, damage)) {
            existing = union_rect(existing, damage);
            merged_existing = true;
            break;
        }
    }

    if (!merged_existing) {
        merged.push_back(damage);
    }
}

void collect_layout_damage_regions_recursive(const Widget* widget,
                                             Rect viewport_rect,
                                             std::vector<Rect>& merged) {
    if (widget == nullptr || !widget->is_visible()) {
        return;
    }

    if (widget->debug_has_previous_allocation() &&
        widget->allocation() != widget->debug_previous_allocation()) {
        append_damage_region(merged, intersect_rect(widget->allocation(), viewport_rect));
        append_damage_region(merged,
                             intersect_rect(widget->debug_previous_allocation(), viewport_rect));
    }

    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            collect_layout_damage_regions_recursive(child.get(), viewport_rect, merged);
        }
    }
}

[[nodiscard]] std::vector<Rect> collect_frame_damage_regions(std::span<Widget* const> dirty_widgets,
                                                             const std::shared_ptr<Widget>& root,
                                                             Size viewport,
                                                             bool had_layout) {
    auto merged = collect_damage_regions(dirty_widgets, viewport);
    if (!had_layout) {
        return merged;
    }

    const Rect viewport_rect{0.0F, 0.0F, viewport.width, viewport.height};
    collect_layout_damage_regions_recursive(root.get(), viewport_rect, merged);

    for (std::size_t outer = 0; outer < merged.size(); ++outer) {
        for (std::size_t inner = outer + 1; inner < merged.size();) {
            if (rects_overlap_or_touch(merged[outer], merged[inner])) {
                merged[outer] = union_rect(merged[outer], merged[inner]);
                merged.erase(merged.begin() + static_cast<std::ptrdiff_t>(inner));
            } else {
                ++inner;
            }
        }
    }

    return merged;
}

void append_preserved_damage_regions(std::vector<Rect>& merged,
                                     std::span<const Rect> preserved,
                                     Rect viewport_rect) {
    for (const auto& rect : preserved) {
        append_damage_region(merged, intersect_rect(rect, viewport_rect));
    }
}

void append_unique_reason(std::vector<FrameRequestReason>& reasons, FrameRequestReason reason) {
    if (std::find(reasons.begin(), reasons.end(), reason) == reasons.end()) {
        reasons.push_back(reason);
    }
}

void accumulate_widget_hotspot_counters(WidgetHotspotCounters& total,
                                        const WidgetHotspotCounters& value) {
    total.measure_count += value.measure_count;
    total.allocate_count += value.allocate_count;
    total.snapshot_count += value.snapshot_count;
    total.text_measure_count += value.text_measure_count;
    total.image_snapshot_count += value.image_snapshot_count;
    total.model_sync_count += value.model_sync_count;
    total.model_row_materialize_count += value.model_row_materialize_count;
    total.model_row_reuse_count += value.model_row_reuse_count;
    total.model_row_dispose_count += value.model_row_dispose_count;
}

WidgetHotspotCounters collect_widget_hotspot_totals(const Widget* widget) {
    WidgetHotspotCounters total;
    if (widget == nullptr) {
        return total;
    }

    accumulate_widget_hotspot_counters(total, widget->debug_hotspot_counters());
    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            accumulate_widget_hotspot_counters(total, collect_widget_hotspot_totals(child.get()));
        }
    }
    return total;
}

std::size_t count_widgets_recursive(const Widget* widget) {
    if (widget == nullptr) {
        return 0;
    }

    std::size_t count = 1;
    for (const auto& child : widget->children()) {
        if (child != nullptr) {
            count += count_widgets_recursive(child.get());
        }
    }
    return count;
}

std::size_t count_render_nodes_recursive(const RenderNode* node) {
    if (node == nullptr) {
        return 0;
    }

    std::size_t count = 1;
    for (const auto& child : node->children()) {
        if (child != nullptr) {
            count += count_render_nodes_recursive(child.get());
        }
    }
    return count;
}

} // namespace

void Window::Impl::mark_dirty(Widget* widget) {
    auto& widgets = dirty_widgets;
    if (widget == nullptr) {
        return;
    }
    if (std::find(widgets.begin(), widgets.end(), widget) == widgets.end()) {
        widgets.push_back(widget);
    }
}

void Window::perform_window_layout(Rect content_area) {
    if (impl_->child == nullptr) {
        return;
    }

    const auto constraints = Constraints::tight(content_area.size());
    (void)impl_->child->measure_for_diagnostics(constraints);
    impl_->child->allocate(content_area);
    for (auto& overlay : impl_->overlays) {
        if (overlay.widget != nullptr && overlay.widget->is_visible()) {
            overlay.widget->allocate(content_area);
        }
    }
    impl_->needs_layout = false;
}

void Window::request_frame() {
    request_frame(FrameRequestReason::Manual);
}

void Window::request_frame(FrameRequestReason reason) {
    if (!impl_->visible) {
        return;
    }

    append_unique_reason(impl_->pending_frame_reasons, reason);
    if (impl_->frame_pending) {
        return;
    }
    impl_->frame_pending = true;
    impl_->pending_frame_requested_at = std::chrono::steady_clock::now();

    auto* app = Application::instance();
    if (!app) {
        impl_->frame_pending = false;
        impl_->pending_frame_reasons.clear();
        return;
    }

    const auto post_frame = [app](std::function<void()> callback, NativeSurface* surface) {
        (void)surface;
#ifdef __APPLE__
        if (surface != nullptr && app->has_platform_backend()) {
            if (auto* backend = dynamic_cast<MacosBackend*>(&app->platform_backend());
                backend != nullptr && backend->schedule_frame(*surface, callback)) {
                return;
            }
        }
#endif
#ifdef __linux__
        if (surface != nullptr && app->has_platform_backend()) {
            if (auto* backend = dynamic_cast<WaylandBackend*>(&app->platform_backend());
                backend != nullptr && backend->schedule_frame(*surface, callback)) {
                return;
            }
        }
#endif
        (void)app->event_loop().post(std::move(callback), "window.request-frame");
    };
    post_frame(
        [this, alive = impl_->alive] {
            // The Window may have been destroyed between posting and running this
            // task; bail before touching the freed Impl.
            if (!alive || !*alive) {
                return;
            }
            impl_->frame_pending = false;

            if (!impl_->visible || !impl_->child) {
                impl_->pending_frame_reasons.clear();
                return;
            }

            using Clock = std::chrono::steady_clock;
            auto elapsed_ms = [](Clock::time_point start, Clock::time_point end) {
                return std::chrono::duration<double, std::milli>(end - start).count();
            };

            const auto sz = size();
            const float scale_factor =
                impl_->surface != nullptr ? impl_->surface->scale_factor() : 1.0F;
            constexpr double kMaxFramebufferBytes = 512.0 * 1024.0 * 1024.0;
            const double normalized_scale =
                std::isfinite(scale_factor) && scale_factor > 0.0F ? scale_factor : 1.0;
            const double framebuffer_width = sz.width * normalized_scale;
            const double framebuffer_height = sz.height * normalized_scale;
            if (!std::isfinite(framebuffer_width) || !std::isfinite(framebuffer_height) ||
                framebuffer_width > std::numeric_limits<int>::max() ||
                framebuffer_height > std::numeric_limits<int>::max() ||
                (framebuffer_width > 0.0 && framebuffer_height > 0.0 &&
                 framebuffer_width * framebuffer_height * 4.0 > kMaxFramebufferBytes)) {
                impl_->pending_frame_reasons.clear();
                return;
            }
            const auto content_area = impl_->content_area(sz);
#ifdef __linux__
            if (impl_->surface != nullptr && impl_->renderer != nullptr &&
                impl_->renderer->backend() == RendererBackend::Vulkan) {
                if (auto* application = Application::instance();
                    application != nullptr && application->has_platform_backend()) {
                    if (auto* backend =
                            dynamic_cast<WaylandBackend*>(&application->platform_backend())) {
                        backend->prepare_frame(*impl_->surface);
                    }
                }
            }
#endif
            FrameDiagnostics frame;
            frame.frame_id = impl_->next_frame_id++;
            frame.logical_viewport = sz;
            frame.scale_factor = scale_factor;
            frame.had_layout = impl_->needs_layout;
            const auto frame_start = Clock::now();
            frame.requested_at_ms =
                elapsed_ms(impl_->diagnostics_origin, impl_->pending_frame_requested_at);
            frame.started_at_ms = elapsed_ms(impl_->diagnostics_origin, frame_start);
            frame.queue_delay_ms = elapsed_ms(impl_->pending_frame_requested_at, frame_start);
            frame.redraw_request_count = impl_->redraw_request_count;
            frame.layout_request_count = impl_->layout_request_count;
            frame.dirty_widget_count = impl_->dirty_widgets.size();
            frame.request_reasons = impl_->pending_frame_reasons;
            if (impl_->child != nullptr) {
                impl_->child->reset_debug_hotspot_counters_recursive();
                for (auto& overlay : impl_->overlays) {
                    if (overlay.widget != nullptr) {
                        overlay.widget->reset_debug_hotspot_counters_recursive();
                    }
                }
            }

            if (impl_->debug_overlay_flags != DebugOverlayFlags::None) {
                frame.widget_count = count_widgets_recursive(impl_->child.get());
                for (const auto& overlay : impl_->overlays) {
                    if (overlay.widget != nullptr) {
                        frame.widget_count += count_widgets_recursive(overlay.widget.get());
                    }
                }
            }

            // 1. Layout pass.
            if (impl_->needs_layout) {
                const auto layout_start = Clock::now();
                perform_window_layout(content_area);
                frame.layout_ms = elapsed_ms(layout_start, Clock::now());
            }

            // 2. Snapshot pass.
            const auto snapshot_start = Clock::now();
            auto root_node = build_window_debug_render_tree(sz, content_area);
            frame.snapshot_ms = elapsed_ms(snapshot_start, Clock::now());
            frame.widget_hotspot_totals = collect_widget_hotspot_totals(impl_->child.get());
            for (const auto& overlay : impl_->overlays) {
                if (overlay.widget != nullptr) {
                    accumulate_widget_hotspot_counters(
                        frame.widget_hotspot_totals,
                        collect_widget_hotspot_totals(overlay.widget.get()));
                }
            }
            if (root_node) {
                frame.render_snapshot = build_render_snapshot(*root_node);
                if (impl_->debug_overlay_flags != DebugOverlayFlags::None) {
                    frame.render_node_count = count_render_nodes_recursive(root_node.get());
                    frame.render_snapshot_node_count =
                        count_render_snapshot_nodes(frame.render_snapshot);
                }
            }

            auto damage_regions = collect_frame_damage_regions(
                impl_->dirty_widgets, impl_->child, sz, frame.had_layout);
            const Rect viewport_rect{0.0F, 0.0F, sz.width, sz.height};
            append_preserved_damage_regions(
                damage_regions, impl_->preserved_overlay_damage_regions, viewport_rect);
            if (frame.had_layout) {
                for (const auto& overlay : impl_->overlays) {
                    if (overlay.widget != nullptr) {
                        collect_layout_damage_regions_recursive(
                            overlay.widget.get(), viewport_rect, damage_regions);
                    }
                }
                // Layout-bearing frames are not safe candidates for localized redraw.
                // Child allocations and clips may have shifted, so promote them to a
                // full render/present instead of replaying stale pre-layout damage.
                damage_regions.clear();
            }

            // 3. Render pass.
            const auto render_start = Clock::now();
            if (impl_->renderer == nullptr) {
                impl_->renderer = create_renderer(RendererBackend::Software);
                if (impl_->renderer != nullptr && impl_->text_shaper) {
                    impl_->renderer->set_text_shaper(impl_->text_shaper.get());
                }
            }
            if (impl_->renderer == nullptr) {
                impl_->pending_frame_reasons.clear();
                return;
            }
            impl_->renderer->begin_frame(sz, scale_factor);
            impl_->renderer->set_damage_regions(damage_regions);
            if (root_node) {
                impl_->renderer->render(*root_node);
            }
            impl_->renderer->end_frame();
            frame.render_hotspot_counters = impl_->renderer->last_hotspot_counters();
            frame.render_ms = elapsed_ms(render_start, Clock::now());

            // 4. Present pass.
            const auto present_start = Clock::now();
            if (impl_->surface && impl_->renderer != nullptr) {
                impl_->renderer->present(*impl_->surface);
                frame.render_hotspot_counters = impl_->renderer->last_hotspot_counters();
            }
            frame.present_ms = elapsed_ms(present_start, Clock::now());
            frame.total_ms = elapsed_ms(frame_start, Clock::now());
            frame.performance_marker = classify_frame_time(frame.total_ms);
            frame.budget_overrun_ms = std::max(0.0, frame.total_ms - frame_budget_ms());

            impl_->record_frame(std::move(frame));
            inspector().sync_debug_selected_render_path();
            impl_->pending_frame_reasons.clear();
            for (auto* widget : impl_->dirty_widgets) {
                if (widget != nullptr) {
                    widget->clear_queued_redraw_regions();
                    widget->clear_preserved_damage_regions();
                }
            }
            impl_->preserved_overlay_damage_regions.clear();
            impl_->dirty_widgets.clear();
            impl_->redraw_request_count = 0;
            impl_->layout_request_count = 0;
        },
        impl_->surface.get());
}

void Window::invalidate_layout() {
    impl_->needs_layout = true;
    ++impl_->layout_request_count;
    request_frame(FrameRequestReason::LayoutInvalidation);
}

// Dirty-frame bookkeeping holds raw Widget* for redraw coalescing; widgets that
// queue a redraw and die before the next frame would otherwise dangle here and
// be dereferenced by collect_damage_regions().
void Window::purge_dirty_widget(Widget& widget) {
    if (impl_ == nullptr || impl_->window_destroying) {
        return;
    }
    std::erase(impl_->dirty_widgets, &widget);
}

void Window::note_widget_redraw_request(Widget& widget) {
    if (impl_->focused_widget == &widget && impl_->surface != nullptr) {
        impl_->surface->text_input_state_changed();
    }
    impl_->mark_dirty(&widget);
    ++impl_->redraw_request_count;
    request_frame(FrameRequestReason::WidgetRedraw);
}

void Window::note_widget_layout_request(Widget& widget) {
    impl_->mark_dirty(&widget);
    ++impl_->layout_request_count;
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::WidgetLayout);
}

} // namespace nk
