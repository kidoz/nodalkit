# NodalKit

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![Meson](https://img.shields.io/badge/Build-Meson-blueviolet.svg)](https://mesonbuild.com/)
[![Platform status: Linux Wayland primary | macOS + Windows secondary](https://img.shields.io/badge/Platform%20status-Linux%20Wayland%20primary%20%7C%20macOS%20%2B%20Windows%20secondary-lightgrey.svg)]()

A C++-first GUI toolkit for modern desktop applications.

NodalKit is an MIT-licensed alternative for C++ developers who might otherwise
reach for Qt, offering a GTK4-inspired architecture with a productive,
modern C++20 API. No meta-object compiler, no code generation, no build magic.

## Screenshots

These Windows screenshots show the `desktop_controls` and `professional_controls` examples.

| [Docked inspector](docs/reference/desktop-controls.md#property-inspector-and-docking) | [Color picker](docs/reference/desktop-controls.md#forms-and-pickers) |
| :---: | :---: |
| ![Dark workspace with a document list and a docked property inspector](docs/screenshots/desktop-workspace-dark.webp) | ![Color picker with swatches, RGBA sliders and a hex field](docs/screenshots/desktop-color-picker.webp) |
| **[Activity chart](docs/reference/professional-controls.md#activity-and-undo)** | **[Code and rich text](docs/reference/professional-controls.md#editors)** |
| ![Area chart of completed tasks with line, bar, area and pie options](docs/screenshots/studio-area-chart.webp) | ![C++ editor with syntax highlighting above a rich text editor](docs/screenshots/studio-editors.webp) |

<details>
<summary>Trading terminal on Windows</summary>

The [trading terminal](examples/trading_terminal) combines a watchlist,
an interactive candlestick chart and a $100,000 paper account. Run the
offline simulation or use the optional Hyperliquid feed to view market depth,
follow recent trades and replay a recorded session.

![Trading terminal with a price chart, volume bars and a table of filled and cancelled orders](docs/screenshots/trading-terminal.webp)

</details>

<details>
<summary>Showcase on Linux, macOS and Windows</summary>

**Linux (Wayland)**

![Linux showcase with sidebar navigation and the Controls page selected](docs/screenshots/showcase-linux.png)

**macOS**

![macOS showcase with command controls, an image preview, a list and runtime actions](docs/screenshots/showcase.png)

**Windows** · [Light](docs/screenshots/showcase-windows-light.webp) · [Dark](docs/screenshots/showcase-windows-dark.webp)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/showcase-windows-dark.webp">
  <img src="docs/screenshots/showcase-windows-light.webp" alt="Windows showcase with a command field, counter, accent selector and live image preview">
</picture>

</details>

## Status

**0.12.0 development build** · [Latest release](https://github.com/kidoz/nodalkit/releases/latest)

NodalKit already ships a working widget tree,
layout system, signals and properties, menus, dialogs, model/view primitives,
text shaping, examples, tests, and a built-in diagnostics/inspector stack. The
API and platform behavior can change between 0.x minor versions. Rebuild
applications and plugins together when changing SDK minor versions.

See the [API and binary compatibility reference](docs/reference/api-compatibility.md) and [release notes](CHANGELOG.md).

The current 0.x support policy is:

- Linux Wayland is the primary release target.
- macOS is a secondary target while CI stays green.
- Windows is a secondary target (Win32, D3D11/D3D12, DirectWrite/GDI) — supported while CI stays green; Windows regressions block a release. See the [Windows support matrix](docs/reference/windows-support-matrix.md) for the granular state of accessibility and other integrations.
- X11 is not a release target yet.

## Quick Start

```bash
# Requirements: Meson >= 1.11, a C++20 compiler and standard library
meson setup buildDir
meson compile -C buildDir
meson test -C buildDir
```

To switch an existing Meson build directory to C++20, run
`meson configure buildDir -Dcpp_std=c++20` before rebuilding.

Install the SDK to a local prefix:

```bash
meson setup buildDir --prefix="$PWD/.local" --libdir=lib
meson compile -C buildDir
meson install -C buildDir
```

Consume the installed SDK through `pkg-config`:

```bash
export PKG_CONFIG_PATH="$PWD/.local/lib/pkgconfig"
pkg-config --cflags --libs nodalkit
```

Verify that a downstream sample can consume the installed SDK:

```bash
meson compile -C buildDir install-smoke
```

Run the examples:

```bash
./buildDir/examples/hello_world
./buildDir/examples/counter
./buildDir/examples/showcase
```

The `showcase` example is the current best overview of the toolkit surface:
menus, layout, text entry, list/model behavior, image presentation, dialogs,
and status surfaces in one window. On Linux Wayland it uses the GNOME sidebar
shell in the Linux screenshot. macOS, Windows, and the X11 profile use the
shared card shell.

## Documentation

The [documentation](docs/README.md) follows the [Diátaxis](https://diataxis.fr/)
framework:

- **Tutorials** teach by doing. Start with
  [Your first NodalKit application](docs/tutorials/your-first-application.md).
- **How-to guides** solve one task each: consuming the installed SDK,
  Meson integration, shared actions and shortcuts, external processes, native
  window handles, support bundles, accessibility validation, and an emulator
  frontend walkthrough.
- **Reference** records platform support, the Windows support matrix, the
  native handle contract, and the diagnostics facilities.
- **Explanation** covers
  [application architecture](docs/explanation/application-architecture.md),
  toolkit boundaries, and mixing C++ standards in one process.

## Architecture at a Glance

| Module | Responsibility |
|--------|----------------|
| **foundation** | Types, Result, Signal/Slot, Property, Logging |
| **l10n** | UTF-8 message catalogs and named placeholders |
| **runtime** | Event loop, timers, task posting |
| **platform** | Application, Window, input events |
| **render** | Render node tree, software renderer, D3D11 and D3D12 on Windows, Metal on macOS, experimental Vulkan on Linux and Windows |
| **ui_core** | Widget base, tree, focus, state flags |
| **controllers** | Pointer, Keyboard, Focus controllers |
| **layout** | Measure/allocate pipeline, BoxLayout |
| **style** | CSS-like selectors, themes, tokens |
| **accessibility** | Roles, names, states (WAI-ARIA) |
| **model** | List models, selection, item factories |
| **widgets** | Label, Button, TextField, ScrollArea, ListView, Dialog, ComboBox, ImageView, MenuBar, StatusBar |
| **actions** | Named actions, shortcuts, action groups |

## Counter Example

```cpp
#include <nk/platform/application.h>
#include <nk/platform/window.h>
#include <nk/widgets/box.h>
#include <nk/widgets/button.h>
#include <nk/widgets/label.h>

int main(int argc, char** argv) {
    nk::Application app(argc, argv);
    nk::Window window({.title = "Counter", .width = 420, .height = 220});

    int count = 0;
    auto label = nk::Label::create("0");
    auto button = nk::Button::create("Increment");

    auto conn = button->on_clicked().connect([&] {
        label->set_text(std::to_string(++count));
    });

    auto root = nk::Box::create(nk::Orientation::Vertical, 8.0F);
    root->append(label);
    root->append(button);

    window.set_child(root);
    window.present();
    return app.run();
}
```

## Design Highlights

- **Type-safe signals** via C++20 templates — no MOC, no macros
- **Property binding** with change notification
- **GTK4-style layout** — measure/allocate with pluggable layout managers
- **CSS-like theming** — selectors, style classes, pseudo-states, tokens
- **Accessibility** — shared roles and states, Linux AT-SPI and macOS NSAccessibility bridges
- **Async dialogs** — non-blocking `present()`, response via signals
- **Model/view** — `AbstractListModel` + `SelectionModel` + `ItemFactory`
- **Built-in diagnostics** — widget tree inspector, frame timeline, trace export, render snapshots

## Author

**Aleksandr Pavlov** — [ckidoz@gmail.com](mailto:ckidoz@gmail.com)

## License

MIT. See [LICENSE](LICENSE).
