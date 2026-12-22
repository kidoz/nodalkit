// One process per backend and workload keeps windows, caches and memory measurements separate.
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <nk/model/abstract_list_model.h>
#include <nk/platform/application.h>
#include <nk/platform/window_inspector.h>
#include <nk/platform/windows_interop.h>
#include <nk/render/snapshot_context.h>
#include <nk/widgets/box.h>
#include <nk/widgets/canvas_widget.h>
#include <nk/widgets/label.h>
#include <nk/widgets/list_view.h>
#include <string>
#include <string_view>
#include <vector>
#include <windows.h>

// The process memory declarations require the Windows types above.
#include <psapi.h>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: nk_windows_renderer_benchmark <d3d11|d3d12|vulkan> "
                     "<text|scroll|localized-redraw|resize>\n";
        return 2;
    }
    const std::string_view backend = argv[1];
    const std::string_view workload = argv[2];
    if ((backend != "d3d11" && backend != "d3d12" && backend != "vulkan") ||
        _putenv_s("NK_RENDERER_BACKEND", argv[1]) != 0) {
        return 2;
    }
    nk::Application app(0, nullptr);
    app.set_system_preferences_observation_enabled(false);
    nk::Window window({.title = "NodalKit renderer benchmark", .width = 760, .height = 560});
    std::vector<std::shared_ptr<nk::Label>> labels;
    auto list = nk::ListView::create();
    auto canvas = nk::CanvasWidget::create();
    int step = 0;
    auto draw = canvas->on_draw().connect([&](nk::SnapshotContext& ctx, nk::Rect area) {
        ctx.add_color_rect(area, nk::Color::from_rgb(240, 240, 240));
        for (int i = 0; i < 140; ++i) {
            const auto color = i == 0 && step % 2 == 0 ? nk::Color::from_rgb(230, 120, 10)
                                                       : nk::Color::from_rgb(40, 100, 160);
            ctx.add_rounded_rect(
                {area.x + 12 + 48 * (i % 14), area.y + 12 + 48 * (i / 14), 36, 36}, color, 5);
        }
    });
    if (workload == "text") {
        auto box = nk::Box::create();
        for (int i = 0; i < 14; ++i) {
            labels.push_back(nk::Label::create());
            box->append(labels.back());
        }
        window.set_child(box);
    } else if (workload == "scroll") {
        std::vector<std::string> rows;
        for (int i = 0; i < 512; ++i) {
            rows.push_back("NodalKit list row " + std::to_string(i));
        }
        list->set_model(std::make_shared<nk::StringListModel>(std::move(rows)));
        list->set_row_height(24);
        window.set_child(list);
    } else if (workload == "localized-redraw" || workload == "resize") {
        window.set_child(canvas);
    } else {
        return 2;
    }
    window.present();
    if (!app.event_loop().poll() ||
        nk::renderer_backend_name(window.renderer_backend()) != backend) {
        std::cerr << "Unable to activate " << backend << '\n';
        return 1;
    }
    constexpr int warmup = 20;
    constexpr int samples = 100;
    std::vector<double> timings;
    int fallback = 0;
    RECT initial{};
    const auto hwnd = nk::window_hwnd(window);
    if (!GetClientRect(hwnd, &initial)) {
        return 1;
    }
    auto previous_width = initial.right;
    for (; step < warmup + samples; ++step) {
        const auto previous = window.inspector().last_frame_diagnostics().frame_id;
        if (workload == "text") {
            for (std::size_t i = 0; i < labels.size(); ++i) {
                labels[i]->set_text("Label " + std::to_string(i) + " updated for frame " +
                                    std::to_string(step));
            }
        } else if (workload == "scroll") {
            if (!list->handle_mouse_event(
                    {.type = nk::MouseEvent::Type::Scroll, .x = 100, .y = 100, .scroll_dy = -1})) {
                std::cerr << "List did not scroll\n";
                return 1;
            }
        } else if (workload == "resize") {
            window.resize(step % 2 == 0 ? 720 : 760, 560);
        } else {
            canvas->queue_redraw({10, 10, 40, 40});
        }
        (void)app.event_loop().poll();
        const auto& frame = window.inspector().last_frame_diagnostics();
        if (frame.frame_id == previous ||
            (workload == "localized-redraw" &&
             frame.render_hotspot_counters.damage_region_count == 0)) {
            std::cerr << "Missing frame or damage at step " << step << '\n';
            return 1;
        }
        if (workload == "resize") {
            RECT current{};
            if (!GetClientRect(hwnd, &current) || current.right == previous_width ||
                (step % 2 == 1 && current.right != initial.right)) {
                std::cerr << "Window did not resize at step " << step << '\n';
                return 1;
            }
            previous_width = current.right;
        }
        if (step < warmup) {
            continue;
        }
        timings.push_back(frame.total_ms);
        const auto path = frame.render_hotspot_counters.gpu_present_path;
        if (path == nk::GpuPresentPath::None || path == nk::GpuPresentPath::SoftwareDirect ||
            path == nk::GpuPresentPath::SoftwareUpload) {
            ++fallback;
        }
    }
    PROCESS_MEMORY_COUNTERS memory{};
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory))) {
        return 1;
    }
    std::sort(timings.begin(), timings.end());
    const auto percentile = [&](std::size_t percent) {
        return timings[(percent * timings.size() + 99) / 100 - 1];
    };
    std::cout << backend << '/' << workload << " pixels=" << initial.right << 'x' << initial.bottom
              << " scale=" << window.scale_factor() << " frames=" << samples
              << " p50_ms=" << percentile(50) << " p95_ms=" << percentile(95)
              << " peak_working_set_MiB="
              << static_cast<double>(memory.PeakWorkingSetSize) / 1048576.0
              << " fallback_frames=" << fallback << '\n';
    return fallback == samples ? 1 : 0;
}
