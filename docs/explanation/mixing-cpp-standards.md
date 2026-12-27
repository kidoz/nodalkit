# Mixing C++ standards in one process

This page explains what is and is not safe when a C++20 NodalKit frontend
and a C++17 core live in the same process. The build configuration that
sets this up is in
[Integrate NodalKit into a Meson build](../how-to/integrate-with-meson.md).

## The real constraint is one runtime, not one standard

Build every target with the same compiler and standard library. On Windows
that means one toolchain (clang + lld-link) and one CRT (`/MD` versus `/MT`)
across all targets. Mixing CRTs is the classic cause of duplicate-runtime
crashes: two copies of the heap, two sets of locale state, and objects freed
by a different allocator than the one that created them.

If you pass standard library types such as `std::string` or `std::vector`
between C++17 and C++20 code, check that both targets use compatible ABI
settings, including the same iterator debugging mode.

## Where the C++20 requirement actually applies

Translation units that include NodalKit headers require C++20 or later.
Use Meson's `override_options` on the GUI target to keep the core on C++17.

## Prefer a narrow interface anyway

Even though standard-library types cross the boundary safely, it is better
to keep the interface between core and frontend narrow: your own
application-controller types and plain structs, rather than NodalKit types
exposed into the C++17 core. This keeps the core testable without the
toolkit and keeps the frontend free to change how it renders state. The
broader ownership model is in
[Application architecture](application-architecture.md).
