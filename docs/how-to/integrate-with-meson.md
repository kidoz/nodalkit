# Integrate NodalKit into a Meson build

NodalKit requires C++20 or later. If your application has a C++17 core,
you can enable C++20 just for the GUI target.

## Choose an integration shape

| Shape | When to use |
| ----- | ----------- |
| Installed SDK (pkg-config) | You install NodalKit once and link many projects against it. See [Consume the installed SDK](consume-the-installed-sdk.md). |
| Meson subproject / wrap | You vendor NodalKit into your build and want it built from source alongside your app. |

## Use NodalKit as a Meson subproject

Place NodalKit under `subprojects/` (directly or via a `.wrap`), then depend
on the dependency object it exports:

```meson
nodalkit_proj = subproject('nodalkit')
nodalkit_dep = nodalkit_proj.get_variable('nk_dep')

executable('frontend', 'main.cpp',
    dependencies : nodalkit_dep,
    override_options : ['cpp_std=c++20'],
)
```

`nk_dep` carries the include directories and links the NodalKit library. On
Windows it also pulls in the transitive Win32 import libraries.

As a subproject, NodalKit builds only the library and skips the Catch2
dependency check. Build NodalKit standalone to include its examples, tests,
and tools.

## Isolate C++20 to the GUI target

Set the standard on the frontend target. The core keeps the project's
C++17 default.

```meson
project('emulator', 'cpp', default_options : ['cpp_std=c++17'])  # core default

# Emulator core and its libraries stay C++17, unchanged.
core_lib = static_library('core', core_sources)
core_dep = declare_dependency(link_with : core_lib)

# Only the frontend links NodalKit and compiles as C++20.
executable('frontend',
    'frontend/main.cpp',
    dependencies : [nodalkit_dep, core_dep],
    override_options : ['cpp_std=c++20'],
)
```

Keep NodalKit headers in the frontend. Any translation unit that includes
them requires C++20 or later.

Build every target with the same compiler and standard library. Why this is
the real constraint, and what is safe to pass across the boundary, is
covered in [Mixing C++ standards in one process](../explanation/mixing-cpp-standards.md).

## Link statically on Windows

NodalKit is a `static_library` on Windows. A `pkg-config` consumer gets the
Win32 import libraries automatically from the link line in `nodalkit.pc`. A
subproject consumer gets them through `nk_dep`. Either way you should not
need to list `user32`, `d3d11`, `dwrite`, and the rest by hand.
