# Desktop controls and keyboard behavior

The [desktop controls example](../../examples/desktop_controls.cpp) shows these
controls together. Build it with `meson compile -C buildDir desktop_controls`
and run `buildDir/examples/desktop_controls` (add `.exe` on Windows).

## Filters and lists

| Control | Behavior |
| --- | --- |
| [ComboBox](../../include/nk/widgets/combo_box.h) | `set_searchable(true)` opens an inline editor. Matching uses a substring with ASCII case folding. Up and Down highlight results. Enter or a click commits the original item index. Escape first cancels input composition, then dismisses the search. Replacing the list clears the selection. |
| [FilterChip](../../include/nk/widgets/filter_chip.h) | Each chip toggles independently. Space changes the focused chip. Use `on_toggled()` to update an application filter. |
| [CheckBox](../../include/nk/widgets/check_box.h) | `set_check_state(CheckState::Mixed)` represents a partially selected group. Activation selects all when the application connects the parent to its children. `on_check_state_changed()` distinguishes all three states. `is_checked()` is false for mixed and unchecked. |
| [WrapBox and WrapLayout](../../include/nk/layout/wrap_layout.h) | Children flow into rows at their natural widths in insertion order. The two gap arguments specify column and row spacing in logical pixels. Hidden children reserve space only when requested. |
| [RangeSlider](../../include/nk/widgets/range_slider.h) | Tab traverses the lower and upper handles. Arrow keys move by the configured step. Home and End reach the limits allowed by the other handle. The handles can coincide. |

## Tables and tabs

[DataTableColumn](../../include/nk/widgets/data_table.h) accepts an optional
`less(model, a, b)` comparison. The arguments are row indices in the model
attached to the table. If that model is filtered, use its `map_to_source()`
before indexing a separate data store. The table reverses the arguments for
descending order and preserves source order for ties. Without a comparison it
sorts by displayed text. The [watchlist](../../examples/trading_terminal/watchlist_view.cpp)
compares raw prices while displaying formatted values.

Drag a header divider to resize. With table focus, Ctrl+Left or Ctrl+Right
chooses a column. Add Shift to resize it by eight logical pixels. A manual
width disables expansion for that column and respects the table's minimum.

[TabBar](../../include/nk/widgets/tab_bar.h) moves a tab when dragged onto
another visible header. Ctrl+Shift+Left and Ctrl+Shift+Right move the selected
tab. `on_tab_moved()` reports the old and new positions. The page stays attached.

## Forms and pickers

| Control | Behavior |
| --- | --- |
| [FormField](../../include/nk/widgets/form_field.h) | Wraps a text editor. The validator returns an empty string on success or a user-facing error. Enter or `validate()` starts validation. Subsequent edits update the message. `validate_all()` focuses the first invalid active field. Use unique field names for accessibility relations. |
| [FilePicker](../../include/nk/widgets/file_picker.h) | The user can type a path or browse for one file. Browse uses the current application backend or a supplied asynchronous chooser. Cancellation and a later manual edit both preserve the typed path. |
| [DatePicker](../../include/nk/widgets/date_picker.h) | A button opens a calendar dialog. Apply commits a date within the inclusive range, Clear removes it and Cancel preserves the previous choice. The default display is YYYY-MM-DD. `set_formatter()` accepts an application formatter. |
| [TimePicker](../../include/nk/widgets/time_picker.h) | `create(true)` shows a 12-hour clock with AM and PM. The default is 24-hour display. In both cases `set_time(hour, minute)` takes hours 0–23 and minutes 0–59. |
| [ColorPicker](../../include/nk/widgets/color_picker.h) | Opens a dialog with swatches, red, green, blue and alpha sliders, hex input and a preview. Six digits imply full opacity. Eight digits encode alpha last. Apply commits a valid edit. |
| [ShortcutRecorder](../../include/nk/widgets/shortcut_recorder.h) | Activate to record a single combination before toolkit window shortcuts run. A conflict callback can reject it. Escape cancels and Tab leaves the control. The application stores and binds accepted combinations. Operating system shortcuts can take precedence. |
