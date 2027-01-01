#include "window_impl.h"
#ifdef __APPLE__
#include "macos/macos_backend.h"
#endif
#include <cmath>
#include <cstdlib>
#include <nk/foundation/logging.h>
#include <nk/platform/application.h>

namespace nk {

namespace {

std::optional<RendererBackend> parse_renderer_backend_override(std::string_view value) {
    if (value == "software") {
        return RendererBackend::Software;
    }
    if (value == "d3d11" || value == "direct3d11" || value == "dx11") {
        return RendererBackend::D3D11;
    }
    if (value == "d3d12" || value == "direct3d12" || value == "dx12") {
        return RendererBackend::D3D12;
    }
    if (value == "metal") {
        return RendererBackend::Metal;
    }
    if (value == "opengl" || value == "open_gl" || value == "gl") {
        return RendererBackend::OpenGL;
    }
    if (value == "vulkan" || value == "vk") {
        return RendererBackend::Vulkan;
    }
    return std::nullopt;
}

std::optional<RendererBackend> renderer_backend_override_from_environment() {
    const char* env = std::getenv("NK_RENDERER_BACKEND");
    if (env == nullptr || *env == '\0') {
        return std::nullopt;
    }

    const auto requested = parse_renderer_backend_override(env);
    if (!requested.has_value()) {
        NK_LOG_WARN(
            "Window",
            "Ignoring unknown NK_RENDERER_BACKEND override; expected software, d3d11, d3d12, "
            "metal, opengl, or vulkan");
        return std::nullopt;
    }

    return requested;
}

RendererBackend select_renderer_backend(const NativeSurface* surface) {
    const auto support =
        surface != nullptr ? surface->renderer_backend_support() : RendererBackendSupport{};
    if (const auto override_backend = renderer_backend_override_from_environment();
        override_backend.has_value()) {
        const auto backend = *override_backend;
        if (!renderer_backend_supported(support, backend)) {
            NK_LOG_WARN("Window",
                        "Requested renderer backend is not supported by the active surface; "
                        "falling back to automatic selection");
        } else {
            if (!renderer_backend_available(backend)) {
                NK_LOG_WARN("Window",
                            "Requested renderer backend bypasses normal availability checks; "
                            "treating it as an experimental override");
            }
            return backend;
        }
    }

    constexpr RendererBackend preferred_backends[] = {
#if defined(_WIN32)
        RendererBackend::D3D11,
        RendererBackend::D3D12,
#endif
        RendererBackend::Metal,
        RendererBackend::Vulkan,
        RendererBackend::OpenGL,
        RendererBackend::Software,
    };
    for (const auto backend : preferred_backends) {
        if (renderer_backend_supported(support, backend) && renderer_backend_available(backend)) {
            return backend;
        }
    }
    return RendererBackend::Software;
}

} // namespace

Window::Window(WindowConfig config) : impl_(std::make_unique<Impl>()) {
    impl_->config = std::move(config);
    impl_->renderer = create_renderer(RendererBackend::Software);
    impl_->text_shaper = TextShaper::create();
    if (impl_->renderer != nullptr && impl_->text_shaper) {
        impl_->renderer->set_text_shaper(impl_->text_shaper.get());
    }
    if (auto* app = Application::instance(); app != nullptr) {
        // Seed the shaper with the platform-configured default font families so
        // the generic "System"/"monospace" families resolve to the GNOME UI font
        // (e.g. Adwaita Sans) rather than fontconfig's generic sans-serif.
        impl_->system_preferences = app->system_preferences();
        apply_system_font_preferences_to_shaper(impl_->system_preferences);

        // System preferences (color-scheme, contrast, motion, accent color, text scale) can change
        // at any time. The Application already re-resolves Theme::active() before emitting this
        // signal; the Window's job is to force a layout pass (text scale may shift metrics) and a
        // full redraw so every widget reads from the new theme.
        impl_->system_preferences_subscription = ScopedConnection(
            app->on_system_preferences_changed().connect([this](const SystemPreferences& prefs) {
                impl_->system_preferences = prefs;
                apply_system_font_preferences_to_shaper(prefs);
                impl_->needs_layout = true;
                request_frame(FrameRequestReason::SystemPreferencesChanged);
            }));
        impl_->theme_selection_subscription = ScopedConnection(
            app->on_theme_selection_changed().connect([this](const ThemeSelection&) {
                // Density and font changes affect geometry as well as pixels.
                // A layout frame also invalidates cached snapshots and damage.
                invalidate_layout();
            }));
    }
    NK_LOG_DEBUG("Window", "Window created");
}

Window::~Window() {
    if (impl_) {
        *impl_->alive = false;
#ifdef __APPLE__
        if (auto* app = Application::instance(); app != nullptr && app->has_platform_backend()) {
            if (auto* backend = dynamic_cast<MacosBackend*>(&app->platform_backend());
                backend != nullptr && impl_->surface != nullptr) {
                backend->cancel_frames(*impl_->surface);
            }
        }
#endif
        // Tear the widget tree and overlays down here, while impl_ is still
        // alive: widget destructors purge dirty-list bookkeeping through this
        // Window. Once the impl_ member's own destruction starts, unique_ptr
        // nulls it before ~Impl runs, and purge must tolerate that instead.
        impl_->window_destroying = true;
        impl_->focused_widget = nullptr;
        impl_->hovered_widget = nullptr;
        impl_->pressed_widget = nullptr;
        auto overlays = std::move(impl_->overlays);
        if (auto root = std::move(impl_->child)) {
            root->set_host_window(nullptr);
        }
        for (auto& overlay : overlays) {
            if (overlay.widget) {
                overlay.widget->set_host_window(nullptr);
            }
        }
    }
    NK_LOG_DEBUG("Window", "Window destroyed");
}

void Window::set_title(std::string_view title) {
    impl_->config.title = std::string(title);
    if (impl_->surface) {
        impl_->surface->set_title(title);
    }
}

std::string_view Window::title() const {
    return impl_->config.title;
}

void Window::resize(int width, int height) {
    impl_->config.width = width;
    impl_->config.height = height;
    if (impl_->surface) {
        impl_->surface->resize(width, height);
    }
    impl_->needs_layout = true;
    const auto alive = impl_->alive;
    impl_->resize_signal.emit(width, height);
    if (*alive) {
        request_frame(FrameRequestReason::Resize);
    }
}

bool Window::is_resizable() const {
    return impl_->config.resizable;
}

Size Window::size() const {
    if (impl_->surface) {
        return impl_->surface->size();
    }
    return {static_cast<float>(impl_->config.width), static_cast<float>(impl_->config.height)};
}

float Window::scale_factor() const {
    return impl_->surface != nullptr ? impl_->surface->scale_factor() : 1.0F;
}

Size Window::framebuffer_size() const {
    if (impl_->surface != nullptr) {
        return impl_->surface->framebuffer_size();
    }
    const auto logical = size();
    const auto scale = scale_factor();
    return {
        std::round(logical.width * scale),
        std::round(logical.height * scale),
    };
}

void Window::set_child(std::shared_ptr<Widget> child) {
    if (impl_->window_destroying || (child && impl_->child == child)) {
        return;
    }
    if (child) {
        child->require_detached();
    }

    // An explicit clear during a detach supersedes the pending replacement,
    // even while the old root is already out of the input scope.
    const auto revision = ++impl_->child_revision;
    if (!child && !impl_->child) {
        return;
    }
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::ChildChanged);
    const auto alive = impl_->alive;
    if (auto old = std::move(impl_->child)) {
        old->set_host_window(nullptr);
    }
    if (!*alive || revision != impl_->child_revision) {
        return;
    }
    if (child && !child->parent() && !child->host_window()) {
        impl_->child = child;
        child->set_host_window(this);
    }
}

Widget* Window::child() const {
    return impl_->child.get();
}

void Window::present() {
    // Create native surface if we have a platform backend.
    const bool surface_was_null = impl_->surface == nullptr;
    if (!impl_->surface) {
        auto* app = Application::instance();
        if (app && app->has_platform_backend()) {
            // Seed the Wayland app_id from the application config so the compositor
            // can group windows and match a .desktop entry. A caller-provided value
            // (e.g. for a window belonging to a different app) takes precedence.
            if (impl_->config.app_id.empty()) {
                impl_->config.app_id = std::string(app->app_id());
            }
            impl_->surface = app->platform_backend().create_surface(impl_->config, *this);
        }
    }
#ifdef __APPLE__
    // Host callbacks can measure text before the first frame is scheduled.
    if (impl_->text_shaper) {
        impl_->text_shaper->set_scale_factor(scale_factor());
    }
#endif
    if (surface_was_null && impl_->surface && impl_->native_toolbar.has_value()) {
        impl_->surface->set_native_toolbar(&*impl_->native_toolbar);
        sync_native_toolbar_state();
    }

    const auto preferred_backend = select_renderer_backend(impl_->surface.get());
    if (impl_->renderer == nullptr || impl_->renderer->backend() != preferred_backend) {
        auto renderer = create_renderer(preferred_backend);
        if (renderer == nullptr) {
            renderer = create_renderer(RendererBackend::Software);
        }
        if (renderer != nullptr) {
            if (impl_->text_shaper) {
                renderer->set_text_shaper(impl_->text_shaper.get());
            }
            if (impl_->surface == nullptr || renderer->attach_surface(*impl_->surface)) {
                impl_->renderer = std::move(renderer);
            }
        }
    } else if (impl_->renderer != nullptr && impl_->surface != nullptr) {
        (void)impl_->renderer->attach_surface(*impl_->surface);
    }

    impl_->visible = true;

    if (impl_->surface) {
        impl_->surface->show();
        impl_->surface->set_cursor_shape(impl_->current_cursor_shape);
    }

    impl_->needs_layout = true;
    request_frame(FrameRequestReason::Present);
    if (impl_->child) {
        impl_->child->dispatch_host_window_notice();
    }

    NK_LOG_INFO("Window", "Window presented");
}

void Window::hide() {
    impl_->visible = false;
    if (impl_->surface) {
        impl_->surface->hide();
    }
    if (impl_->child) {
        impl_->child->dispatch_host_window_notice();
    }
}

void Window::close() {
    // A close handler may drop the last Window reference; ~Window clears the
    // alive token before freeing impl_, so re-check it before touching members
    // again instead of using a dangling impl_.
    const auto alive = impl_->alive;
    impl_->close_requested.emit();
    if (!*alive) {
        return;
    }
    hide();
}

void Window::request_close() {
    const auto alive = impl_->alive;
    if (impl_->close_policy && !impl_->close_policy()) {
        NK_LOG_INFO("Window", "Close request vetoed by close policy");
        return;
    }
    if (*alive) {
        close();
    }
}

void Window::set_close_policy(std::function<bool()> policy) {
    impl_->close_policy = std::move(policy);
}

bool Window::is_visible() const {
    return impl_->visible;
}

bool Window::is_focused() const {
    return impl_->window_focused;
}

void Window::set_fullscreen(bool fullscreen) {
    if (impl_->surface) {
        impl_->surface->set_fullscreen(fullscreen);
    }
}

bool Window::is_fullscreen() const {
    if (impl_->surface) {
        return impl_->surface->is_fullscreen();
    }
    return false;
}

void Window::minimize() {
    if (impl_->surface) {
        impl_->surface->minimize();
    }
}

void Window::toggle_maximize() {
    if (impl_->surface) {
        impl_->surface->toggle_maximize();
    }
}

bool Window::is_maximized() const {
    if (impl_->surface) {
        return impl_->surface->is_maximized();
    }
    return false;
}

bool Window::uses_client_side_decorations() const {
    if (impl_->surface) {
        return impl_->surface->uses_client_side_decorations();
    }
    return impl_->config.decorated && impl_->config.titlebar_style != TitlebarStyle::Regular;
}

void Window::set_titlebar_style(TitlebarStyle style) {
    if (impl_->config.titlebar_style == style) {
        return;
    }
    impl_->config.titlebar_style = style;
    if (impl_->surface) {
        impl_->surface->set_titlebar_style(style);
    }
    impl_->needs_layout = true;
    request_frame(FrameRequestReason::SystemPreferencesChanged);
}

TitlebarStyle Window::titlebar_style() const {
    return impl_->config.titlebar_style;
}

void Window::set_native_toolbar(NativeToolbarConfig config) {
    const auto can_activate = [this, alive = impl_->alive] {
        return *alive && !impl_->top_modal();
    };
    for (auto& item : config.items) {
        if (item.on_activate) {
            item.on_activate = [can_activate, activate = std::move(item.on_activate)] {
                if (can_activate()) {
                    activate();
                }
            };
        }
        if (item.on_search_submit) {
            item.on_search_submit =
                [can_activate, submit = std::move(item.on_search_submit)](std::string_view query) {
                    if (can_activate()) {
                        submit(query);
                    }
                };
        }
    }
    impl_->native_toolbar = std::move(config);
    if (impl_->surface) {
        impl_->surface->set_native_toolbar(&*impl_->native_toolbar);
        sync_native_toolbar_state();
    }
}

void Window::sync_native_toolbar_state() {
    if (impl_->surface) {
        impl_->surface->set_native_toolbar_blocked(impl_->top_modal() != nullptr);
    }
}

void Window::clear_native_toolbar() {
    if (!impl_->native_toolbar.has_value()) {
        return;
    }
    impl_->native_toolbar.reset();
    if (impl_->surface) {
        impl_->surface->set_native_toolbar(nullptr);
    }
}

bool Window::has_native_toolbar() const {
    return impl_->native_toolbar.has_value();
}

void Window::dispatch_window_event(const WindowEvent& event) {
    const auto alive = impl_->alive;
    auto set_hovered_widget = [this](Widget* widget) {
        if (impl_->hovered_widget == widget) {
            return;
        }

        if (impl_->hovered_widget != nullptr) {
            impl_->hovered_widget->set_state_flag(StateFlags::Hovered, false);
        }
        impl_->hovered_widget = widget;
        if (impl_->hovered_widget != nullptr) {
            impl_->hovered_widget->set_state_flag(StateFlags::Hovered, true);
        }
    };

    switch (event.type) {
    case WindowEvent::Type::Resize:
        impl_->config.width = event.width;
        impl_->config.height = event.height;
        impl_->needs_layout = true;
        impl_->resize_signal.emit(event.width, event.height);
        if (*alive) {
            request_frame(FrameRequestReason::Resize);
        }
        break;
    case WindowEvent::Type::ScaleFactorChanged:
#ifdef __APPLE__
        if (impl_->text_shaper) {
            impl_->text_shaper->set_scale_factor(event.scale_factor);
        }
        impl_->needs_layout = true;
#endif
        impl_->scale_factor_signal.emit(event.scale_factor);
        if (*alive) {
            request_frame(FrameRequestReason::ScaleFactorChanged);
        }
        break;
    case WindowEvent::Type::Close:
        request_close();
        break;
    case WindowEvent::Type::Expose:
        request_frame(FrameRequestReason::Expose);
        break;
    case WindowEvent::Type::NativeChromeChanged:
        impl_->needs_layout = true;
        impl_->window_state_changed_signal.emit();
        if (*alive) {
            request_frame(FrameRequestReason::Resize);
        }
        break;
    case WindowEvent::Type::FocusIn:
        impl_->window_focused = true;
        if (impl_->child) {
            impl_->child->remove_style_class("window-inactive");
        }
        restore_focus_or_first(impl_->pending_focus_restore);
        if (*alive) {
            request_frame(FrameRequestReason::Expose);
        }
        break;
    case WindowEvent::Type::FocusOut:
        set_hovered_widget(nullptr);
        impl_->current_cursor_shape = CursorShape::Default;
        if (impl_->surface != nullptr) {
            impl_->surface->set_cursor_shape(CursorShape::Default);
        }
        if (impl_->pressed_widget != nullptr) {
            impl_->pressed_widget->set_state_flag(StateFlags::Pressed, false);
            impl_->pressed_widget = nullptr;
        }
        if (impl_->focused_widget != nullptr) {
            impl_->pending_focus_restore = impl_->focused_widget->shared_from_this();
        }
        impl_->window_focused = false;
        if (impl_->child) {
            impl_->child->add_style_class("window-inactive");
        }
        impl_->key_state.fill(false);
        focus_widget(nullptr);
        if (*alive) {
            request_frame(FrameRequestReason::Expose);
        }
        break;
    }
}

NativeSurface* Window::native_surface() const {
    return impl_->surface.get();
}

RendererBackend Window::renderer_backend() const {
    return impl_->renderer != nullptr ? impl_->renderer->backend() : RendererBackend::Software;
}

TextShaper* Window::text_shaper() const {
    return impl_->text_shaper.get();
}

const SystemPreferences& Window::system_preferences() const {
    return impl_->system_preferences;
}

void Window::apply_system_font_preferences_to_shaper(const SystemPreferences& preferences) {
    if (impl_->text_shaper == nullptr) {
        return;
    }
    impl_->text_shaper->set_system_default_family(preferences.system_font_name.value_or(""), false);
    impl_->text_shaper->set_system_document_family(
        preferences.system_document_font_name.value_or(""));
    impl_->text_shaper->set_system_default_family(
        preferences.system_monospace_font_name.value_or(""), true);
}

bool Window::begin_system_move(std::uint32_t native_serial) {
    return impl_->surface != nullptr && impl_->surface->begin_system_move(native_serial);
}

Signal<>& Window::on_close_requested() {
    return impl_->close_requested;
}

Signal<int, int>& Window::on_resize() {
    return impl_->resize_signal;
}

Signal<float>& Window::on_scale_factor_changed() {
    return impl_->scale_factor_signal;
}

Signal<>& Window::on_window_state_changed() {
    return impl_->window_state_changed_signal;
}

} // namespace nk
