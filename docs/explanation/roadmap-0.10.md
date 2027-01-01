# Priorities for NodalKit 0.10.0

This proposal uses 0.9.1 as the compatibility baseline. The focus is predictable
desktop behavior when models change frequently. A release decision depends on
the checks below.

## What applications should see

| Priority | Behavior | Acceptance check |
| --- | --- | --- |
| 1. Row updates | Lists, grids and unsorted tables repaint the visible part of a changed range. A list factory replaces only affected delegates. | Change a visible row, an offscreen row and a row under a pending full redraw. Check damage, layout requests, child order and ownership. |
| 2. Accessible navigation | A change to the current item updates its accessible value. A model reset clears stale selection. | Verify keyboard navigation and value changes in the toolkit tree and with native clients on each desktop. |
| 3. Native event loops | Posted work and near timers take priority over the housekeeping wait on Wayland and Windows. | Check worker shutdown, nested entry rejection, reuse after shutdown and native wakeups. |
| 4. Rendering | Detect changes in frame cost and separate presentation delays from layout, snapshot and rendering work. | Repeat the redraw benchmark. Run Vulkan validation under Linux and on a physical Windows GPU before claiming hardware coverage. |

## API review and migration

- Keep C++20 as the consumer minimum. The [Meson subproject](../how-to/integrate-with-meson.md)
  exports `nk_dep`. From 0.9.1 onward, consumers can remove a local patch that
  guards examples, tests and tools, together with its `diff_files` entry.
- `SelectionModel::current_row()` returns a source index. Check it against
  `row_count()` before reading the model. The empty value is
  `static_cast<std::size_t>(-1)`. Controls such as `ComboBox` use a signed
  `selected_index()`. Keep those signatures and document the empty state
  separately for each control. New APIs should make absent values explicit.
- Use `on_data_changed(first, last)` for an inclusive range whose row identities
  are unchanged. Insertions and removals take a starting index and a count.
  Use a reset when the mapping is lost. A sorted table may need to rebuild
  its mapping after a cell edit. Share a selection only across views of the
  same source. Avoid relying on factory calls to refresh unrelated rows.
- Follow the [native handle lifetime rules](../reference/native-handles.md).
  Verify focus, text input and accessibility on each target desktop. The
  [platform matrix](../reference/platform-support.md) describes available backends.

Rebuild applications and plugins together for a minor upgrade. The API link
test retains the declarations listed in its audit. On macOS and Linux, the
release CI also checks installed header presence, compares size and alignment
for ten types, and links and runs a consumer compiled with 0.9.1 headers.
These checks can miss member offsets, virtual table changes and behavior
changes. They cover one toolchain at a time. Windows consumers link statically.

## Reproduce the checks

After a release build and installation, point `PKG_CONFIG_PATH` at the new
SDK and supply a separate checkout of the 0.9.1 source tree.

```sh
python3 tests/abi_smoke/run.py /path/to/nodalkit-0.9.1
python3 tools/benchmark_redraw.py build-release --samples 30 --output software.json
# macOS with Metal
python3 tools/benchmark_redraw.py build-release --backend metal --samples 30 --output metal.json
```

Compare runs on the same host and build type. Each sample starts a new
capture process using Meson's configured fixtures. The report includes raw
phase times and the median, 95th percentile and maximum of the normalized
peak frame time across samples. Each failed comparison makes the command
fail. For Metal localized redraw, both normalized maxima (trace and frame
diagnostics) retain the 3 ms allowance over their respective baselines.

For Windows hardware validation, run the CI workflow on `main` with
`windows_vulkan_gpu` enabled once a runner with the `self-hosted`, `Windows`,
`X64` and `vulkan` labels is available. Record the adapter, driver and
validation results. The hosted Windows job checks linking and loader behavior
and cannot establish hardware rendering coverage.
