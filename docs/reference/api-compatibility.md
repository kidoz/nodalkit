# C++ API and binary compatibility

The supported C++20 surface consists of the installed `nk/` headers and
`nk_version.h`. Names in `detail` namespaces and private members are internal.
Read the [platform support table](platform-support.md) for backend limits.

## Extension points

Widgets and application-defined models and layout managers can override
the virtual methods declared in their public headers. Use C++ `override`
so signature changes are diagnosed when rebuilding. Keep the module that
defines an object loaded until its last instance and queued callback have
been destroyed. Use the same allocation and deallocation conventions on
both sides of a shared-library boundary.

NodalKit exposes a C++ interface. A binary plugin built with a different
SDK minor version needs rebuilding, even when it passes a symbol check.
Vulkan is experimental on Linux and Windows. Query renderer availability
and check the active window backend after presentation.

## Upgrading an application

Use the headers, pkg-config metadata and library from one SDK. Rebuild the
application, subclasses and plugins together on a 0.x minor upgrade. Inline
code and templates are compiled into the consumer. Replacing a shared library
alone cannot update them.

| Platform | Link name | Runtime file for 0.12 |
| --- | --- | --- |
| Linux | `libNodalKit.so` | `libNodalKit.so.0.12` |
| macOS | `libNodalKit.dylib` | `libNodalKit.0.12.dylib` |
| Windows | Static library | Relink the application |

See [Upgrade or roll back the SDK](../how-to/upgrade-the-sdk.md) for a
worked example using two separate prefixes.

A Meson installation uses symlinks for shared libraries. ZIP SDKs contain
copies under both names so extraction works without symlink support. When
bundling a library, include the runtime file and configure the application’s
loader search path. The macOS ZIP uses `@rpath`. The unversioned 0.10.0
runtime needs a separate directory if an older application still loads it.

Each 0.x minor has its own shared-library identity. Within a minor, patch
releases must preserve public signatures, layouts, virtual dispatch and
documented behavior. Binary compatibility requires the same platform,
architecture, compiler ABI, C++ runtime, exception and RTTI settings, and
compatible build flags. In particular, match allocator, debug iterator and
CRT settings across module boundaries. A successful link cannot establish
that arbitrary subclasses or plugins are compatible.

A deprecation must name its replacement and include migration instructions
in the release notes. Mark the old declaration with `[[deprecated]]` and
the replacement name. Applications can migrate one call at a time. Existing
declarations remain usable for the rest of the 0.x minor. Patch releases
do not remove deprecated declarations or reorder virtual methods.

## Ownership and threading

- Keep widget trees, attached models, layout, rendering and event-loop
  dispatch on their owning UI thread. A shared pointer extends a lifetime
  without serializing access to the object.
- A view retains the shared model passed to its setter. A model getter
  returns a borrowed pointer that may be null. Reacquire it after replacement
  or a callback that can replace the model. Copy a returned string view or
  span before modifying its backing storage.
- `EventLoop::post()` returns a Boolean indicating queue acceptance. Keep the
  loop alive for the call. Acceptance does not guarantee delivery.
- A worker that might outlive the loop can retain a `task_poster()` handle.
  Invoking it returns `void` and silently drops tasks after shutdown. Capture
  a weak receiver when delivery can outlive a widget.
- Use `Application::run()` for native windows. `EventLoop::poll()` dispatches
  toolkit callbacks. An embedding host must also dispatch platform events.
  On macOS, repeated manual polling without AppKit event processing can
  retain native resources even after a widget has been destroyed.
- Scope observer connections to the receiver. Disconnecting cancels pending
  deliveries and allows an already running callback to finish. A connection
  without an event loop requires caller synchronization for concurrent
  emissions. See `Signal` for restrictions on queued payloads.

## Selection and errors

| API | Empty state | Invalid input |
| --- | --- | --- |
| `SelectionModel::current_row()` | `SelectionModel::NoRow` | The setter stores the supplied index. Check bounds against the model. |
| `ComboBox::selected_index()` | Any negative value, conventionally `-1` | An index at or above the item count throws `std::out_of_range`. |
| `TabBar::selected_index()` | `-1` when empty | Selecting a missing tab throws `std::out_of_range`. |
| `ViewStack::selected_index()` | `-1` when empty | Reapplying the current index does nothing. Other missing pages throw `std::out_of_range`. |
| `ChartView::selected_index()` | Empty optional | Check the optional before using its value. |

`SelectionModel::clear()` deselects rows. To clear only the keyboard
navigation position, use `set_current_row(SelectionModel::NoRow)`.
`has_current_row()` tests whether a position is set, independently of selection.

Check a `Result` before calling `value()` or `error()`. Accessing the wrong
alternative aborts in both debug and release builds. Nested `EventLoop::run()`
throws `std::logic_error`. Use `poll()` for nested dispatch.
