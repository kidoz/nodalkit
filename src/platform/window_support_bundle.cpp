#include <filesystem>
#include <fstream>
#include <ios>
#include <nk/debug/diagnostics.h>
#include <nk/foundation/result.h>
#include <nk/platform/window_inspector.h>
#include <string>
#include <string_view>
#include <system_error>

namespace nk {
namespace {

// Allowlist structural fields so new diagnostic strings stay local by default.
WidgetDebugNode structure_only(const WidgetDebugNode& source) {
    WidgetDebugNode node;
    node.type_name = source.tree_path.empty() ? "Window" : "Widget";
    node.tree_path = source.tree_path;
    node.accessible_role = source.accessible_role;
    node.allocation = source.allocation;
    node.visible = source.visible;
    node.sensitive = source.sensitive;
    node.focusable = source.focusable;
    node.focused = source.focused;
    node.state_flags = source.state_flags;
    node.hotspot_counters = source.hotspot_counters;
    for (const auto& child : source.children) {
        node.children.push_back(structure_only(child));
    }
    return node;
}

Result<void> write_artifact(const std::filesystem::path& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary);
    out << data;
    out.close();
    if (!out) {
        return Unexpected("Could not save " + path.filename().string());
    }
    return {};
}

} // namespace

Result<void> WindowInspector::save_support_bundle(std::string_view directory_path) const {
    const std::filesystem::path dir(directory_path);
    std::error_code error;
    // Never mix files from a previous full capture with a support export.
    if (dir.empty() || !std::filesystem::create_directories(dir, error)) {
        return Unexpected(std::string("Support export requires a new directory"));
    }
    if (auto result = write_artifact(dir / "widget_tree.json",
                                     format_widget_debug_json(structure_only(debug_tree())));
        !result) {
        return result;
    }
    // The frame artifact encodes counters and timings only. Exclude runtime
    // events, whose source labels and details are supplied by application code.
    const auto frames = debug_frame_history();
    if (auto result = write_artifact(dir / "frame_diagnostics.json",
                                     format_frame_diagnostics_artifact_json(frames));
        !result) {
        return result;
    }
    return write_artifact(dir / "frame_trace.json", format_frame_diagnostics_trace_json(frames));
}

} // namespace nk
