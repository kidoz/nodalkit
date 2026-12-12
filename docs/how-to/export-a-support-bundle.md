# Export a support bundle

Use a support export to share widget structure, frame metrics and timings.
Review any additional application logs or summaries before including them.
[Diagnostics facilities](../reference/diagnostics.md) describes the available
artifacts.

The showcase example exports a bundle from a menu action; see
[`examples/showcase/showcase_app.cpp`](../../examples/showcase/showcase_app.cpp).

## Start with a support export

Call `window.inspector().save_support_bundle(path)` with a **new directory**
under a location controlled by the user. An existing directory is rejected so
a previous screenshot or log cannot accidentally be included. Only share the
directory after the call succeeds.

```cpp
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>

nk::Result<void> export_support_bundle(nk::Window& window, std::string_view path) {
    return window.inspector().save_support_bundle(path);
}
```

The export contains three files. The [diagnostic readers](../reference/diagnostics.md)
can open them individually.

- `widget_tree.json` retains structure, geometry, roles, state and counters.
- `frame_diagnostics.json` contains frame timings and counters.
- `frame_trace.json` contains frame phases without application task labels.

The export omits application text, render snapshots and screenshots. Review
even structural data before sending it. If a screenshot is necessary, ask
the user to review the pixels before adding one with
`save_debug_screenshot_ppm_file()`. Review and redact application logs and
paths separately.

## Keep full captures local

`window.inspector().save_debug_bundle(directory)` still provides the full
capture for `nk_debug_bundle_view`. It includes screenshots, window titles,
ordinary editor values even on hidden pages, render details and task labels.
Treat it as private debugging data.

## Keep the files apart

- Keep NodalKit and app files namespaced. NodalKit's files use its own
  names; give yours distinct names (`cxbx.log`, `hle_coverage.json`) so
  nothing collides.
- Stream live logs through [`LogView`](../../include/nk/widgets/log_view.h)
  and review its `export_text()` output for private information before
  including any excerpts.
- Zip on export if you want a single artifact. NodalKit writes a directory
  and leaves archiving to the app.

## Follow a live log before exporting

For high-volume traces, feed lines into a `LogView` from your worker thread
via `EventLoop::post()`; see
[Launch and monitor external processes](launch-external-processes.md). The
view is append-only and virtualized, styles lines by `LogSeverity`, and
supports search, so "follow the HLE trace, filter to warnings, then export
the bundle" is a first-class flow.
