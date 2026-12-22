# Editors, charts and project workspaces

Build the [project studio example](../../examples/professional_controls.cpp) in a
configured build directory with examples enabled.

```sh
meson compile -C buildDir professional_controls
buildDir/examples/professional_controls
```

On Windows run `buildDir\examples\professional_controls.exe`. The example keeps
project data and layout changes in memory. **Files** starts in your working
directory. Choosing a file displays its name. The example never launches it.

## Editors

[CodeEditor](../../include/nk/widgets/code_editor.h) and
[RichTextEditor](../../include/nk/widgets/rich_text_editor.h) share the multiline
text editor's selection, scrolling, input method and undo history.

* In the source editor, click the line number on an opening brace or press
  **F9** with the caret on that line. The closing brace and intervening lines
  collapse. Repeat to expand. `toggle_fold()` takes a zero-based source line.
  Visible line numbers start at one and keep their original values. Editing
  expands folds. Folding preserves the source and its accessible text.
* Highlighting recognizes common C++ keywords, literals, numbers and comments
  one line at a time. Block comments and raw strings spanning multiple lines
  can affect brace matching. There is no language server or compiler involved.
* Select text in the notes editor and use **Ctrl+B**, **Ctrl+I** or **Ctrl+U**
  for bold, italic or underline. Command also works as the modifier.
  `toggle_format(start, end, style)` accepts a half-open range of UTF-8 byte
  offsets at grapheme boundaries. A range already carrying that style loses it.
  Otherwise the entire range gains it. Other styles stay intact.
  The clipboard and `text()` carry plain text. Formatting stays in the editor.

## Activity and undo

[ChartView](../../include/nk/widgets/chart_view.h) displays one series of
labeled finite numbers. Choose **Line**, **Bar**, **Area** or **Pie**. Click
a point, bar or slice, or use **Left**, **Right**, **Home** and **End** to
inspect a value. The accessible value includes the selected label and number.
Pie data must be nonnegative with at least one positive value unless empty.
An invalid update returns false and leaves the previous chart intact.

Choose a day and press **Add task**, then **Undo** and **Redo**.
[UndoStack](../../include/nk/model/undo_stack.h) can be shared across
application commands on the UI thread. Each command supplies a label, an
apply callback and a revert callback. Pushing runs apply immediately and
discards the redo branch on success. Use `on_changed()` to refresh actions.
Callbacks must keep their targets alive and either succeed or throw before
changing application state. Recursive commands are rejected. The default
limit is 100 commands. Editors keep their own text histories.

## Workspace

[TreeTable](../../include/nk/widgets/tree_table.h) takes a shared
`TreeModel` and column definitions. The first column shows indentation and
expansion. Click a heading to sort siblings while keeping each subtree
together. **Right** expands a node or moves to its first child. **Left**
collapses it or moves to its parent. **Enter** toggles a branch or emits
`on_node_activated()` for a leaf. Use `node_at()` to map a sorted display row
to a node ID. Collapsing a selected descendant selects the visible ancestor.

[DockManager](../../include/nk/widgets/dock_manager.h) wraps a document with
tool panels. Register panels from innermost to outermost with unique stable
keys. Change an edge using a panel's placement menu, or float it in its own
window. Closing the floating window returns the tool to its previous edge.
**Save layout** and **Restore layout** demonstrate session-only storage.

[NotificationCenter](../../include/nk/widgets/notification_center.h) shows
the newest notification first. Mark a message read to reveal **Dismiss**.
The default history holds 100 messages. Adding a message at capacity drops
the oldest. The status reports the unread count.

To persist both controls, use distinct keys in the application's
[Settings](../../include/nk/model/settings.h). For example, with `manager`
and `notices` from the example and a writable settings path, save at shutdown.

```cpp
nk::Settings settings(settings_path);
manager->save_layout(settings, "panels");
notices->save_history(settings, "notifications");
const bool saved = settings.save();
```

At startup create the same panels in the same order, call `settings.load()`,
then call `manager->restore_layout(settings, "panels")` and
`notices->restore_history(settings, "notifications")`. Check each return
value. Malformed records leave the respective control unchanged. Layouts
store edges, floating state and panel fractions. The application owns panel
content and window geometry.

## Files and project setup

[FileBrowser](../../include/nk/widgets/file_browser.h) enumerates a directory
synchronously and lists folders first. Activating a folder navigates into it.
Activating a file emits `on_file_activated()` with the path. **Up** visits the
parent and **Refresh** rereads the directory. On error the previous listing
stays visible and `error()` gives the filesystem error. The embedded
[BreadcrumbBar](../../include/nk/widgets/breadcrumb_bar.h) maps each ancestor
to a path. Standalone users can handle `on_location_requested()` and call
`set_location()` after successful navigation.

In **New project**, try **Next** with an empty name. A
[Wizard](../../include/nk/widgets/wizard.h) step validator returns a message
to block progress or an empty string to advance. **Back** preserves field
values. **Finish** validates the last step and emits `on_finished()` once.
The example adds the project to the tree and posts a notification. Call
`restart()` to return to the first step and reset completion. Applications
decide which fields to clear.

## Verification

Run `meson test -C buildDir professional_controls --print-errorlogs` for
model, input, persistence, accessible state and fractional rendering checks.
Running the example with `--smoke-test` writes twelve PPM screenshots to
the current directory, replacing files with matching names. Use an empty
directory for captures.
