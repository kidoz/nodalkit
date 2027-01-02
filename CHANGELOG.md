# Changelog

All notable changes to this project will be documented in this file.

## [0.12.0] - Unreleased

- Shared libraries use the 0.12 runtime name on Linux and macOS. See the
  [SDK upgrade and rollback guide](docs/how-to/upgrade-the-sdk.md).
- SDK checks compare Clang virtual table layouts against 0.11.0 and run
  consumer-defined list models and layout managers through the library.
- Regression tests cover keyboard traversal during text composition,
  accessibility values for mixed scripts and repeated macOS window teardown.

## [0.11.0] - 2027-01-02

The eleventh normal release of the NodalKit framework. 0.11.0 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.10.0 and gives Linux and macOS shared libraries a
minor-specific runtime identity. `SelectionModel::NoRow` and
`has_current_row()` expose the empty navigation position, the public API audit
compiles and links every public header, and the SDK check compiles installed
headers independently and links the 0.10.0 symbol audit and consumer against
the current library. Data tables keep their headers and rows in place across
focus changes and exclude the horizontal scrollbar from row clicks, and macOS
text measurement, caret placement, wrapping, and layout follow the display
backing scale when a window moves between displays.

### Support Matrix for 0.11.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix. Vulkan-enabled builds link `vulkan-1` directly and require
    `vulkan-1.dll` at application startup; configure with `-Dvulkan=disabled`
    to omit the dependency.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan, Windows Vulkan, and macOS Metal remain
    experimental and earlier in correctness confidence than the software
    render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Changed
*   **Shared Library Versioning:** Linux and macOS shared libraries now use a
    minor-specific runtime name, `libNodalKit.so.0.11` on Linux and
    `libNodalKit.0.11.dylib` on macOS, with matching SONAME and install-name
    versions. Link with pkg-config and ship the versioned runtime file
    alongside the application. Rebuild applications, subclasses, and plugins
    together when upgrading from 0.10.0. Windows still links statically.
*   **API and SDK Compatibility:** `SelectionModel::NoRow` and
    `has_current_row()` name the empty keyboard navigation position, and
    clearing selection preserves it. The public API audit is a compile-and-link
    audit over all 146 public headers and forces symbol references. The
    installed SDK check compiles 147 headers independently as standalone
    translation units, compares size and alignment for 40 public types and
    offsets in four field groups against the 0.10.0 headers, and builds and
    runs the 0.10.0 install-smoke consumer and symbol audit against the current
    library.
*   **Published SDK Verification:** `verify-sdk.yml` downloads a published
    Linux, macOS, or Windows SDK archive and checksum on a native runner,
    verifies the checksum, extracts it, and builds and runs the release
    consumer. The Arch package pins its source checksum, builds with Vulkan
    enabled, and runs the test suite under a headless Weston compositor with a
    software Vulkan device.
*   **Documentation:** `docs/reference/api-compatibility.md` documents the
    supported surface, upgrade steps, link and runtime file names, ownership
    and threading rules, and selection and error conventions. The platform
    support reference lists the versioned runtime names, and the API docs
    clarify borrowed model and selection getters and selection index errors.
*   **Test Coverage:** new tests cover the empty selection navigation position,
    DataTable focus layout and horizontal scrollbar hit testing, macOS
    backing-scale remeasurement and layout across display changes, and CoreText
    layout and hit testing against renderer pixel fonts at several scales.

### Fixed
*   **DataTable Focus Layout:** headers and rows stay in place when focus
    changes. The focus state changes the border color instead of insetting the
    body and shifting the content. Clicking the horizontal scrollbar no longer
    selects or activates a hidden row, and row hit testing uses the viewport
    that excludes the scrollbar.
*   **macOS Backing Scale:** text measurement, caret placement, wrapping, and
    layout use the display's backing scale. Moving a window between displays
    with different scales emits a scale-change event and updates layout without
    requiring a resize. Label height-for-width follows the active scale,
    TextArea content metrics refresh with the window scale, and CoreText
    measurement and wrapping round at the pixel boundary.

## [0.10.0] - 2027-01-01

The tenth normal release of the NodalKit framework. 0.10.0 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.9.1 and makes model-backed views update incrementally: list,
grid, and table views repaint only the visible part of a changed range, and
list factories preserve unaffected children and their order when scrolling.
Native event loops check for shutdown before polling queued work, Win32 waits
consider posted work and timer deadlines, and signals reclaim disconnected
listeners during connection churn. The API audit forces link references, the
SDK compatibility check compares headers, type layouts, field offsets, and the
0.9.1 consumer against the installed library, redraw benchmarks record timing
by phase and capture Metal startup separately, and the release workflow builds
and verifies relocatable SDK archives.

### Support Matrix for 0.10.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix. Vulkan-enabled builds link `vulkan-1` directly and require
    `vulkan-1.dll` at application startup; configure with `-Dvulkan=disabled`
    to omit the dependency.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan, Windows Vulkan, and macOS Metal remain
    experimental and earlier in correctness confidence than the software
    render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Changed
*   **Visible Row Updates:** `ListView`, `GridView`, and `DataTable` repaint
    only the visible part of a changed range, clipping a range that spans
    offscreen rows to one damage strip and preserving a pending full redraw.
    `ListView` factories replace only the delegates for changed rows and keep
    unaffected children and their order while scrolling.
*   **API and SDK Compatibility:** the public API audit forces linked symbol
    references so Clang and GCC retain them. The installed SDK check verifies
    all 146 release headers, compares size and alignment for 40 public types
    and offsets in four field groups (`Rect`, `Color`, `TextInputRange`, and
    `MouseEvent`), and builds and runs the 0.9.1 install-smoke consumer
    against the current library.
*   **Redraw Benchmark:** `tools/benchmark_redraw.py` repeats the configured
    localized-redraw test and records frame timing by phase with median, p95,
    and maximum normalized peak frame time. Failed comparisons report frame
    timing by phase, and CI preserves Metal redraw diagnostics on failure.
*   **Metal Startup Capture:** the Metal localized redraw test saves the cold
    startup frame in `<artifact>.startup.json` and measures four frames in a
    fresh window, keeping the 3 ms tolerance for both normalized maxima.
*   **SDK Archives and Release Workflow:** `packaging/sdk.py` stages a
    relocatable archive with `${pcfiledir}`-based pkg-config metadata, unpacks
    it, and runs the install-smoke consumer before writing the archive and
    SHA-256 checksum. CI tests the relocated archive on release builds, and
    the release workflow verifies and attaches the Linux, macOS, and Windows
    archives, accepts `-rc.N` tags as pre-releases, and supports dispatch
    retries for an existing tag.
*   **Documentation:** the diagnostics reference documents the Metal startup
    capture and `tools/benchmark_redraw.py`.
*   **Test Coverage:** lifetime tests cover a 100,000-row unsorted list with
    sustained offscreen and visible updates and repeated window teardown with
    pending frames. Event loop tests cover shutdown before queued work,
    reentry, exceptions, and interval rearming; the API audit includes
    `Signal<int>` members; and a timing test checks the 3 ms Metal limit
    boundary.

### Fixed
*   **Native Event Loops:** native pumps check for shutdown before polling
    queued work, so work posted after a quit request stays queued for the next
    run. The Win32 wait considers posted work and earlier timer deadlines when
    deciding how long to wait, and the Win32 pump clears its thread
    registration when unwinding.
*   **Signal Listener Retention:** `Signal::connect()` reclaims disconnected
    slots during connection churn even when the signal never emits, releasing
    captured state after unlocking. Rebuild consumers to pick up the
    header-only `Signal` change.
*   **Overflow Menus:** `Breadcrumb` and `TabBar` overflow menus keep their
    activation connection scoped to the owner, so a menu that outlives the
    control disconnects instead of retaining a destroyed owner.

## [0.9.1] - 2027-01-01

This patch release fixes event-loop shutdown, widget ownership, and editing in
model-backed views. The 0.x API is still evolving. Rebuild consumers to pick
up the header-only signal fix.

### Changed
*   Meson subprojects build the library and its required generated sources.
    Examples, tests, tools, and the Catch2 dependency stay in standalone builds.
    Consumers can remove local patches that skip those targets.
*   ListView, GridView, and DataTable track insertions and removals once per
    shared selection and source model. Removing the current row clears its
    index. A full reset clears selection. Restore by stable item ID when needed.
*   An unsorted SortListModel forwards data changes with their original range.
    Sorted and structural changes still rebuild the mapping.
*   Nested runs on the same event loop throw `std::logic_error`. Use `poll()`
    for nested dispatch.

### Fixed
*   Releasing a disconnected signal callback can safely query the signal.
*   Native and standalone event loops agree on running state and exit code.
    Calling `EventLoop::quit(code)` also stops `Application::run()`.
*   Invalid child assignments preserve the original container state and focus.
    ViewStack reports replacement of the selected page at the same index.
*   Views reject activation of stale rows. DataTable keeps drafts through
    sorting and unrelated updates, and cancels them when the edited row
    changes externally, disappears, or loses its identity in a reset.
*   The trading terminal preserves the selected order when new orders arrive.

### Support
Linux Wayland is the primary target. macOS and Windows x64 with Clang are
secondary targets. X11, OpenGL, Windows ARM64, and MinGW remain unsupported.
GPU rendering remains experimental across platforms. Live IME, accessibility,
and native file dialogs still need broader real-world validation.

## [0.9.0] - 2026-12-27

The ninth normal release of the NodalKit framework. 0.9.0 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.8.1 and lowers the required C++ standard to C++20. Calendar
days and combo box selection values reach assistive technology, custom accent
colors keep suggested action labels legible, and data tables, wizards, charts,
status bars, and scroll areas gain row reveal, validation recovery, grid
labels, trailing-detail layout, and resize focus visibility. Settings and
diagnostics parse numbers independently of the locale, and the trading terminal
example becomes a paper trading terminal with an optional Hyperliquid feed,
recording, and replay.

### Support Matrix for 0.9.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix. Vulkan-enabled builds link `vulkan-1` directly and require
    `vulkan-1.dll` at application startup; configure with `-Dvulkan=disabled`
    to omit the dependency.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan, Windows Vulkan, and macOS Metal remain
    experimental and earlier in correctness confidence than the software
    render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Added
*   **Calendar** exposes individual days and their selection state to
    assistive technology. Page Up and Page Down move by one month, using the
    last day of the target month when needed. `Calendar::set_date_formatter()`
    customizes accessible dates. `DatePicker` passes its formatter to the
    calendar and focuses it when the dialog opens.
*   **Data tables** can scroll a source row into view with
    `DataTable::reveal_row()`. It respects the current sort order and leaves
    the selection unchanged.
*   **Wizards** support clearing a validation message with
    `Wizard::clear_error()` and customizing the final button with
    `Wizard::set_finish_label()`. An empty label restores `Finish`.
*   **Queued signals** copy the contents of fixed- and dynamic-extent
    `std::span<const bool>` arguments for delivery.
*   **ChartView** draws labeled grid lines for line, area, and bar charts.
    Margins and label spacing adapt to the available space and text size.
*   The **[trading terminal example](examples/trading_terminal/README.md)**
    supports paper trading with a simulated $100,000 account. It runs offline
    by default and keeps all orders in memory. Use `--live` for public
    Hyperliquid data, `--live --record=FILE` to capture the feed, or
    `--replay=FILE` for offline playback. Meson's `trading_feed` option defaults
    to `auto` and checks for libcurl 8.13+ and nlohmann_json 3.10+. Live data
    requires secure WebSocket support in libcurl.

### Changed
*   **NodalKit and its installed SDK** now require C++20 or later, down from
    C++23. New Meson builds default to C++20. To switch an existing build, run
    `meson configure buildDir -Dcpp_std=c++20` before rebuilding.
*   **FilterListModel** uses binary search to map source rows to filtered
    rows. The event loop stores its last 256 trace entries in a ring buffer.
    Command palette searches avoid copying each field to lowercase, and
    action and theme lookups avoid temporary key strings.
*   **Showcase** labels now scale with the text size. The desktop
    gallery shows filter result counts and distinguishes duplicate titles
    in autocomplete suggestions. The trading terminal uses hollow rising
    candles and filled falling candles so direction is visible without color.

### Fixed
*   **Calendar** ignores invalid Gregorian dates and keeps keyboard navigation
    within years 1 through 9999, including across leap days and year boundaries.
*   **Combo boxes** preserve their accessible name when the selection or item
    list changes and expose the selected text as a separate value.
*   **Scroll areas** keep the focused widget visible when the viewport resizes.
*   **Status bars** reserve space for trailing details on narrow windows and
    keep the full text available to assistive technology.
*   **Suggested actions** keep their labels legible against custom accent
    colors in normal, hover, and pressed states.
*   **Settings and diagnostics** read and write numbers independently of the
    system locale. Diagnostics JSON preserves large integer IDs and counters
    exactly and rejects values outside the destination field's range.

## [0.8.1] - 2026-12-23

The ninth patch release of the NodalKit framework. 0.8.1 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.8.0 and changes how Windows builds link Vulkan: Vulkan-enabled
builds now link directly against the `vulkan-1` loader, so applications require
`vulkan-1.dll` at startup even when using DirectX; building with
`-Dvulkan=disabled` omits the dependency. The Windows CI and installed-SDK
checks verify executable imports and package metadata with Vulkan enabled and
disabled.

### Support Matrix for 0.8.1
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix. Vulkan-enabled builds link `vulkan-1` directly and require
    `vulkan-1.dll` at application startup; configure with `-Dvulkan=disabled`
    to omit the dependency.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan, Windows Vulkan, and macOS Metal remain
    experimental and earlier in correctness confidence than the software
    render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Changed
*   **Windows Vulkan Linkage:** Vulkan-enabled Windows builds now link the
    Vulkan loader through its `vulkan-1` import library, like DirectX. The
    runtime dispatch tables and per-renderer entry-point resolution are
    removed. Applications import `vulkan-1.dll` at startup, so a missing
    loader prevents startup before NodalKit can select a renderer; end users
    need the Vulkan runtime but not the development SDK. Configure with
    `-Dvulkan=disabled` to omit the dependency.
*   **Windows Package Metadata:** `nodalkit.pc` exports `-lvulkan-1` for
    Vulkan-enabled builds and no Vulkan flags when Vulkan is disabled. The
    in-tree build resolves the import library through `VULKAN_SDK` while
    installed consumers supply their own library path, and the SDK path never
    reaches `nodalkit.pc`.
*   **Windows Vulkan CI:** the hosted `windows-vulkan` job checks direct
    executable imports and portable package link flags, and runs the driver
    failure test when the runner has a system loader. The regular Windows job
    verifies Vulkan-disabled executables and package metadata carry no Vulkan
    dependency.
*   **Documentation:** the platform support reference, Windows support matrix,
    and installed-SDK how-to document direct loader linkage, startup
    requirements, linker setup for Visual Studio and Clang consumers, and
    rebuilding with `-Dvulkan=disabled`.
*   **Test Coverage:** Windows fault injection overrides import-library
    symbols directly and covers driver and device initialization failures,
    submission, recording, and fence-reset failures, and device loss. The
    installed-SDK smoke check validates Vulkan-enabled and Vulkan-disabled
    package metadata.

## [0.8.0] - 2026-12-23

The eighth normal release of the NodalKit framework. 0.8.0 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.7.3 and expands the control set for desktop and professional
applications: validated forms, wrapping filters, shortcut recording,
asynchronous file selection, date, time, and color pickers, a range slider,
auto-complete, inline cell editing, a property inspector, and detachable dock
panels join shared application undo history, file browsing, notification
history, validated wizards, a dock manager, tree tables, code and rich text
editors, and a keyboard-accessible chart view. Windows builds optionally load
Vulkan at runtime without an import library, focus and widget mutations are
reentrant-safe, and text, signal, property, settings, image, and clipboard edge
cases are hardened.

### Support Matrix for 0.8.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix. Optional Vulkan builds on request and loads the system
    `vulkan-1.dll` at runtime.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan, Windows Vulkan, and macOS Metal remain
    experimental and earlier in correctness confidence than the software
    render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Added
*   **Validated Form Fields:** `FormField` wraps a `TextField` with a wrapping
    error label. A validator returns an empty string on success or a
    user-facing message; incomplete edits are allowed, Enter or `validate()`
    runs validation, errors then track corrections, and `validate_all()`
    validates visible, enabled fields and focuses the first error. A unique
    field name identifies the error label through accessibility relations.
*   **Wrapping Layout:** `WrapLayout` and `WrapBox` pack natural-width children
    into rows in tree order with column and row gaps in logical pixels,
    height-for-width measurement, and margins and padding honored. Hidden
    children are skipped unless they retain size when hidden.
*   **Filter Chips:** `FilterChip` is a compact independently selectable check
    box suited to a `WrapBox`. Space toggles the focused chip, and
    `on_toggled()` reports each change for application filters.
*   **Shortcut Recorder:** `ShortcutRecorder` records a single
    `NativeMenuShortcut` before window shortcuts run through the new
    `Widget::capture_key_event()` hook. Clicking or activating starts capture,
    Escape cancels, Tab leaves the control, focus loss cancels, and a conflict
    callback or unsupported key keeps capture active. Accepted combinations are
    emitted through `on_recorded()` for the application to store and bind.
*   **File Picker:** `FilePicker` combines an editable path field with an
    asynchronous Browse button backed by the application file dialog or a
    supplied chooser. Manual entry remains available without a backend, and
    cancellation or a later manual edit preserves the typed path.
*   **Date, Time, and Color Pickers:** `DatePicker` opens a modal Gregorian
    month chooser with inclusive range checks, clear and cancel handling, and
    an optional localized formatter (default `YYYY-MM-DD`). `TimePicker` edits
    a wall-clock time with minute precision in 24-hour or 12-hour AM/PM
    display, using zero-padded `SpinButton::set_minimum_digits()` fields.
    `ColorPicker` extends `ColorWell` with a modal RGBA editor offering
    swatches, channel sliders, hex input (`RRGGBB` or `RRGGBBAA`, optionally
    prefixed by `#`), and live preview; Apply commits a valid changed color.
*   **Range Slider:** `RangeSlider` provides two independently focusable
    handles over a value interval. Tab traverses the endpoints, arrow keys step
    by the configured value step (one percent of the range by default), Home
    and End reach the limits allowed by the other handle, and pointer dragging
    moves either endpoint; the handles may coincide. Reversed or non-finite
    inputs are rejected.
*   **AutoCompleteBox:** free-text editing with optional suggestions.
    `set_items()` performs a local substring search with ASCII case folding;
    `set_provider()` runs an asynchronous lookup on the UI thread and accepts a
    completion from any thread through the event loop, discarding obsolete,
    dismissed, duplicate, or detached results. Up and Down highlight
    suggestions, Enter or a click accepts one, and unselected text remains a
    valid submission. `on_suggestion_accepted()` distinguishes accepted
    suggestions from `on_activate()` free text, and secure entries never issue
    queries.
*   **Inline Data Table Editing:** a `DataTableColumn` with a `commit` callback
    becomes editable. The callback validates the draft and returns an error
    string to keep the editor open or writes to the model and returns an empty
    string. Double-click or F2 opens a cell, Ctrl+Left and Ctrl+Right choose a
    column, Enter commits, Tab and Shift+Tab commit and move between editable
    cells, and Escape or focus loss discards the draft. External model resets
    cancel editing, and `StringListModel::set_item()` updates an existing row
    with data-changed notification.
*   **Property Grid:** `PropertyGrid` builds a grouped inspector in insertion
    order by property group. Strings use text fields or a choice list,
    booleans use switches, and doubles use spin buttons with finite bounds,
    positive steps, and precision from zero to six digits. Keys must be unique
    and nonempty, titles are required, and invalid or mismatched updates are
    rejected. `on_changed()` fires once per actual programmatic or interactive
    change.
*   **Dock Panel:** `DockPanel` combines a document with a resizable,
    detachable tool widget. The position selector moves the tool to any edge
    or a separate floating window, the divider drags between ten and ninety
    percent, and closing the floating window restores the previous edge.
    Panels nest for multiple tools.
*   **Searchable ComboBox:** `ComboBox::set_searchable(true)` opens the popup
    with an inline search editor that filters choices by substring with ASCII
    case folding. Selection indices always refer to the original list, Up and
    Down highlight results, Enter or a click commits the original item index,
    Escape first cancels input composition and then dismisses the popup, and
    replacing the list clears the selection. Empty results show "No matches",
    and the editor describes the match count and highlighted item to
    accessibility.
*   **Mixed Check Box State:** `CheckBox` supports
    `CheckState::{Unchecked, Checked, Mixed}` through `set_check_state()`,
    `check_state()`, and `on_check_state_changed()`. Activation promotes a
    mixed box to checked, `is_checked()` is false for mixed, and the accessible
    value reports `mixed`. `StateFlags::Mixed` is exposed as the AT-SPI
    indeterminate state, the macOS mixed control state, and the Windows UI
    Automation indeterminate toggle state with a toggle-state property change
    event.
*   **Table Sorting and Column Resizing:** `DataTableColumn` accepts an
    optional `less(model, a, b)` comparison over source rows (reversed for
    descending order, with ties preserving source order) instead of sorting by
    displayed text; the trading terminal watchlist compares raw prices while
    displaying formatted values. `DataTable::resize_column()` fixes a column
    width above the minimum and disables expansion for it. With table focus,
    Ctrl+Left and Ctrl+Right choose a column, Ctrl+Shift+Left and
    Ctrl+Shift+Right resize it by eight logical pixels, and the active column
    carries a focus ring and an accessible title and width description.
*   **Tab Reordering:** `TabBar::move_tab()` moves a tab without detaching its
    page. Tabs reorder by dragging a header onto another and with
    Ctrl+Shift+Left and Ctrl+Shift+Right; `on_tab_moved()` reports the old and
    new positions and the selected tab keeps its identity.
*   **Disabled Dialog Responses:** `Dialog::set_response_enabled()` disables
    every matching response button and its default key action. Disabled
    buttons are skipped for initial focus, and Escape, Return, and Space leave
    the dialog open; explicit `close()` still works.
*   **Shared Undo Stack:** `UndoStack` keeps a UI-thread command history of
    labeled apply and revert callbacks. `push()` applies immediately and
    discards the redo branch on success, retaining it when the command fails or
    throws before changing the document; recursive commands are rejected. The
    default limit is 100 commands, and `undo_label()`, `redo_label()`, and
    `on_changed()` support action state refresh. Editors keep their own text
    histories.
*   **File Browser and Breadcrumb Bar:** `FileBrowser` lists a directory
    synchronously with folders first, navigates into folders, emits
    `on_file_activated()` for files, and supports Up and Refresh. Errors keep
    the previous listing visible and are reported through `error()` as an
    `std::error_code`; directory changes emit `on_directory_changed()`.
    `BreadcrumbBar` maps each
    filesystem ancestor to a path, treats a drive or UNC root as one segment,
    and emits `on_location_requested()` for standalone navigation.
*   **Notification Center:** `NotificationCenter` displays bounded history
    newest first, dropping the oldest message at capacity (default 100). It
    reports unread counts, marks messages read to reveal Dismiss, supports
    dismiss, mark-all-read, and clear, and persists history to `Settings` with
    `save_history()` and `restore_history()`; malformed records leave the
    control unchanged.
*   **Wizard:** `Wizard` presents ordered steps with back, next, and finish
    actions. A step validator returns a message to block progress or an empty
    string to advance; Back preserves field values, Next gates forward
    navigation, and Finish validates the last step and emits `on_finished()`
    once per run. `restart()` returns to the first step and resets completion
    without clearing application fields.
*   **Dock Manager:** `DockManager` wraps a document with nested `DockPanel`
    tools registered innermost to outermost under unique stable keys. Panels
    can be docked to any edge or floated, and `save_layout()` and
    `restore_layout()` persist edges, floating state, and tool fractions
    through `Settings`. Restoring requires the same registered panels,
    validates before changing the layout, and rejects partial or malformed
    records.
*   **Tree Table:** `TreeTable` presents sortable columns over the visible
    nodes of a `TreeModel`, with the first column drawing indentation and
    expansion. Clicking a heading sorts sibling groups while keeping each
    subtree together; Right expands or enters a node, Left collapses or moves
    to the parent, and Enter toggles a branch or emits `on_node_activated()`
    for leaves. `node_at()` maps sorted display rows to node IDs, and
    collapsing a selected descendant selects the visible ancestor.
*   **Code Editor:** `CodeEditor` shares the multiline editor's selection,
    scrolling, input method, and undo history. It shows original line numbers,
    folds and unfolds brace blocks with F9 or a click on an opening brace's line
    number, expands folds on editing, and preserves the source and accessible
    text. Line-local C++ highlighting colors keywords, literals, numbers, and
    comments; block comments and raw strings spanning lines can affect brace
    matching.
*   **Rich Text Editor:** `RichTextEditor` adds undoable inline bold, italic,
    and underline to multiline editing through Ctrl or Command plus B, I, or
    U. `toggle_format()` operates on half-open UTF-8 byte ranges at grapheme
    boundaries, rejects empty or split ranges, and toggles only the requested
    style. `text()` and the clipboard carry plain text; formatting stays in the
    editor.
*   **Chart View:** `ChartView` displays one series of labeled finite values as
    line, bar, area, or pie charts. Clicking a point, bar, or slice or pressing
    Left, Right, Home, and End inspects a value, and the accessible value
    includes the selected label and number. Pie data requires nonnegative
    slices with a positive total unless empty; an invalid update returns false
    and leaves the previous chart intact.
*   **Windows Vulkan Runtime Loading:** a Vulkan-enabled Windows build loads the
    system `vulkan-1.dll` on demand with per-renderer dispatch tables and
    resolves entry points at runtime, so no import library, Vulkan SDK, or
    Vulkan link and include flags reach downstream consumers or `nodalkit.pc`.
    Missing loaders, drivers, or entry points leave new windows on the software
    renderer instead of preventing startup. D3D11 remains the default, and
    `NK_RENDERER_BACKEND=vulkan` selects Vulkan explicitly.
*   **Windows Renderer Benchmarks:** the Windows build adds the
    `nk_windows_renderer_benchmark` tool and the `windows-renderers` Meson
    benchmark suite, running D3D11, D3D12, and optionally Vulkan across text,
    scroll, localized-redraw, and resize workloads in separate processes. Each
    run reports median and p95 CPU frame time through presentation submission,
    peak working set, and fallback frame count after warm-up frames.
*   **AT-SPI Text Attributes:** the AT-SPI text interface implements
    `GetAttributeRun`, returning an empty attribute dictionary across the full
    character range so Orca can walk plain text for language runs.
*   **Examples and Documentation:** the `desktop_controls` example and the
    shared `desktop_gallery` appear as a Settings page on the Linux showcase
    and under Desktop controls on Windows and macOS, documented in the new
    Desktop controls reference. The `professional_controls` example
    demonstrates editors, charts, tree tables, dock layouts, notifications, and
    shared undo; its `--smoke-test` mode writes twelve PPM screenshots and the
    new Professional controls reference documents the behavior. The
    `process_launch` example launches an absolute executable path directly
    without a command shell, quotes Windows arguments for the C runtime, and
    gains a `--headless` check that verifies child startup and exit.

### Changed
*   **Vulkan Build Option:** Meson gains `-Dvulkan=auto|enabled|disabled` for
    Linux and Windows. `auto` builds the renderer when prerequisites are
    present, `enabled` requires them, and `disabled` skips detection and shader
    compilation. Windows builds find Vulkan headers through `VULKAN_SDK` and
    `glslangValidator` on `PATH` or in the SDK, and enabling Vulkan keeps
    D3D11 as the default backend.
*   **Windows Vulkan CI:** a hosted `windows-vulkan` job installs a pinned
    Vulkan SDK, builds with `-Dvulkan=enabled`, runs startup fallback tests
    without a loader or driver, and verifies the application import table and
    `nodalkit.pc` carry no Vulkan dependency. A manual `windows_vulkan_gpu`
    workflow dispatch runs hardware validation on a self-hosted runner with
    validation layers, and the regular Windows build lane now configures
    `-Dvulkan=disabled`.
*   **Window Implementation:** `src/platform/window.cpp` is split into
    `window_focus.cpp`, `window_frame.cpp`, `window_input.cpp`,
    `window_inspector.cpp`, `window_overlay.cpp`, and shared `window_impl.h`
    state as part of the reentrancy hardening.
*   **AT-SPI Live Check:** `tools/atspi_live_check.sh` waits for the
    accessibility bus to own its name before presenting the first window on an
    existing compositor, and the live check verifies the button reports focus,
    focus transfers from the button to the entry, and fresh cache queries
    confirm the transfer.
*   **Documentation:** the platform support reference and Windows support
    matrix document the Vulkan build option, runtime-loaded Windows driver,
    software fallback, startup fault tests, validation commands, GPU CI lane,
    and renderer benchmarks. The installed-SDK how-to states that Windows
    consumers need no Vulkan SDK, and the external-process how-to documents
    direct spawning, argument quoting, and the headless example check.
*   **Test Coverage:** new `desktop_controls`, `advanced_controls`, and
    `professional_controls` suites cover the new controls, models, input,
    accessibility, persistence, and fractional-scale rendering, with the shared
    gallery exercised from the test binary. The public API audit and installed
    SDK smoke check include the new headers and symbols. Existing suites add
    nested property and signal cases, settings parsing cases, secure text
    alignment, image relayout, widget and window reentrancy, drag-drop
    teardown, clipboard retry, mixed accessibility state, and Windows Vulkan
    fault injection across loader, driver, dispatch, submission, recording,
    fence reset, and device-loss failures. The `process_launch` headless check
    is registered as a test.
*   **C++ ABI:** `Widget` gained the virtual `capture_key_event()` hook,
    `StateFlags` gained `Mixed`, `CheckBox` gained its check-state API, and
    `DataTableColumn` gained `less` and `commit` members. Rebuild the library
    and all C++ consumers together: the virtual table and aggregate layout
    changed.

### Fixed
*   **Initial Property Bindings:** `Property::bind_to()` and
    `bind_bidirectional()` now subscribe before applying the source's initial
    notification, so a listener that mutates the source during that initial
    update is observed instead of leaving the target stale.
*   **Signal Delivery:** emitting a signal snapshots `std::string_view` payloads
    for the duration of delivery, so nested edits cannot alter a later
    listener's view, and keeps the sender and payload temporaries alive until
    all local slots finish even when a listener releases the final reference to
    the sender. `TextField` queues its text redraw before emitting
    `on_text_changed()`.
*   **Focus and Widget Reentrancy:** visibility and sensitivity setters,
    child insertion, replacement, removal, and clearing, host-window changes,
    and host-window notices keep widgets alive and commit structural state
    before user callbacks run. A nested single-child setter wins over an outer
    replacement, clearing removes only the original children, host changes
    update the whole subtree before notifying and purge old-window dirty
    entries with revision checks, and controllers reject null, pre-attached, or
    duplicate attachments with `std::invalid_argument`. Focus loss and dialog
    dismissal can adopt a new root, replace siblings, present another dialog,
    or destroy the window without dangling state, and `Dialog::present()` and
    `close()` tolerate reentrant callbacks during overlay transitions.
*   **Secure Text Field Masking:** hit testing maps clicks against the painted
    bullet glyphs back to committed byte offsets and snaps to grapheme
    boundaries, so caret placement and selection follow the visible mask across
    scrolling and never split combined or multibyte characters. Toggling secure
    entry keeps the caret visible, and a secure `SearchField` retains the base
    editor's masked accessible value instead of exposing the query.
*   **Settings Lists:** a single empty string list element now round-trips
    distinctly from an empty list using an unambiguous lone percent marker.
*   **Settings Numbers:** `get_int()` and `get_double()` reject trailing bytes
    after the parsed number, and window geometry parses each component with
    `std::from_chars`, rejecting overflow and trailing data instead of
    truncating.
*   **Image View Layout:** `ImageView` queues layout when a pixel update changes
    the natural image size as measured with theme minimums, while pixel-only
    updates keep the localized redraw and damage path.
*   **Windows Clipboard Publishing:** `OpenClipboard` is briefly retried around
    concurrent clipboard readers without waiting on a lock owned by the UI
    thread, so a copy that races a listener's short read still publishes after
    the reader releases the clipboard.

## [0.7.3] - 2026-12-13

The eighth patch release of the NodalKit framework. 0.7.3 keeps the widget
tree, layout system, theming, diagnostics, and platform integration of 0.7.2
and fixes macOS event-loop wake handling: frames submitted and polled in the
same batch no longer enqueue redundant front-of-queue Cocoa wakes that can
starve input, while work posted after the batch still wakes the loop.

### Support Matrix for 0.7.3
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Fixed
*   **macOS Event Loop:** display-link frame dispatch posted each frame and
    then polled the loop, but every post also asked Cocoa to wake the loop,
    front-loading wake events that can delay input processing. Frame
    submissions now suppress the wake handler for the submitting thread and
    that loop's batch; callbacks that post work outside the batch still wake
    Cocoa normally. An isolated-loop test counts wakes for immediate frames,
    same-thread posts, and worker-thread posts.

### Changed
*   **Test Coverage:** the macOS frame-clock lifetime test now accounts for a
    failed clock factory leaving no cached clock for a later redraw to retry,
    and checks cached target and link counts against the actual factory
    count.

## [0.7.2] - 2026-12-12

The seventh patch release of the NodalKit framework. 0.7.2 keeps the widget
tree, layout system, theming, diagnostics, and platform integration of 0.7.1
and hardens input ownership and callback lifetimes. Disabled or hidden
subtrees no longer receive focus or pointer input; inspector filters leave
keystrokes with the focused editor; and signals, properties, timers, and idle
callbacks survive cancellation and teardown without dangling references. The
release also adds a privacy-safe support export, publishes Windows clipboard
text from a native owner, and rejects settings files that exceed the load
limit.

### Support Matrix for 0.7.2
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Added
*   **Support Export:** `WindowInspector::save_support_bundle()` creates a new
    directory containing `widget_tree.json` (structure, geometry, roles,
    state, and counters), `frame_diagnostics.json`, and `frame_trace.json`.
    It omits application text, runtime labels, render snapshots, and
    screenshots, and it rejects an existing directory so an earlier capture
    cannot be shared by mistake. `save_debug_bundle()` remains the full local
    capture for private debugging. The how-to and diagnostics reference
    describe the split, and the showcase exports the support form.

### Fixed
*   **Focus and Input Ownership:** hit testing skips invisible and
    insensitive widgets and their subtrees, so a disabled control cannot be
    pressed and a disabled dialog cannot pass input to the window beneath it.
    Focus is cleared when the focused widget or an ancestor stops being
    focusable, visible, or sensitive, and each focus transition revalidates
    the incoming target after listeners run. Hover, press, and focus restore
    state also survive a listener that disables a widget, detaches the root,
    or closes the window during dispatch.
*   **Inspector and Editor Input:** the inspector's filter and navigation
    keys no longer consume keystrokes while an editor owns text input, so a
    secure or ordinary editor keeps typing with the inspector open. Wayland
    and Win32 mark key events whose printable text arrives separately, and
    the text field ignores the key press so each character is committed once
    instead of twice.
*   **Callback Lifetimes:** signal slots share mutable callable state between
    direct and queued deliveries; interval timers keep their callable state
    across polls; and cancelling an idle stops later callbacks in the same
    batch while idles added during a batch wait for the next poll. Property
    bindings now expire with either endpoint or their returned handle, follow
    moved properties, and cancel queued updates when the target is destroyed
    instead of touching freed state.
*   **Windows Clipboard:** clipboard text is owned by a hidden native window
    instead of a process-local cache. Reads return what the system clipboard
    actually holds, a failed or empty write no longer substitutes stale text
    or clobbers another application's selection, and publishing works before
    the first visible window exists.
*   **Settings Size Limit:** `Settings::save()` refuses an encoding that would
    exceed the 1 MiB load limit, so a large value fails without replacing the
    last readable settings file.

### Changed
*   **Diagnostics:** the toolkit-level support export is documented separately
    from the full local debug bundle, so applications can share widget
    structure and frame metrics without application text or pixels.
*   **Inspector Performance:** the inspector builds its widget entry list only
    for the interactions and rendering that need it instead of enumerating
    the tree on every key and pointer event.
*   **CI:** workflow actions are pinned to immutable commit SHAs and the CI
    token is restricted to read-only contents.
*   **Test Coverage:** the native Vulkan remap case waits for drawn frames,
    widget clock tests drain first-frame setup, Windows covers clipboard
    publishing before the first window, native editor input with the
    inspector open, and blocked clipboard writes, and support-export tests
    check the artifact set and omitted text.

## [0.7.1] - 2026-11-22

The sixth patch release of the NodalKit framework. 0.7.1 keeps the widget
tree, layout system, theming, diagnostics, and platform integration of 0.7.0
and fixes overlay hit testing so a painted popup keeps the clicks that land on
it. Windows that present an overlay resolved pointer input without the
focused-control priority the plain-window path applies, so a sibling control
painted after a popup's owner could claim presses that visibly landed on a
popup row; the focused control now wins inside its own hit area first, and a
combo box dropdown opened inside a dialog selects its item instead of
activating the control beneath.

### Support Matrix for 0.7.1
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Fixed
*   **Overlay Hit Testing:** windows presenting an overlay (a dialog, for
    example) resolved clicks through the overlay hit test, which — unlike the
    plain-window path — did not give the focused control priority inside its
    own hit area. A painted popup extends its owner's hit test past the
    owner's allocation, so a sibling control painted after the owner could
    claim a click that visually landed on a combo box dropdown row: the row
    was drawn over the control, but the control received the press and the
    popup never selected the item. The overlay path now returns the focused
    control when the point falls inside its own hit area and the control
    descends from the overlay item under test, matching the plain-window
    ordering; the control painted beneath the list no longer steals the click.

### Changed
*   **Test Coverage:** `tests/basic_app_test.cpp` drives a combo box inside a
    dialog whose popup row overlaps the button that follows it, verifying the
    popup row is painted over the sibling, the click selects the item, and the
    button beneath never fires.

## [0.7.0] - 2026-11-21

The seventh normal release of the NodalKit framework. 0.7.0 keeps the widget
tree, layout system, theming, diagnostics, and platform integration of 0.6.0,
and closes the largest remaining Windows parity gap: the shared accessibility
model is exposed to UI Automation clients through a server-side provider with
fragment navigation, core properties, the Invoke, Toggle, Value, Selection,
SelectionItem, ExpandCollapse, Window, ScrollItem, and Text patterns, and
event raising. Accessibility gains real numeric ranges for sliders, spin
buttons, progress bars, and level bars; IME composition survives focus loss
without leaving half-composed text behind; degenerate rectangles no longer
invert corner-radius clamps; and the library, examples, and test suite also
build and pass under MSVC `cl`.

### Support Matrix for 0.7.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 integration covers menus with keyboard accelerators, IMM32 IME
    (including focus-loss and secure-editor composition cancellation),
    clipboard, dialogs, drag & drop, high-DPI, dark-mode chrome, system
    preference observation, and a UI Automation accessibility provider.
    MSVC (`cl`) builds and passes the full suite under `/W4 /WX` with an
    advisory CI lane; ARM64 and MinGW remain untested; see the Windows
    support matrix.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Accessibility:** Linux AT-SPI, macOS NSAccessibility, and Windows UI
    Automation ship.

### Added
*   **Windows UI Automation:** the Win32 backend exposes the shared
    accessibility tree to UI Automation clients through a server-side
    provider: `WM_GETOBJECT` wiring with lazy activation, fragment
    navigation, core properties (name, control type, automation id, help
    text, bounds in physical screen pixels, focus, enablement, password
    marking, labelled-by relations resolved to live elements, and live
    setting for status regions), Invoke/Toggle/Value patterns that run
    toolkit actions directly on the UI thread
    (`ProviderOptions_UseComThreading` over the existing STA),
    Selection/SelectionItem patterns for tabs, lists, menus, trees and grids,
    ExpandCollapse for combo boxes and submenus, the Window pattern (visual
    state, modality, close), ScrollItem for anything inside a scrollable
    container, a Text pattern over editor text (document ranges, live
    selection reads, code-point-accurate character/word/line movement and
    expansion, case-insensitive find, range cloning and endpoint comparison;
    text-setting stays read-only until the model grows a selection setter),
    and event raising for focus, name, value, checked, selected, enablement,
    structure, invoke, selection, menu-mode, and live-region changes, gated
    by `UiaClientsAreListening` and resynchronized when the system color
    scheme changes. The backend disconnects all providers before
    `OleUninitialize`, which is required for a clean re-initialization on the
    same thread. A `win32_uia` suite verifies tree shape, control types,
    patterns, geometry, focus, ranges, selection, expansion, password
    marking, ScrollIntoView, menu-mode announcements, text navigation, live
    regions, and labelled-by resolution through the IUIAutomation client API.
    Per-glyph hit testing, line-level geometry, virtualized items, and
    screen-reader validation are not implemented yet.
*   **Accessible Numeric Ranges:** `Accessible` carries a numeric range
    (minimum, maximum, step) with an optional programmatic value setter,
    surfaced to assistive technologies as a real range instead of a guessed
    percentage. `Slider` and `SpinButton` expose settable ranges with
    Increment/Decrement actions (a tenth of the range when no step is
    configured), and `ProgressBar` and `LevelBar` report read-only ranges.
*   **Windows IME Hardening:** focus loss cancels an in-flight IME composition
    (`ImmNotifyIME(CPS_CANCEL)` plus a `ClearPreedit` event) so half-composed
    text never outlives the editor; secure (password) editors cancel
    composition and force the IME closed without ever forcing it back open;
    input-language changes are acknowledged. A message-level native suite
    drives the composition lifecycle through a real window
    (`WM_IME_STARTCOMPOSITION`/`ENDCOMPOSITION`, `WM_CHAR`, `WM_KILLFOCUS`,
    secure-state resync) and synthesizes IMM composition strings Wine-style
    where an IME context is available, skipping cleanly on bare US-locale
    runners.
*   **MSVC `cl` Toolchain:** the entire library, examples, and test suite
    build and pass under MSVC `/W4 /WX` (verified with VS 2026, `cl` 19.52;
    the historical clang-only-flags claim was stale — that flag is
    meson-gated to clang). The sanitizer frame-pointer argument is now
    compiler-gated, `ci.yml` gained an advisory MSVC lane, and the toolchain
    matrix row moved to experimental; the floor is VS 2022 17.2+.

### Changed
*   **Release Gate:** the SDK smoke check requires `uiautomationcore` in the
    pkg-config link line of the installed Windows package.
*   **Documentation:** the platform support reference and the Windows support
    matrix document the UI Automation coverage, the IME composition
    cancellation behavior, and the MSVC toolchain state.
*   **Test Coverage:** the `win32_uia` suite drives every provider pattern
    through the IUIAutomation client API, and the `win32_native` suite grows
    message-level IME lifecycle and degenerate-rect coverage.

### Fixed
*   **Degenerate Rect Corner Radius:** all three render backends (software,
    D3D11/D3D12, Vulkan) clamped corner radii against half the rect extents
    without guarding zero or negative sizes, which inverted the `std::clamp`
    bounds and asserted under the MSVC debug STL on the first frame of a
    window whose content produced a degenerate rect. Such rects now render
    with no corner radius; a native window regression test renders the exact
    scenario against the real D3D11 path.

## [0.6.0] - 2026-11-21

The sixth normal release of the NodalKit framework. 0.6.0 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.5.0, promotes Windows to a secondary supported target, and
closes the native integration gaps that kept the backend experimental: native
menu accelerators, dark-mode window chrome, push-based system preference
updates, app-modal file dialogs, double-click counting, an explicit
AppUserModelID, IMM32 IME composition with caret-anchored candidates, and an
OLE drag source for text and file payloads. The Vulkan GPU path now draws
nested affine transforms, stroked paths, and arbitrarily deep clip stacks,
Wayland repaints follow compositor frame callbacks, SpinButton becomes an
editable text field with accessible stepping, and tab bars expose individual
tabs to platform accessibility.

### Support Matrix for 0.6.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Secondary Release Target (supported while CI remains green).
    Win32 native integration now covers menus with working keyboard
    accelerators, IMM32 IME, clipboard, dialogs, drag & drop (both
    directions), high-DPI, dark-mode chrome, and system preference
    observation. No UI Automation provider yet, and ARM64, MSVC, and MinGW
    remain unsupported; see the Windows support matrix.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Accessibility:** Linux AT-SPI and macOS NSAccessibility ship; Windows
    still has no UI Automation provider.

### Added
*   **Windows Menu Accelerators:** native menu bars now install a real HACCEL
    table. Menu shortcuts (e.g. Ctrl+O) are translated in the message loop
    before key dispatch, so they work without focus quirks and cannot
    double-activate with `Window::add_shortcut` bindings. Items using native
    roles (Undo, Redo, Cut, Copy, Paste, Select All, Minimize) are enabled,
    labeled with their conventional Windows shortcut, and dispatched by
    replaying the shortcut through the focused widget.
*   **Windows IME:** IMM32 composition handling turns in-progress IME text
    into Preedit events (rendered inline by the toolkit), commits finalized
    text once through GCS_RESULTSTR, and anchors the system composition and
    candidate windows to the focused editor's caret via
    `text_input_state_changed`.
*   **Windows Drag Source:** `Window::start_drag` now prefers a native OLE
    drag (`DoDragDrop`) for text and file payloads so drags can leave the
    process; in-process application data keeps using the synthetic drag.
*   **Windows Dark-Mode Chrome:** window frames (title bar, menu bar) follow
    the system color scheme through `DwmSetWindowAttribute`
    (`DWMWA_USE_IMMERSIVE_DARK_MODE`, with the legacy attribute fallback) and
    re-apply when the theme changes.
*   **Windows Preference Observation:** the backend observes
    `WM_SETTINGCHANGE`/`WM_THEMECHANGE` through a hidden utility window and
    pushes preference updates to `Application`, replacing the one-second
    registry polling fallback.
*   **Windows Input Fixes:** mouse events now carry real multi-click counts
    (double-click activation works), file dialogs are app-modal with the
    active window as owner, and the first window sets the process
    AppUserModelID from `WindowConfig::app_id` for taskbar grouping.
*   **Windows Tests:** the `win32_native` suite grows coverage for the
    KeyCode-to-virtual-key translation, accelerator building, multi-click
    counting, IME preedit conversion (BMP and astral characters), the drag
    data object's CF_HDROP/CF_UNICODETEXT round-trips, and the preference
    observation lifecycle.
*   **Vulkan GPU Coverage:** the Vulkan GPU path draws nested affine
    transforms (translation, scaling, rotation, reflection, and shear),
    stroked paths with round caps and joins, and arbitrarily deep clip stacks.
    Path and clip data share a reusable frame buffer with draw uniforms, clip
    intersections retain fractional rectangle edges, and repeated clips use
    the minimum coverage so antialiased edges stay correct. Singular and
    nonfinite transforms draw no pixels, and frames that exceed storage or
    allocation limits still fall back to software.
*   **Editable SpinButton:** `SpinButton` now derives from `TextField`. Values
    can be typed directly with locale-independent parsing and precision
    validation; an incomplete or out-of-range draft restores the last
    committed value, Escape discards the edit, Return commits and selects the
    formatted value, and focus loss restores formatted text. The arrows,
    Home, End, and normal text-editing keys share focus, the buttons are
    capped at the theme width, and the field measures the widest form of its
    range.
*   **Accessible Steppers:** `AccessibleAction::Increment` and
    `AccessibleAction::Decrement` let assistive technology step `SpinButton`
    values. macOS maps the control to the incrementor role and implements
    `accessibilityPerformIncrement` and `accessibilityPerformDecrement`.
*   **Accessible Tabs:** every `TabBar` tab owns an invisible header widget
    with its own accessible name, `Tab` role, selected state, and `Activate`
    action. Assistive technology sees individual tabs, and the bar's
    accessible value follows the selected label through insertion, renaming,
    removal, and clearing.
*   **Event Loop Waits:** `EventLoop::poll_timeout` bounds a native event wait
    by queued tasks, idle callbacks, and timer deadlines, and returns zero
    when work is already pending.

### Changed
*   **Widget Ownership:** `Window::set_child`, `Window::show_overlay`, and
    `Dialog::present` reject attached widgets before changing window state,
    and the new protected `Widget::replace_child` centralizes single-child
    replacement so a rejected candidate leaves the previous child attached
    and owned by its container. `Dialog` also clears its presented state when
    its host window goes away.
*   **Wayland Frame Pacing:** window repaints request a `wl_surface_frame`
    callback and run on the compositor's next frame, coalescing redraws
    instead of committing them immediately. Frame requests are applied by the
    next buffer commit, and show, hide, and teardown cancel or flush pending
    callbacks.
*   **Text Hit Testing:** the text shaper resolves hit tests against shaped
    clusters, and text fields use those bounds for caret placement.
*   **Software Rendering:** fully opaque rounded spans fill their interior
    without per-pixel blending while keeping the antialias ramp at fractional
    edges.
*   **Settings Durability:** `Settings::save` encodes the file before touching
    disk, writes and flushes an exclusive temporary file (a unique mkostemp
    name on Unix and a GUID name on Windows), syncs it, and atomically
    replaces the destination. Concurrent writers publish whole files, and a
    failed replacement removes its scratch file.
*   **SpinButton Formatting:** values format and parse with the classic
    locale, `set_precision` clamps to zero, and measurement follows the widest
    formatted range endpoint instead of a fixed minimum width.
*   **Release Gate:** Windows x64 joins the CI matrix and the release gate;
    the i686 cross-build stays advisory, and the SDK smoke check requires
    `imm32` in the pkg-config link line.
*   **Showcase:** the search field filters rows through `FilterListModel` and
    preserves a matching selection while counts update, split columns stack
    when their minimum widths cannot fit, the read-only settings sheet is the
    same preferences page on every platform, custom widgets and navigation
    carry accessible names, and the menus and status text no longer offer an
    Exit shortcut or claim a link was copied.
*   **Trading Terminal:** below the 1086-point breakpoint the workspace
    collapses into a five-tab compact layout with a scrollable order ticket
    and restores the split layout when the window grows. Cancel enables only
    for a selected working order with a tooltip and accessible description
    explaining the disabled state, orders and positions show empty-state
    hints, and selectors and chart zoom controls carry accessible names.
*   **Documentation:** the platform support reference documents the Vulkan
    transform, path, and clip coverage.
*   **Test Coverage:** new suites cover Vulkan transforms, paths, and deep
    clips, Wayland frame callbacks and shm release retries, fallback event
    loop wakeups and timer generations, atomic settings saves, SpinButton
    editing and stepping, per-tab and stepper accessibility, and the compact
    trading terminal layout and cancel state.

### Fixed
*   **Transparent Vulkan Replay:** damaged regions clear before transparent
    content is replayed, so stale pixels from the previous frame do not
    linger through localized redraws.
*   **Wayland Buffer Release:** when both shm buffers are busy, the surface
    remembers the skipped present and retries a full upload after a buffer
    release, including damage consumed before the retry.
*   **Event Loop Wakeups:** idle callbacks queued by a posted task run before
    the fallback loop sleeps, a worker-thread quit wakes and stops a sleeping
    loop without a rescue post, and a re-entrant poll no longer fires a due
    interval twice.
*   **Win32 Text Payloads:** clipboard and drag text reads stay within the
    locked allocation's extent, reject a missing terminator or an oversized
    allocation, and keep the lock scoped.
*   **List Summary:** list views describe a single row as "1 item" in the
    accessible summary.

## [0.5.0] - 2026-11-07

The fifth normal release of the NodalKit framework. 0.5.0 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.4.1 and adds a D3D12 rendering backend to the experimental
Windows target. D3D12 drives its own device, direct command queue, fence, and
flip-model swap chain through Microsoft's D3D11-on-12 runtime, while D3D11
keeps partial swap-chain copies; both share one device and presentation layer.
Windows gains hardware pixel-parity tests across both backends and multiple
scales, Clang AddressSanitizer and UndefinedBehaviorSanitizer builds, SDK smoke
checks for the new link surface, and renderer suites that report an unavailable
native GPU as a skip instead of a failure.

### Support Matrix for 0.5.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Added
*   **D3D12 Renderer:** `RendererBackend::D3D12` and `NK_RENDERER_BACKEND=d3d12` run Windows rendering on a D3D12 device, direct command queue, fence, and flip-model swap chain, submitting the shared drawing pipeline through Microsoft's D3D11-on-12 runtime. Wrapped swap-chain resources are acquired before copying and released and flushed before presentation, and resize and teardown drain the queue before releasing native buffers. Windows still prefers D3D11 automatically.
*   **DirectX Drawing:** both DirectX backends draw rectangles, rounded rectangles, borders, linear gradients, text, images, round-capped lines, distance-based shadows, paths of up to 128 points, and per-draw opacity on the GPU, with rounded clips up to eight levels. Affine transforms, larger paths, and deeper clipping rasterize the frame in software and upload it for presentation, and device loss recreates the device on a later frame or falls back to direct software presentation.
*   **Damage-Aware Presentation:** D3D11 copies partial swap-chain regions from dirty rectangles; D3D12 copies the complete retained scene into the current flip buffer so rotated buffers do not show stale pixels while scene drawing still respects damage. Frame diagnostics distinguish GPU draws, software uploads, and direct software presentation, and debug screenshots read back the rendered GPU texture, including uploaded fallback frames.
*   **DirectX Tests:** a Windows `directx_renderer` suite compares both backends with software at multiple scales across effects, paths, opacity, clipping, texture caches, fallback transitions, resize, and scale changes. `NK_REQUIRE_DIRECTX=1` requires hardware, and `NK_DIRECTX_DEBUG=1` enables the DirectX debug layers.
*   **Windows Sanitizers:** Clang builds accept `-Db_sanitize=address,undefined` on Windows through `ci/windows-asan-clang.ini`; Meson links the sanitizer runtime, rejects the debug CRT for AddressSanitizer, and adds the runtime directory to the test `PATH`.
*   **Renderer Skips:** `tools/run_renderer_test.py` maps a fully skipped Catch2 renderer suite to a Meson skip, so Vulkan, DirectX, and Metal suites report an unavailable native backend as skipped rather than failed. `NK_REQUIRE_VULKAN` and `NK_REQUIRE_DIRECTX` turn a missing backend into a failure.

### Changed
*   **Windows Backend Selection:** `RendererBackend` gains `D3D12`, `RendererBackendSupport` gains `d3d12`, and `NK_RENDERER_BACKEND` accepts `d3d12`, `dx12`, and `direct3d12`. `nodalkit.pc` publishes `d3d12`, the Windows SDK smoke check creates both DirectX renderers, and the trace-capture harness validates D3D12 output.
*   **DirectX Device Layer:** the D3D11 renderer moves from `d3d11_renderer.cpp` to `directx_renderer.cpp` and shares device creation and presentation with D3D12 through `directx_device.{h,cpp}`.
*   **Theme Changes:** windows relayout when the application theme selection changes, so density and font changes update geometry as well as pixels.
*   **Vulkan Validation on Windows:** `tools/run_vulkan_validation.py` loads `vulkan-1.dll`, locates SDK validation layers through `VULKAN_SDK` when `VK_LAYER_PATH` is unset, and joins layer names with the platform path separator.
*   **Documentation:** the platform support reference documents DirectX rendering, backend selection, GPU coverage, fallback limits, debug layers, and validation commands, and the Windows support matrix adds local verification and sanitizer instructions.
*   **Test Coverage:** the tooltip traversal test starts from an explicit control instead of relying on native activation focus.

### Fixed
*   **DirectX Image Draws:** image and text draws use a constant buffer sized for `ImageDrawConstants` instead of the larger path buffer, so `UpdateSubresource` copies the correct payload.
*   **Message Catalog Wide Paths:** catalog errors and load failures format `std::filesystem::path` through `path.string()`, so message catalogs compile and report wide native paths on Windows.
*   **DirectWrite Callbacks:** the DirectWrite text layout callbacks are marked `override` explicitly.

## [0.4.1] - 2026-11-07

The fifth patch release of the NodalKit framework. 0.4.1 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.4.0 and paces macOS redraws through a per-window display
clock. Redraws follow the window's display refresh rate, pause when the window
stops requesting frames, and resume on the next invalidation, while timers and
posted tasks keep their independent runtime pump. Metal presentation joins the
native layer transaction while the clock is active, window teardown cancels the
clock and queued frames, and the diagnostics reference documents the resulting
timing behavior.

### Support Matrix for 0.4.1
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Changed
*   **macOS Frame Pacing:** On macOS 14 and later, redraws coalesce through a display clock attached to each window. The clock follows the display's refresh rate, pauses after the window goes idle, resumes on the next invalidation, and falls back to the posted-frame path when a display link is unavailable or stalled. Window teardown cancels its clock and queued frames.
*   **Metal Presentation:** While a display clock is active, Metal commits its command buffer, waits until it is scheduled, presents the drawable, and flushes the Core Animation transaction so layer updates join the same frame. The command-buffer presentation path is unchanged for windows without a clock.
*   **Diagnostics:** `FrameDiagnostics::queue_delay_ms` includes display-clock waiting, and the diagnostics reference documents the clock, fallback, and presentation contract.
*   **Test Coverage:** macOS tests cover display-clock lifecycle under active, paused, unavailable, teardown, and idle-resume conditions, Metal presentation with and without transaction mode, and toolbar lifetime in occluded windows.

## [0.4.0] - 2026-11-07

The fourth normal release of the NodalKit framework. 0.4.0 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.3.4 and rounds out application chrome and navigation: window
titles, navigation and view stacks, search bars, revealers, popovers, tooltips,
overflowing toolbars and header bars, richer tabs, breadcrumbs, menus,
preference rows, status bars, feedback widgets, and keyboard scrolling. Model
and text paths cache visible rows, sort keys, line widths, content extents, and
CoreText metrics, while scrolling honors precise deltas and chains at viewport
boundaries. macOS and Metal object lifetimes are hardened, performance captures
are gated on reproducible work counters, and a simulated trading-terminal
example joins the tree.

### Support Matrix for 0.4.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Added
*   **Window and Headerbar Chrome:** `WindowTitle` renders a title with an optional subtitle, and headerbars can show a title widget, center titles with `HeaderbarCenteringPolicy::Loose` or `Strict`, show a contextual back button, and move trailing actions that do not fit into an overflow popover.
*   **Navigation Stack:** `NavigationStack` pushes and pops titled pages, reports depth changes, and binds a headerbar so its back button follows the stack.
*   **View Stack:** `ViewStack` switches peer pages and binds a `SegmentedControl` as its switcher, keeping segments and selection synchronized in both directions.
*   **Search Bar:** `SearchBar` starts as a button, reveals a `SearchField` on activation, and reports text changes, submissions, and revealed state; Escape or the cancel control collapses it and restores focus.
*   **Revealer and Banners:** `Revealer` animates a child's height with reduced-motion support, and `Banner` now collapses and expands through it.
*   **Anchored Popovers:** `Popover` anchors to a widget, flips above when the window lacks room, draws an arrow back to its anchor, takes focus while open, and dismisses on Escape or an outside press while returning focus.
*   **Tooltips:** widgets show a tooltip after a hover delay and immediately on keyboard focus, and store the text as the accessible description.
*   **Toolbar and Tab Overflow:** `Toolbar` moves items that do not fit into an overflow popover and moves focus with arrow, Home, and End keys; `TabBar` tabs accept symbolic icons, close buttons, and page widgets, and overflow into a menu.
*   **Breadcrumbs:** breadcrumbs support keyboard navigation, overflow for long paths, and `on_navigate()` with the chosen depth.
*   **Menus and Split Buttons:** `MenuButton` and `SplitButton` combine a primary action with a context menu; context menus accept native menu items with separators, one level of submenu, and shared action groups with checked and disabled state; `ShortcutLabel` draws accelerator text in menus.
*   **Button Content:** `ButtonContent` composes a label, symbolic icon, and chevron for buttons, and menu and split buttons reuse it.
*   **Preferences Rows:** `ActionRow` and `ExpanderRow` join `SwitchRow`, `ComboRow`, and `EntryRow`, and new `PasswordRow` and `SpinRow` cover secret and numeric settings.
*   **Status Bar Widgets:** status bar segments can hold widgets, trailing text is supported, and a resize grip resizes the bottom-trailing corner of resizable windows with client-side decorations.
*   **Feedback Widgets:** `LevelBar` reports a meter value with a meter accessibility role; `Badge` gains count, capped-count, dot, and status modes; `InfoBar` gains severity levels and a status role; `Avatar` draws a person mark and presence status; toasts carry an action label and pause their timeout while hovered.
*   **Busy Overlay:** `BusyOverlay` keeps a page visible under a scrim with a spinner and message while blocking its pointer and keyboard input.
*   **Link Button and About Logo:** `LinkButton` reports a target string on click, Return, or Space with a link role and cursor, and `AboutInfo::logo` centers a mark above the application identity.
*   **Dialog Buttons:** dialogs add custom response buttons and paint buttons as destructive actions.
*   **Keyboard Scrolling:** focused scroll areas scroll with arrow, Page Up, Page Down, Home, and End keys.
*   **Self-Driven Indeterminate Motion:** progress bars and spinners advance their indeterminate animation from internal timers while shown in a visible window, holding still under reduced motion, when hidden, or when detached.
*   **Sort Key Mode:** `SortListModel::set_sort_key()` sorts by a string extracted once per source row in ascending or descending order and preserves source order for equal keys.
*   **Trading Terminal Example:** a simulated market example with a candlestick chart, watchlist, order ticket, orders and positions tables, and a `just trading-terminal` recipe.

### Changed
*   **Scrolling:** `ScrollArea`, `ListView`, `DataTable`, `GridView`, and `TreeView` honor precise trackpad deltas in logical pixels, release unchanged scrolls so a nested viewport continues them, and cache measured content extents so scrolling skips layout.
*   **Model Refresh:** `TreeModel` caches visible rows with a reverse node-to-row index, and `DataTable` sorts from cached keys and requests layout only when the row count changes.
*   **Text Caches:** macOS `CoreTextShaper` caches font handles and measurements in bounded caches that clear on scale-factor or system-font changes, `TextArea` reuses line widths across edits and composition, and the showcase reuses wrapped text layouts.
*   **Backdrops:** `VisualEffectView` forces an opaque backdrop when the theme requests reduced transparency.
*   **Logging:** log messages record the source location of the call that produced them.
*   **Event Loop:** `EventLoop::post()` returns false when the loop no longer accepts tasks.
*   **Service Locator:** `ServiceLocator::get()` returns an empty pointer for a missing or mismatched service instead of throwing.
*   **Result Misuse:** `Result::value()` and `Result::error()` abort in debug and release builds when the wrong state is accessed.
*   **Desktop Palettes:** `GtkPalette` is renamed to `DesktopPalette` and loads `@define-color` entries from desktop theme stylesheets; theme names must be one path segment and combined stylesheets are limited to 1 MiB.
*   **Settings:** stores reject files larger than 1 MiB, require the application name to be one path segment, and write owner-only files that are flushed before the atomic replace.
*   **Performance Baselines:** baseline comparison lives in `tools/trace_capture_baseline.{h,cpp}` with selectable `timed` and `counters` policies; macOS runs text-, list-, and animation-heavy captures against software and Metal fixtures, gating frame counts, work counters, GPU uploads, draw calls, and shape-cache reuse while reporting wall-clock comparisons as advisory.
*   **Test Coverage:** the public API audit covers the new symbols, and macOS tests cover surface and toolbar lifetimes, Metal output against the software renderer, warm texture reuse, and a constrained drawable pool.

### Fixed
*   **macOS Window Lifetime:** surface teardown now releases the window, content view, delegate, tracking areas, and toolbar, including its delegate and search field, and toolbar replacement or removal detaches callbacks before releasing the previous toolbar.
*   **Metal Alpha Blending:** Metal now uses the software renderer's premultiplied-alpha blend factors, so translucent content matches CPU output.
*   **Secure Text Entry:** password fields mark their input state as secure, enable macOS secure event input while focused in the active key window, bypass IME composition for secure keyboard entry on macOS, and send Wayland sensitive-data hints with surrounding text bounded to 4000 bytes.
*   **AT-SPI Replies:** AT-SPI actions reply on the UI thread with the action result, and each request produces one exception-safe reply even when the task cannot be posted.
*   **Timed Animation:** stopping an animation freezes it at its current value, and sampling at or past the duration latches completion for later `value()` calls.
*   **Grid Captions:** grid view captions center horizontally within their tiles.

## [0.3.4] - 2026-11-06

The fourth patch release of the NodalKit framework. 0.3.4 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.3.3 and hardens the macOS Metal renderer. Metal resources are
owned and released deterministically, textures upload through shared memory on
Apple GPUs and through padded private staging buffers elsewhere, wrapped text
is shaped at its device-scaled width, and software recovery replays a scene the
renderer owns instead of borrowing the caller's tree. Fractional damage,
invalid framebuffers, and allocation or upload failures now recover without
stale or dropped frames, with a new Metal regression suite covering fallback,
uploads, damage, and teardown.

### Support Matrix for 0.3.4
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Fixed
*   **Metal Software Fallback:** Paths, affine transforms, opacity, gradients, and shadows previously disappeared on Metal; they now route to the software path. The renderer owns a recovery copy of the GPU-renderable tree, including borrowed image pixels, so fallback presentation still works after the caller releases the tree. Unsupported node kinds and failed deep copies fall back for the whole frame instead of drawing partially.
*   **Metal Frame Validation:** Zero, negative, NaN, and overflowing logical or scaled framebuffer dimensions are rejected before allocation, damage collection, or surface presentation. Damage regions are rounded outward to whole device pixels, so fractional damage no longer leaves stale edges.
*   **Metal Texture Failures:** Allocation or upload failures while encoding image and text commands now abandon GPU encoding and present the whole frame from software instead of silently dropping content. Failed drawables, command buffers, encoders, and fallback textures present the current software frame.
*   **Metal Resource Lifetime:** Texture cache entries retain and release their textures, and shader functions, pipeline descriptors, samplers, buffers, pipelines, the library, the command queue, the device, and scene textures are released, including when a scene texture is resized or a renderer is destroyed. Per-frame staging textures are released after GPU completion, so fallback presentation no longer leaks device allocations.

### Changed
*   **Metal Texture Uploads:** Textures use shared storage on Apple GPUs and a 256-byte-aligned private staging buffer with blit copies on other GPUs such as Intel and AMD Macs. Shader uniform structs are 16-byte aligned and size-checked at compile time, and shaped-text cache keys include the wrapping width.
*   **Metal Text Wrapping:** `TextNode::max_width()` is honored at the device scale with `TextShaper::shape_wrapped()`, matching the software renderer's wrapped layout.
*   **Metal Test Coverage:** `tests/metal_renderer_test.mm` runs on macOS with the Metal debug layer and isolates the inspected renderer from the class linked in `nk_dep`. It covers unsupported-node fallback, wrapping by width, fractional damage clearing, scene invalidation, deferred upload ownership, drawable failure, padded private uploads, texture-failure recovery, and cache and scene release.

## [0.3.3] - 2026-11-05

The third patch release of the NodalKit framework. 0.3.3 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.3.2 and moves Vulkan lines, gradients, shadows, and nested
opacity onto the GPU, adds application-managed image revisions and texture
diagnostics counters, and hardens Vulkan device selection, texture uploads,
synchronization, and recovery. Linux CI now checks synchronization and injected
frame failures with validation layers.

### Support Matrix for 0.3.3
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Added
*   **Streaming Image Revisions:** `ImageNode::set_content_revision()` and `content_revision()` let applications declare when mutable pixel buffers change while keeping their storage address. `SnapshotContext::add_image(dest, data, width, height, scale, revision)` supplies the revision at draw time, so GPU backends can skip content hashing; a revision must change with the pixels and must not repeat for different contents at the same address.
*   **Texture Diagnostics Counters:** `RenderHotspotCounters` reports `texture_allocation_count`, `texture_upload_byte_count`, `texture_upload_batch_count`, and `texture_cache_byte_count` for each frame. The fields round-trip through frame diagnostics JSON, and older artifacts load them as zero.

### Fixed
*   **Vulkan GPU Drawing:** Lines, dropdown chevrons, gradients, box shadows, and nested opacity render through the GPU pipeline instead of forcing a software upload. Paths and affine transforms use a working software-upload fallback instead of disappearing; software path joins blend once, and affine layers preserve negative source coordinates and clipping. Wrapped text is shaped at the device-scaled wrapping width.
*   **Vulkan Synchronization and Recovery:** Presentation semaphores follow swapchain images, resource mutation waits for submitted work, and the fence is reset immediately before submission. Failed recording, fence reset, and submission recover without hanging; software presentation tears down WSI before committing a `wl_shm` buffer instead of mixing explicit-sync state with software buffers. Render-pass and acquisition barriers cover their actual accesses.
*   **Vulkan Device Selection:** Candidate devices must support presentation, the swapchain extension, usable surface formats, required surface usage, and linear-filtered RGBA textures. Swapchain recreation selects a supported composite-alpha mode and rejects zero-sized or oversized extents instead of silently falling back.

### Changed
*   **Vulkan Uploads and Memory:** Texture uploads share a persistent staging buffer and are recorded into the frame submission instead of waiting on a separate submit. Streaming images reuse their GPU allocation, and the texture cache enforces a 96 MiB budget by evicting cold allocations before growing. Image dimensions are validated against device limits, and frame diagnostics expose allocation, upload, batch, and residency counters.
*   **Vulkan Validation:** `tests/vulkan_renderer_test.cpp` exercises texture batching, allocation reuse, wrapped text, and recovery at runtime. `tests/vulkan_fault_injection.cpp` injects recording, fence-reset, and submission failures through an `LD_PRELOAD` interposer, and `tools/run_vulkan_validation.py` turns synchronization and validation-layer messages into test failures. Linux CI runs the gate with Khronos validation layers.
*   **Documentation:** The platform-support reference documents the Vulkan GPU draw path, software fallbacks, the 96 MiB texture budget, revision rules, and the validation command. The diagnostics reference documents the new texture counters and `gpu_present_path`.
*   **C++ ABI:** `ImageNode` gained a content-revision member and `RenderHotspotCounters` gained four texture counters. Rebuild the library and all C++ consumers together: the class and aggregate layouts changed.

## [0.3.2] - 2026-11-05

The second patch release of the NodalKit framework. 0.3.2 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.3.1 and adds external file and text drops on Wayland,
accessible command children for menus and dropdowns, and an explicit safe
default response for dialogs. It also applies accessibility text scaling
consistently across measurement and snapshots, keeps focus and drops inside the
active modal, wraps dialog content in narrow panels, and preserves line strokes
in the Vulkan renderer.

### Support Matrix for 0.3.2
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Added
*   **Wayland File and Text Drops:** External `text/uri-list` and text offers from other Wayland clients are routed to widget drop targets with `external` set, including Enter, Motion, Leave, and Drop. Transfers are asynchronous and bounded to 16 MiB and two seconds, accept Copy only, decode percent-escaped local file URIs (including `localhost`), reject remote hosts and non-file URLs, and cancel on selection changes, surface teardown, or malformed payloads. File lists are limited to 4096 entries, and receiving a URI never downloads a file. `Window::start_drag()` remains an in-process source.
*   **Menu and Dropdown Accessibility:** `ContextMenu` and `MenuBar` expose their commands as menu-item children with stable identities across reopening, live enabled and checked state, and an Activate action that respects open, enabled, and modal conditions. `ComboBox` exposes its choices only while the popup is open, marks the selected option, and supports Activate on the field and each option. Dismissed, detached, disabled, and modal-covered commands reject activation. The live AT-SPI check now exercises menu and dropdown activation.
*   **Safe Dialog Defaults:** `Dialog::set_default_response()` chooses the response focused on presentation and used for unhandled Return/Space, so destructive confirmations can start on Cancel; the first button remains the fallback when that response has no button.

### Fixed
*   **Modal Focus and Drop Containment:** Programmatic focus stays inside the top visible modal, and external drops never reach content behind a modal even outside its bounds. Drag bubbling keeps its target alive when a handler detaches it, hovered drop state is cleared on detach, and focus restoration falls back to the first attached focusable control when the previous target is gone.
*   **Accessibility Text Scaling:** Widget measurement and snapshot text share one accessibility text scale clamped to the theme's `text-scale` token, so labels, preference rows, dialogs, and controls size from the same nominal logical fonts. TextField and CommandPalette no longer apply a duplicate font scale, Label invalidates cached height-for-width results when the scale changes, and menu, combo, and log line heights follow the scaled text.
*   **Dialog Layout:** Response buttons wrap inside narrow allocations and follow scaled control heights, while titles and messages wrap within the panel instead of overflowing.
*   **Vulkan Line Strokes:** Vulkan preserves line strokes, including dropdown chevrons, by handing them to the software-upload fallback instead of silently omitting them.

### Changed
*   **Documentation:** The new "Receive external files and text" how-to covers drop handlers, payload limits, URI rules, and modal routing. The accessibility how-to now documents shared text scaling, cache invalidation, command semantics, and safe dialog defaults. `tools/atspi_live_check.sh` also finds an AT-SPI bus launcher installed under `/usr/lib/at-spi-bus-launcher`.

## [0.3.1] - 2026-11-04

The first patch release of the NodalKit framework. 0.3.1 keeps the widget
tree, layout system, theming, diagnostics, accessibility bridges, and platform
integration of 0.3.0 and adds native menu roles for the standard editing and
window commands, list accessibility semantics, focus reveal inside nested
scroll areas, and line rendering in the Metal renderer. It also closes native
toolbar input while a modal overlay is up and makes macOS accessibility and
surface teardown safe when AppKit re-enters the toolkit.

### Support Matrix for 0.3.1
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Added
*   **Native Menu Roles:** `NativeMenuRole` and `NativeMenuItem::native_role` route Undo, Redo, Cut, Copy, Paste, Select All, Minimize, and Bring All to Front through the platform's active responder instead of the item's callback; a native role takes precedence, and platforms without native menus keep dispatching `action_name`. On macOS the editing roles reach toolkit editors and native toolbar search fields through the same key events as the application shortcuts, and they are disabled when no text input is active.
*   **Focus Reveal in Scroll Areas:** `ScrollArea::reveal_child()` scrolls a descendant into view with a four-pixel gutter, keeps an oversized descendant that already spans the viewport in place, and otherwise aligns it to the nearest edge. It re-allocates immediately so an enclosing viewport can reveal the descendant too. Keyboard focus reveals the focused widget through every enclosing scroll area; pointer focus does not scroll, so press and release stay over the clicked control.
*   **List Accessibility:** `ListView` exposes a list role whose value is the current row text with its position (for example "Alpha, item 1 of 2") and whose description carries the item and selection counts, with an Activate action that emits `on_row_activated()` for the current row. The value follows model resets, appends, clears, and selection changes.

### Fixed
*   **Native Toolbar During Modals:** macOS toolbar buttons and the search field are disabled while a toolkit modal overlay is visible, keyboard focus returns to the toolkit content, and toolbar activation and search-submit callbacks are filtered while a modal is up. Toolbar items also opt out of AppKit autovalidation so their enabled state follows the toolkit instead of the responder chain.
*   **Toast Overlay Accessibility:** The toast overlay marked its whole content subtree hidden from assistive technology whenever a toast appeared. The overlay is now a named group and the toast surface is a Status element exposed only while a toast is visible, so the content stays reachable.
*   **macOS Accessibility Teardown:** Accessibility elements are detached from the window tree before `NSAccessibilityUIElementDestroyedNotification` is posted, so AppKit cannot query an element that is already retiring, and `Window::accessibility_roots()` now returns nothing while a window is being destroyed.
*   **macOS Surface Teardown:** `MacosSurface` detaches its window delegate, view, and toolbar callbacks before removing the toolbar, because removal can synchronously resize the window and re-enter the retiring surface.
*   **Metal Line Rendering:** The Metal renderer draws `LineNode` segments, including zero-length points, with their thickness, antialiasing, and active clip regions; previously every segment a widget painted through `SnapshotContext::add_line()` was dropped on Metal.

### Changed
*   **Showcase Commands:** The showcase menu bar, native app menu, command palette, and Preferences button share one `ActionGroup`; each menu item is registered as an action and dispatches through a single command handler that also drives the standard editing keys and window commands. A disabled action demonstrates group-wide state.
*   **Showcase Layout:** Inset stages, padded stages, and split columns measure their content against the width they are allocated, minus padding and border, so long text wraps instead of overflowing as the window narrows.
*   **Build:** The lint recipes pass `-Wno-error=c2y-extensions` and `-Wno-unknown-warning-option` to clang-tidy, so newer clang releases do not fail the lint gate on C2y extension warnings from the C++23 headers.
*   **C++ ABI:** `NativeMenuItem` gained a `native_role` member, `PlatformBackend` gained the `set_native_toolbar_blocked()` virtual method, and `ScrollArea` gained `reveal_child()`. Rebuild the library and all C++ consumers together: the aggregate layout and the backend virtual interface changed.

## [0.3.0] - 2026-11-02

The third normal release of the NodalKit framework. 0.3.0 keeps the widget
tree, layout system, theming, diagnostics, and platform integration of 0.2.0
and adds shared actions and shortcuts, a public Box container, UTF-8 message
catalogs, asynchronous clipboard reads, safe cross-thread task posting, and
window state notifications. It also ships discoverable macOS and Linux
accessibility bridges, completes multiline editing, composition, selection,
and undo/redo across the built-in editors, and reworks the Linux showcase
around a full-height GNOME sidebar shell.

### Support Matrix for 0.3.0
*   **Linux Wayland:** Primary Release Target, CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** The macOS and Linux
    accessibility bridges now ship, but real-user validation for those and
    native IME paths is still ongoing.

### Added
*   **Navigation Split Sidebar Visibility:** `NavigationSplitView::set_show_sidebar()` hides the sidebar in the expanded layout. Collapsed navigation still selects its pane with `set_show_content()`.
*   **Asynchronous Clipboard Reads:** `Application::read_clipboard_text_async()` reads clipboard or primary-selection text without blocking the UI thread. Wayland transfers are bounded to 16 MiB and two seconds, yield between chunks, and cancel when the selection changes or the backend shuts down. TextField and TextArea use the asynchronous path for paste.
*   **Safe Cross-Thread Task Posting:** `EventLoop::task_poster()` returns a thread-safe handle that becomes a no-op after loop destruction, and `EventLoop::wake()` wakes the native loop when work arrives from another thread.
*   **Window State Notifications:** `Window::on_window_state_changed()` reports window-manager-confirmed state changes, whether requested by the application or initiated by the platform. `StatusBar` also supports secondary trailing text.
*   **Basic Localization:** `MessageCatalog` loads strict UTF-8 `.nkstrings` files and translates stable message IDs with named placeholders, escaped text, literal braces, visible missing-message fallbacks, and atomic reload errors. Applications choose catalogs and refresh widget text themselves; plural rules, locale detection, and locale-aware number/date formatting are outside this dependency-free API.
*   **Shared Actions and Shortcuts:** `Action` exposes enabled and checkable/checked state notifications; `ActionGroup` propagates changes and supports shared lookup and removal. Buttons, toolkit menus, and command palettes bind directly to shared commands. Window shortcuts use translated keys, exact modifiers, opt-in repeats, weak focus scopes, and modal isolation. The `shared_actions` example demonstrates all four activation paths.
*   **Public Box Container:** `nk::Box` provides rows and columns with ordered child management, mutable orientation, spacing, and homogeneous sizing. The counter example and first-application tutorial use it directly instead of defining a container subclass. Layout-managed widgets honor padding when measuring, allocating, and answering height-for-width queries; attaching null, already attached, or cyclic children is rejected.
*   **Live AT-SPI Check:** `tools/atspi_live_check.sh` runs an application on a private accessibility bus and drives it with libatspi, the library screen readers use. It checks discovery, the tree, roles, states, extents, text, actions, and focus and name-change events. Linux CI runs it against `accessibility_probe`.
*   **macOS Accessibility Bridge:** Widgets with an accessible role appear as NSAccessibility elements below the window's content view, with mapped roles and subroles, names, values, descriptions, enabled/focused/selected state, frames, hit testing, focus, press, and text-field length and selection. Each widget keeps one identity for its lifetime; proxies that AppKit still holds after their widget or window is gone answer as defunct elements. While a modal dialog is shown, only the dialog is exposed, and disabled or covered controls reject press and focus. Focus and focused-value changes are announced after toolkit events, and widget debug names are exposed as accessibility identifiers for UI automation.
*   **Input-Method Replacement Ranges:** `TextInputEvent::replacement_range` (a `TextInputRange` of committed UTF-8 byte offsets) lets a Commit or Preedit replace existing text instead of the selection, as accent pickers and reconversion require. TextField, SearchField, and TextArea apply a replacement commit as one undo step, widen ranges to whole code points, and restore the previous caret when a composition over existing text is cancelled.
*   **Composition State:** `WidgetTextInputState` and `WindowTextInputState` report `composing` so platform backends can drop native composition state after an editor ends it.
*   **Multiline Composition:** `TextArea` renders preedit text and its selection, reveals the composed caret across lines, and reports committed surrounding text through `text_input_state()`. Composition commits are undoable as one step; cancellation preserves committed text and selection.
*   **Multiline Selection and History:** `TextArea` supports Shift navigation, drag/Shift-click selection, double-click word selection, triple-click line selection, select-all, clipboard cut/copy/paste, primary-selection paste, and undo/redo. Public selection queries return UTF-8 byte offsets. The multiline example and installed-SDK smoke test exercise the expanded API.
*   **Multiline Viewport Example and Queries:** `multiline_input` demonstrates scrolling, pointer placement, navigation, and read-only behavior. `TextArea::cursor_position()` and `text_input_caret_rect()` expose the caret byte offset and scrolled window-coordinate bounds.
*   **Search Editing Example:** `search_input` demonstrates toolkit search editing, change notifications, and submission. Dedicated regressions cover selection, clipboard, undo/redo, composition events, caret scrolling, clear cancellation, and rendering bounds; the installed SDK smoke test now exercises search through `TextField`.
*   **Live Renderer Screenshots:** `Renderer::read_back_frame()` copies the last presented frame to CPU memory (software and Vulkan), and `WindowInspector::capture_debug_screenshot()` exposes it with the `source_backend` it came from. Debug screenshots and bundles now capture real Vulkan output instead of a software re-render; the bundle manifest records the source under `screenshot_source`.

### Fixed
*   **Secure Entry Clipboard:** Secure TextField no longer copies or cuts plaintext into the clipboard or primary selection.
*   **Cross-Thread Signal Delivery:** Queued signal arguments now own string-view text and const-span elements, and disconnected or destroyed signals cancel deliveries that have not started. Unsupported borrowed or non-copyable payloads are rejected instead of being queued unsafely.
*   **Object and Service Lifetimes:** Retained widgets detach safely when a parent or window is destroyed, replaced services are destroyed outside the ServiceLocator lock, image snapshots retain their pixels, and worker-thread image updates defer redraws to the UI thread.
*   **Atomic Settings Saves:** `Settings::save()` writes and closes a temporary file before atomically replacing the destination, preventing interrupted saves from truncating existing settings.
*   **Native Event-Loop Wakeups:** Posted work and completed Wayland file-dialog requests now wake the native event loop promptly on Linux, macOS, and Windows instead of waiting for unrelated platform activity.
*   **Invalid Render Dimensions:** Zero, negative, overflowing, and otherwise invalid bitmap or framebuffer dimensions are rejected before allocation or native surface use.
*   **Shared Editor Composition:** TextField, SearchField, and TextArea share preedit state and surrounding deletion. Preedit visually replaces the current selection, empty commits cancel it, and deletion preserves supported character clusters and hard-newline boundaries. Secure TextField also masks preedit during painting.
*   **macOS Marked Text:** Ordinary keys during composition now reach the input context before editor commands. Native marked/selected ranges convert between Cocoa UTF-16 units and toolkit UTF-8 bytes, including surrogate pairs. The Cocoa input client honors replacement ranges, answers substring queries from the committed text with the marked text in place, keeps marked text on `unmarkText` instead of discarding it, commits marked text before a click moves the caret, discards the input context's marked text when an editor ends the composition, and refreshes candidate placement after scrolling, resizing, or moving the window. Candidate windows still anchor to the caret rather than the requested range, point-to-character queries return no index, and live input-method validation remains outstanding.
*   **Secure Entry Input State:** Secure TextField no longer exposes its text, caret offset, or selection through `text_input_state()`; input methods receive caret geometry only. Previously the Wayland backend forwarded password text to the input method as surrounding text.
*   **Shared Editor Undo:** TextField, SearchField, and TextArea use a private buffer for text, caret/anchor, replacement, and history. Undo restores the pre-edit selection, changing edit kind starts a new undo group, and editing after undo discards stale redo. Word helpers and clipboard access are shared by the built-in editors.
*   **Pointer Drag Routing:** Window sends pointer motion to the pressed widget until release, allowing text selection to continue beyond widget bounds while hover tracking follows the pointer.
*   **TextArea Viewport:** Multiline content now scrolls vertically and horizontally, including precise deltas and Shift+wheel. Clicks place the caret at a complete character boundary in the visible line. Editing, navigation, focus, and resizing reveal the caret; pointer focus preserves the clicked viewport. Text and the empty-editor caret are clipped to the padded viewport. Read-only areas allow navigation and scrolling while rejecting edits.
*   **SearchField Editing:** Search now reuses the single-line editor for pointer and keyboard selection, clipboard shortcuts, undo/redo, composition events, and horizontal caret scrolling. Enter emits the current query once. Escape cancels composition before clearing the query; the clear button clears on release inside its bounds. Clearing is undoable.
*   **Single-Line Editor State:** Surrounding-text deletion preserves UTF-8 character boundaries and can be undone. Read-only editors reject undo/redo and preedit input, switching to read-only cancels composition, and undo/redo discard stale preedit. Programmatic text replacement reveals the caret, and text/selection painting stays inside editor bounds.
*   **Multiline Unicode Editing:** `TextArea` now shares `TextField`'s character-boundary helpers for deletion and horizontal navigation. Editing accented text, Cyrillic, CJK, combining marks, and supported emoji clusters no longer splits their UTF-8 bytes. Navigation after a trailing newline stays within the text instead of allowing a later insertion to throw.
*   **Disabled ComboBox Styling:** Disabled combo boxes use muted borders and chevrons across theme families. The macOS chevron capsule also loses its active accent fill in light and dark mode.
*   **Dangling Dirty Widgets:** A widget that queued a redraw and was destroyed before the next frame (for example a dialog closing inside key dispatch) stayed in the window's dirty list as a raw pointer and was dereferenced during damage collection. Widget destruction and detachment now purge the entry, and `Window` tears its widget tree and overlays down while its own state is still alive so the purge never touches a half-destroyed window.
*   **macOS Accessibility Crash:** Any assistive-technology query (VoiceOver, Accessibility Inspector) crashed with `SIGTRAP` in `NSAccessibilityChildren`: the bridge rebuilt ephemeral element objects on every query and never retained their child arrays, so AppKit's accessibility cache kept pointers to freed objects. The bridge now keeps one retained proxy per widget identity (see macOS Accessibility Bridge).
*   **Accessible Dialog Buttons:** Dialog response buttons are real `Button` widgets instead of painted rectangles, so VoiceOver, Orca, and keyboard users can reach and press them; before, a screen-reader user could not confirm or cancel a dialog. Presenting a dialog focuses its Accept button (else the first) and closing restores the previous focus. Escape and Return keep their response behavior, Tab stays inside the dialog, and buttons use the standard button style.
*   **Linux Screen Reader Discovery:** Applications now register with the AT-SPI registry, so Orca and other assistive technologies can find them; before, the accessibility objects existed but no client could discover the application. The D-Bus objects follow the at-spi2-core interface definitions: object references, two-word state sets, and numeric roles; child-at-index, index-in-parent, application, and attribute queries; extents by coordinate type, hit testing, and focus; action names with the default action first; character-based text; application properties including the registry-assigned id; and the bulk cache interface. Focus, state, name, children, text, and window-activation changes are announced as AT-SPI events, and the tree refreshes after every event-loop iteration that did work while a client is using it.
*   **Linux Accessibility Identities:** AT-SPI object paths embed each widget's lifetime identity instead of its position in the tree, so a path a client holds keeps naming the same widget, and actions no longer reach the wrong widget after the tree changes or inside dialogs. Actions pass the same visibility, modality, and enabled checks as on macOS. The snapshot refreshes after input events and whenever a client queries it, instead of only when a window is created. Text offsets count characters, so non-ASCII text no longer splits a character or produces invalid UTF-8.
*   **Secure Entry Accessible Value:** Secure TextField exposes one bullet per character as its accessible value instead of its plaintext, in the widget debug tree, the AT-SPI snapshot, and on macOS.
*   **Sanitizer Test Budget:** The `basic_app` suite carries an explicit Meson timeout so instrumented Vulkan drivers no longer trip the default 30s limit.
*   **Build:** The Vulkan renderer no longer redefines `WIN32_LEAN_AND_MEAN` and `NOMINMAX` on Windows, which failed every Vulkan-enabled Windows build under `-Werror` because the build already defines both on the command line.
*   **Build:** Removed the orphaned `src/platform/window_inspector.cpp`, whose contents had already moved into `window.cpp`.

### Changed
*   **Linux Showcase:** The header bar sits over the content, with the sidebar running the full height beside it. The Settings rows now show or hide that sidebar and apply Comfortable, Standard, or Compact density. Separate macOS and Linux screenshots are included, each collapsed and shown at a small width.
*   **Documentation:** `docs/` is reorganized along the Diátaxis framework into `tutorials/`, `how-to/`, `reference/`, and `explanation/` with an index at `docs/README.md`. The former guides are split by purpose; the application skeleton is now a tutorial whose code compiles against the current headers (the previous version constructed `nk::Widget` directly, which its protected constructor forbids), and the support-bundle snippet passes a string to `save_debug_bundle()` as its signature requires.
*   **Multiline Navigation:** Home/End move within the current line; Control or Command plus Home/End moves through the document. Up/Down and Page Up/Page Down use a retained horizontal position measured in pixels, including across short lines. Lines remain unwrapped and overflow horizontally. TextArea supports toolkit composition events; complete native IME integration and platform validation remain open.
*   **C++ ABI:** `SearchField` now derives from `TextField`, retaining its existing public methods and adding inherited editor operations. `TextField` exposes protected content-rendering and geometry hooks. `TextInputEvent`, `WidgetTextInputState`, and `WindowTextInputState` gained members. Rebuild the library and all C++ consumers together: the class layout and virtual interface changed.

## [0.2.0] - 2026-08-30

The second normal release of the NodalKit framework. 0.2.0 keeps the widget
tree, layout system, theming, accessibility scaffolds, and diagnostics stack
of 0.1.0 and adds cross-platform drag and drop, native save/open dialogs, a
persistent settings store, GNOME-style adaptive navigation widgets, native
Win32 integration, and a much broader automated test and CI surface.

### Support Matrix for 0.2.0
*   **Linux Wayland:** Primary Release Target, now CI-tested against a real
    headless Wayland compositor with a software Vulkan device.
*   **macOS:** Secondary Release Target (supported while CI remains green).
*   **Windows:** Support exists but is highly experimental. It must not be
    considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal remain experimental and
    earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** Real-user validation for these
    paths is still ongoing.

### Added
*   **ServiceLocator:** Application-level dependency injection container for registering and resolving service interfaces, with mock injection support for tests.
*   **StateStore:** Unidirectional data flow (MVI) state container template; views observe `state()` and mutate only through dispatched intents. Re-entrant dispatch from observers is supported.
*   **AbstractTableModel & AbstractTreeModel:** Abstract base classes with change-notification signals for 2D table and application-owned hierarchical data. These are forward contracts: `DataTable` and `TreeView` migrate to them during 0.x (see header docs for the roles of `TreeModel` vs `AbstractTreeModel`).
*   **Two-Way Property Binding:** `Property<T>::bind_bidirectional()` synchronizes two properties in both directions via a pair of `ScopedConnections`, complementing the existing one-way `bind_to()`.
*   **Drag and Drop:** Data transfer with widget-level drag signals and in-process drag sessions; macOS bridges external file drops into the same event path.
*   **Native File Dialogs:** Save-file dialogs across macOS, Windows, and Wayland, complementing the existing async open dialog.
*   **LogView:** Append-only virtualized widget for high-volume streaming logs.
*   **Settings Store:** Persistent key/value store with typed accessors, recent-file tracking, and window-geometry persistence.
*   **GNOME Desktop Integration:** Palette, font, color-scheme, accent, contrast, and text-scale preferences read from XDG portals with GSettings fallback; accent split into fill and standalone-text roles; a real Adwaita-style GNOME theme family.
*   **Adaptive Navigation Widgets:** `NavigationSplitView`, `OverlaySplitView`, `ToolbarView`, `PreferencesPage`, `StatusPage`, `ToastOverlay`, `ContextMenu`, `SearchField`, `Expander`, `TextArea`, `Popover`, `Breadcrumb`, `Calendar`, `ColorWell`, `Badge`, `Avatar`, and `Spinner`, plus boxed-list settings rows and a GNOME-style headerbar with title/subtitle and an About window.
*   **Command Palette Search:** Free-text filtering and keyboard-driven selection in the command palette.
*   **Keyboard Focus Modality:** Input-modality tracking with a `FocusVisible` state so keyboard-only focus rings appear only for keyboard navigation, honoring the desktop reduced-motion preference.
*   **Window Features:** Vetoable close-request path guarded by a close-policy predicate, typed HWND accessors with a documented native-window-handle contract, and a window backdrop capability that resolves to a none/opaque/material token.
*   **Windows Platform:** Native Win32 menus, file drops, and spell checking; DirectWrite emoji, symbol, and mixed-script font fallbacks; a Windows 10 fallback theme family selected by detected OS build; high-contrast palette swap for both color schemes.
*   **Wayland Protocols:** Fractional scaling (`wp_fractional_scale_v1` + viewporter), client-side decorations (`xdg-decoration`), cursor shape (`cursor-shape-v1`), and a `zwp_text_input_v3` IME bridge alongside compose-aware text input and client-side key repeat.
*   **Accessibility Tooling:** A standalone AT-SPI snapshot validation viewer under `tools/`, an `accessibility_probe` example, and live AT-SPI enumeration support on GNOME Wayland.
*   **Diagnostics:** GPU frame diagnostics, filterable offline viewers for traces, frame diagnostics, render snapshots, and diagnostics bundles, plus a menu action for discoverable bundle export.
*   **Build:** MSVC C++23 (`/std:c++latest`) support and an install-smoke target that builds a downstream sample against the installed SDK.
*   **Examples:** A long-task example for background work on the event loop and a process-launch example monitoring a child process off the UI thread.

### Changed
*   **Build:** Meson >= 1.11 is now required.
*   **Theming:** Widget styling converged on semantic tokens — radius roles (`radius-control/card/popup/...`), the `control-height` metric, named spacing metrics, per-family type-scale tokens, paired selection colors (active/inactive, focus-aware), a `scrollbar-mode` policy (overlay vs persistent), and a rule-driven combo chevron style per platform family.
*   **Linux Showcase:** Redesigned around GNOME navigation patterns with a sidebar, page stack, headerbar, status bar, and per-page PPM screenshot capture (`--screenshot-dir`); the macOS showcase places content under the native toolbar with an inset below native chrome.
*   **CI:** Linux jobs run the suite against a headless Weston compositor with Mesa's software Vulkan device; sanitizer, install-smoke, i686 cross, and MSVC jobs cover more of the matrix; clang-format is version-pinned and clang-tidy lints the compile database.
*   **Version:** The project version is generated as an installed `<nk_version.h>` header from `meson.project_version()`, replacing hardcoded release strings in code and packaging.

### Fixed
*   **NaN Binding Recursion:** `Property<T>::set()` now treats self-unequal values (e.g. floating-point NaN) as unchanged relative to each other, so two-way bindings terminate instead of recursing to a stack overflow.
*   **StateStore Deadlock:** Removed the internal mutex that was held while change signals emitted; an observer dispatching another intent no longer deadlocks. The store's single-thread (owning-thread) contract is now documented explicitly.
*   **Wayland:** SHM buffers are recreated on geometry change to avoid resize image corruption; clipboard and primary-selection mime types reset per data offer so external paste works; selection sources are destroyed when the compositor cancels them; input focus clears on surface destruction; quit flags are atomic for cross-thread `request_quit`; the viewport destination updates on fractional-scale configure.
*   **Event Loop:** Timers fire from a snapshot so callbacks can mutate the timer list safely.
*   **Window:** `Window::close` is guarded against a close handler destroying the window.
*   **Headerbar:** Fixed a crash in the subtitle color lookup when the property is missing.
*   **Software Renderer:** Pixel offsets computed in `size_t`, oversized text runs are refused instead of overflowing the bitmap byte count, nested rounded clips flatten correctly with wider Vulkan clip capacity, and overflowing text is elided in buttons, table cells, and command-palette rows instead of painting past bounds.
*   **Layout:** Box cross-axis minimums are tracked separately from naturals so splits stop starving siblings.
*   **VisualEffectView:** Backdrop materials resolve semantic surface tokens through the theme, so the material follows the active color scheme instead of painting a light-theme constant in dark mode.
*   **Application:** Destruction now clears the process-global active theme so a later application does not inherit stale preference state.

## [0.1.0] - Initial Stable Release

This marks the first normal `0.1.0` release of the NodalKit framework. NodalKit ships a working widget tree, layout system, CSS-like pseudo-states and theming, accessibility scaffolds, and a built-in diagnostic stack.

### Support Matrix for 0.1.0
*   **Linux Wayland:** Primary Release Target.
*   **macOS:** Secondary Release Target (supported while CI remains green).

### Known Unsupported Scenarios
*   **Windows:** Support exists but is highly experimental. It must not be considered a parity or release-supported target.
*   **X11 & OpenGL:** No support claims are made for X11 or OpenGL backends.
*   **GPU Parity:** Linux Vulkan and macOS Metal are experimental and earlier in correctness confidence than the software render paths.
*   **Production-grade IME & Accessibility:** Real-user validation for these paths is still ongoing.

### Added
*   **Core Foundation:** Type-safe C++23 signal/slot system, observable property bindings, and `nk::Result` error handling.
*   **Event Loop & Tasks:** Built-in timers and cross-thread task posting via `EventLoop::current()`.
*   **Async Dialogs:** Non-blocking `open_file_dialog_async` preventing main-loop starvation.
*   **Layout System:** GTK4-style measure/allocate layout engine featuring `BoxLayout`, `GridLayout`, and `StackLayout`.
*   **Widgets (20+):** `Button`, `Label`, `TextField`, `ListView`, `TreeView`, `DataTable`, `ComboBox`, `CommandPalette`, `ImageView`, `MenuBar`, `Dialog`, and more.
*   **Model/View API:** `AbstractListModel`, `TreeModel`, and `SelectionModel` with reactive item rendering.
*   **Styling:** CSS-like selectors, theme tokens, and pseudo-state styling (e.g. `Hovered`, `Pressed`).
*   **Diagnostics:** Built-in interactive widget tree inspector, trace export, and snapshot tools.
*   **Text Shaping:** FreeType (Linux), CoreText (macOS), and DirectWrite (Windows) shaper backends.
*   **Dependency Pinning:** Meson subproject wrappers (`nodalkit.wrap`) now correctly pin to release tags instead of HEAD.
