project('NodalKit', 'cpp',
        version : '0.11.0',
        meson_version : '>=1.11.0',
        default_options : ['warning_level=3', 'werror=true', 'cpp_std=c++20'])

nk_inc = include_directories('include')
pkgconfig = import('pkgconfig')
nk_enabled_languages = ['cpp']
cpp_compiler = meson.get_compiler('cpp')

# --- Generated version header ---

# Single source of truth for the version visible to C++ code (About dialogs,
# AT-SPI toolkit version, ...). Installed next to the nk/ headers so
# applications can read it from the staged SDK too.
nk_version_parts = meson.project_version().split('.')
nk_version_conf = configuration_data()
nk_version_conf.set('NK_VERSION', meson.project_version())
nk_version_conf.set('NK_VERSION_MAJOR', nk_version_parts[0])
nk_version_conf.set('NK_VERSION_MINOR', nk_version_parts[1])
nk_version_conf.set('NK_VERSION_PATCH', nk_version_parts.get(2, '0').split('-')[0])
nk_version_h = configure_file(
    input : 'include' / 'nk_version.h.in',
    output : 'nk_version.h',
    configuration : nk_version_conf,
)

# --- Core sources (platform-agnostic) ---

nk_sources = files(
    'src/animation/easing.cpp',
    'src/animation/timed_animation.cpp',
    'src/foundation/signal.cpp',
    'src/foundation/logging.cpp',
    'src/foundation/service_locator.cpp',
    'src/l10n/message_catalog.cpp',
    'src/runtime/event_loop.cpp',
    'src/platform/application.cpp',
    'src/platform/drag_drop.cpp',
    'src/platform/window.cpp',
    'src/platform/window_focus.cpp',
    'src/platform/window_frame.cpp',
    'src/platform/window_input.cpp',
    'src/platform/window_inspector.cpp',
    'src/platform/window_overlay.cpp',
    'src/platform/window_support_bundle.cpp',
    'src/platform/platform_backend.cpp',
    'src/platform/system_preferences.cpp',
    'src/debug/diagnostics.cpp',
    'src/ui_core/widget.cpp',
    'src/ui_core/widget_type_name.cpp',
    'src/layout/layout_manager.cpp',
    'src/layout/box_layout.cpp',
    'src/layout/breakpoint.cpp',
    'src/layout/grid_layout.cpp',
    'src/layout/stack_layout.cpp',
    'src/layout/wrap_layout.cpp',
    'src/widgets/auto_complete_box.cpp',
    'src/widgets/form_field.cpp',
    'src/widgets/property_grid.cpp',
    'src/widgets/dock_panel.cpp',
    'src/widgets/chart_view.cpp',
    'src/widgets/tree_table.cpp',
    'src/widgets/dock_manager.cpp',
    'src/widgets/notification_center.cpp',
    'src/widgets/wizard.cpp',
    'src/widgets/file_browser.cpp',
    'src/widgets/breadcrumb_bar.cpp',
    'src/widgets/range_slider.cpp',
    'src/widgets/color_picker.cpp',
    'src/widgets/file_picker.cpp',
    'src/widgets/time_picker.cpp',
    'src/widgets/date_picker.cpp',
    'src/widgets/filter_chip.cpp',
    'src/widgets/shortcut_recorder.cpp',
    'src/controllers/event_controller.cpp',
    'src/actions/action.cpp',
    'src/render/render_node.cpp',
    'src/render/renderer.cpp',
    'src/render/clip_stack.cpp',
    'src/render/image_node.cpp',
    'src/render/snapshot_context.cpp',
    'src/style/theme.cpp',
    'src/style/theme_selection.cpp',
    'src/style/desktop_palette.cpp',
    'src/accessibility/accessibility_tree.cpp',
    'src/accessibility/accessible.cpp',
    # Pure data conversion (WidgetDebugNode -> AtspiAccessibleSnapshot); no D-Bus/glib deps.
    # Compiled on every platform intentionally so the snapshot logic is unit-tested under
    # Windows/macOS too. Only the Linux Wayland backend actually consumes the snapshot.
    'src/accessibility/atspi_bridge.cpp',
    'src/accessibility/atspi_tree_snapshot.cpp',
    'src/model/abstract_list_model.cpp',
    'src/model/undo_stack.cpp',
    'src/model/abstract_table_model.cpp',
    'src/model/abstract_tree_model.cpp',
    'src/model/list_model_adapters.cpp',
    'src/model/selection_model.cpp',
    'src/model/settings.cpp',
    'src/model/tree_model.cpp',
    'src/text/native_input_document.cpp',
    'src/text/shaped_text.cpp',
    'src/text/text_boundaries.cpp',
    'src/text/text_edit_buffer.cpp',
    'src/text/text_clipboard.cpp',
    'src/text/text_shaper.cpp',
    'src/widgets/label.cpp',
    'src/widgets/link_button.cpp',
    'src/widgets/level_bar.cpp',
    'src/widgets/button.cpp',
    'src/widgets/box.cpp',
    'src/widgets/busy_overlay.cpp',
    'src/widgets/button_content.cpp',
    'src/widgets/canvas_widget.cpp',
    'src/widgets/text_field.cpp',
    'src/widgets/scroll_area.cpp',
    'src/widgets/list_view.cpp',
    'src/widgets/log_view.cpp',
    'src/widgets/data_table.cpp',
    'src/widgets/tree_view.cpp',
    'src/widgets/grid_view.cpp',
    'src/widgets/about_dialog.cpp',
    'src/widgets/dialog.cpp',
    'src/widgets/image_view.cpp',
    'src/widgets/menu_bar.cpp',
    'src/widgets/menu_button.cpp',
    'src/widgets/split_button.cpp',
    'src/widgets/status_bar.cpp',
    'src/widgets/combo_box.cpp',
    'src/widgets/segmented_control.cpp',
    'src/widgets/check_box.cpp',
    'src/widgets/radio_button.cpp',
    'src/widgets/switch_widget.cpp',
    'src/widgets/separator.cpp',
    'src/widgets/indeterminate_motion.cpp',
    'src/widgets/progress_bar.cpp',
    'src/widgets/tooltip.cpp',
    'src/widgets/slider.cpp',
    'src/widgets/spin_button.cpp',
    'src/widgets/tab_bar.cpp',
    'src/widgets/toolbar.cpp',
    'src/widgets/headerbar.cpp',
    'src/widgets/clamp.cpp',
    'src/widgets/banner.cpp',
    'src/widgets/navigation_split_view.cpp',
    'src/widgets/navigation_stack.cpp',
    'src/widgets/overlay_split_view.cpp',
    'src/widgets/preferences.cpp',
    'src/widgets/status_page.cpp',
    'src/widgets/toast_overlay.cpp',
    'src/widgets/toolbar_view.cpp',
    'src/widgets/context_menu.cpp',
    'src/widgets/search_bar.cpp',
    'src/widgets/search_field.cpp',
    'src/widgets/shortcut_label.cpp',
    'src/widgets/command_palette.cpp',
    'src/widgets/split_view.cpp',
    'src/widgets/info_bar.cpp',
    'src/widgets/expander.cpp',
    'src/widgets/text_area.cpp',
    'src/widgets/popover.cpp',
    'src/widgets/revealer.cpp',
    'src/widgets/breadcrumb.cpp',
    'src/widgets/calendar.cpp',
    'src/widgets/color_well.cpp',
    'src/widgets/badge.cpp',
    'src/widgets/avatar.cpp',
    'src/widgets/spinner.cpp',
    'src/widgets/view_stack.cpp',
    'src/widgets/window_title.cpp',
    'src/widgets/visual_effect_view.cpp',
)

nk_deps = []
nk_cpp_args = ['-DBUILDING_NK_LIBRARY']

# System libraries that a static NodalKit exposes transitively. These must be
# published in nodalkit.pc as Libs.private so consumers of the installed SDK
# link cleanly (see docs/how-to/consume-the-installed-sdk.md). Populated per platform below;
# empty on platforms where NodalKit is a shared library.
nk_pkgconfig_private_deps = []

# --- Platform-specific sources ---

host_system = host_machine.system()
host_cpu = host_machine.cpu_family()

if host_system == 'darwin'
    add_languages('objcpp', native : false)
    nk_enabled_languages += ['objcpp']

    cocoa_dep = dependency('appleframeworks',
        modules : ['Cocoa', 'Carbon', 'CoreGraphics', 'CoreText', 'Metal', 'QuartzCore', 'UniformTypeIdentifiers'])

    nk_sources += files(
        'src/platform/macos/macos_backend.mm',
        'src/platform/macos/macos_spell_checker.mm',
        'src/platform/macos/macos_window.mm',
        'src/render/metal_renderer.mm',
        'src/text/macos/coretext_shaper.mm',
    )

    nk_deps += cocoa_dep

elif host_system == 'linux'
    add_languages('c', native : false)
    nk_enabled_languages += ['c']

    wayland_client_dep = dependency('wayland-client')
    wayland_protocols_dep = dependency('wayland-protocols')
    xkbcommon_dep = dependency('xkbcommon')
    freetype_dep = dependency('freetype2')
    fontconfig_dep = dependency('fontconfig')
    harfbuzz_dep = dependency('harfbuzz')
    gio_dep = dependency('gio-2.0')

    # Generate Wayland protocol code via wayland-scanner.
    wayland_scanner = find_program('wayland-scanner')
    wl_protocol_dir = wayland_protocols_dep.get_variable('pkgdatadir')
    xdg_shell_xml = wl_protocol_dir / 'stable' / 'xdg-shell' / 'xdg-shell.xml'
    text_input_v3_xml = wl_protocol_dir / 'unstable' / 'text-input' / 'text-input-unstable-v3.xml'
    primary_selection_v1_xml = wl_protocol_dir / 'unstable' / 'primary-selection' / 'primary-selection-unstable-v1.xml'
    cursor_shape_v1_xml = wl_protocol_dir / 'staging' / 'cursor-shape' / 'cursor-shape-v1.xml'
    # tablet-v2 is referenced by cursor-shape-v1's wp_cursor_shape_manager_v1.get_tablet_tool_v2
    # request. We don't bind tablet ourselves, but the linker needs the zwp_tablet_tool_v2
    # interface descriptor that the cursor-shape private-code references.
    tablet_v2_xml = wl_protocol_dir / 'stable' / 'tablet' / 'tablet-v2.xml'
    fractional_scale_v1_xml = wl_protocol_dir / 'staging' / 'fractional-scale' / 'fractional-scale-v1.xml'
    viewporter_xml = wl_protocol_dir / 'stable' / 'viewporter' / 'viewporter.xml'
    # xdg-decoration lets the client request CSD so NodalKit can draw its own
    # headerbar. GNOME/Mutter ignores SSD and expects CSD, so we default to it.
    xdg_decoration_v1_xml = wl_protocol_dir / 'unstable' / 'xdg-decoration' / 'xdg-decoration-unstable-v1.xml'

    xdg_shell_header = custom_target('xdg-shell-client-header',
        input : xdg_shell_xml,
        output : 'xdg-shell-client-protocol.h',
        command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])

    xdg_shell_code = custom_target('xdg-shell-private-code',
        input : xdg_shell_xml,
        output : 'xdg-shell-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    text_input_v3_header = custom_target('text-input-v3-client-header',
        input : text_input_v3_xml,
        output : 'text-input-unstable-v3-client-protocol.h',
        command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])

    text_input_v3_code = custom_target('text-input-v3-private-code',
        input : text_input_v3_xml,
        output : 'text-input-unstable-v3-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    primary_selection_v1_header = custom_target('primary-selection-v1-client-header',
        input : primary_selection_v1_xml,
        output : 'primary-selection-unstable-v1-client-protocol.h',
        command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])

    primary_selection_v1_code = custom_target('primary-selection-v1-private-code',
        input : primary_selection_v1_xml,
        output : 'primary-selection-unstable-v1-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    cursor_shape_v1_header = custom_target('cursor-shape-v1-client-header',
        input : cursor_shape_v1_xml,
        output : 'cursor-shape-v1-client-protocol.h',
        command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])

    cursor_shape_v1_code = custom_target('cursor-shape-v1-private-code',
        input : cursor_shape_v1_xml,
        output : 'cursor-shape-v1-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    tablet_v2_code = custom_target('tablet-v2-private-code',
        input : tablet_v2_xml,
        output : 'tablet-v2-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    fractional_scale_v1_header = custom_target('fractional-scale-v1-client-header',
        input : fractional_scale_v1_xml,
        output : 'fractional-scale-v1-client-protocol.h',
        command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])

    fractional_scale_v1_code = custom_target('fractional-scale-v1-private-code',
        input : fractional_scale_v1_xml,
        output : 'fractional-scale-v1-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    viewporter_header = custom_target('viewporter-client-header',
        input : viewporter_xml,
        output : 'viewporter-client-protocol.h',
        command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])

    viewporter_code = custom_target('viewporter-private-code',
        input : viewporter_xml,
        output : 'viewporter-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    xdg_decoration_v1_header = custom_target('xdg-decoration-v1-client-header',
        input : xdg_decoration_v1_xml,
        output : 'xdg-decoration-unstable-v1-client-protocol.h',
        command : [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@'])

    xdg_decoration_v1_code = custom_target('xdg-decoration-v1-private-code',
        input : xdg_decoration_v1_xml,
        output : 'xdg-decoration-unstable-v1-protocol.c',
        command : [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@'])

    nk_sources += files(
        'src/platform/linux/atspi_dbus.cpp',
        'src/platform/linux/clipboard_transfer.cpp',
        'src/platform/linux/wayland_drop.cpp',
        'src/platform/linux/wayland_backend.cpp',
        'src/platform/linux/wayland_portal_helpers.cpp',
        'src/platform/linux/wayland_surface.cpp',
        'src/platform/linux/wayland_input.cpp',
        'src/text/linux/freetype_shaper.cpp',
    )
    nk_sources += [
        xdg_shell_header,
        xdg_shell_code,
        text_input_v3_header,
        text_input_v3_code,
        primary_selection_v1_header,
        primary_selection_v1_code,
        cursor_shape_v1_header,
        cursor_shape_v1_code,
        tablet_v2_code,
        fractional_scale_v1_header,
        fractional_scale_v1_code,
        viewporter_header,
        viewporter_code,
        xdg_decoration_v1_header,
        xdg_decoration_v1_code,
    ]

    nk_deps += [wayland_client_dep, xkbcommon_dep, freetype_dep, fontconfig_dep, harfbuzz_dep, gio_dep]

elif host_system == 'windows'
    add_project_arguments(
        '-DWIN32_LEAN_AND_MEAN',
        '-DNOMINMAX',
        '-DUNICODE',
        '-D_UNICODE',
        '-D_CRT_SECURE_NO_WARNINGS',
        language : 'cpp',
    )
    if cpp_compiler.get_id() == 'clang' or cpp_compiler.get_id() == 'clang-cl'
        add_project_arguments('-Wno-c2y-extensions', language : 'cpp')
    endif

    user32_dep = cpp_compiler.find_library('user32', required : true)
    gdi32_dep = cpp_compiler.find_library('gdi32', required : true)
    advapi32_dep = cpp_compiler.find_library('advapi32', required : true)
    dwmapi_dep = cpp_compiler.find_library('dwmapi', required : true)
    ole32_dep = cpp_compiler.find_library('ole32', required : true)
    shell32_dep = cpp_compiler.find_library('shell32', required : true)
    shcore_dep = cpp_compiler.find_library('shcore', required : true)
    imm32_dep = cpp_compiler.find_library('imm32', required : true)
    uiautomationcore_dep = cpp_compiler.find_library('uiautomationcore', required : true)
    dwrite_dep = cpp_compiler.find_library('dwrite', required : true)
    d3d11_dep = cpp_compiler.find_library('d3d11', required : true)
    d3d12_dep = cpp_compiler.find_library('d3d12', required : true)
    d3dcompiler_dep = cpp_compiler.find_library('d3dcompiler', required : true)
    dxgi_dep = cpp_compiler.find_library('dxgi', required : true)

    nk_sources += files(
        'src/platform/windows/win32_backend.cpp',
        'src/platform/windows/win32_spell_checker.cpp',
        'src/platform/windows/uia_provider.cpp',
        'src/render/directx_renderer.cpp',
        'src/render/directx_device.cpp',
        'src/text/windows/directwrite_text_shaper.cpp',
        'src/text/windows/gdi_text_shaper.cpp',
    )

    # These import libraries are identical across i686 and x86_64 Windows; the
    # 32-bit vs 64-bit distinction is handled by the toolchain/cross file, not
    # by selecting different libraries here.
    nk_windows_system_deps = [user32_dep, gdi32_dep, advapi32_dep, dwmapi_dep, ole32_dep, shell32_dep, shcore_dep, imm32_dep, uiautomationcore_dep, dwrite_dep, d3d11_dep, d3d12_dep, d3dcompiler_dep, dxgi_dep]
    nk_deps += nk_windows_system_deps
    # NodalKit is a static_library on Windows (see below), so every one of these
    # must land in nodalkit.pc's Libs.private for downstream links to resolve.
    nk_pkgconfig_private_deps += nk_windows_system_deps
endif

# Windows links the Vulkan loader through its import library, like DirectX.
vulkan_option = get_option('vulkan').require(
    host_system in ['linux', 'windows'],
    error_message : 'Vulkan is supported on Linux and Windows only',
)
vulkan_enabled = false
nk_consumer_deps = []
nk_pkgconfig_libs = []
if not vulkan_option.disabled()
    vulkan_bin_dirs = []
    if host_system == 'windows'
        python = import('python').find_installation()
        sdk = run_command(python, '-c', 'import os; print(os.getenv("VULKAN_SDK", ""))',
                          check : true).stdout().strip()
        vulkan_args = []
        vulkan_lib_dirs = []
        if sdk != ''
            vulkan_args += '-I' + (sdk / 'Include')
            vulkan_bin_dirs += sdk / 'Bin'
            vulkan_lib_dirs += sdk / (host_cpu == 'x86' ? 'Lib32' : 'Lib')
        endif
        vulkan_dep = cpp_compiler.find_library('vulkan-1', dirs : vulkan_lib_dirs,
                                               required : vulkan_option)
        have_vulkan = vulkan_dep.found() and cpp_compiler.has_header('vulkan/vulkan.h',
            args : vulkan_args, required : vulkan_option)
    else
        vulkan_dep = dependency('vulkan', required : vulkan_option)
        have_vulkan = vulkan_dep.found()
    endif
    glslang_validator = find_program('glslangValidator', dirs : vulkan_bin_dirs,
                                     native : true, required : vulkan_option)
    vulkan_enabled = have_vulkan and glslang_validator.found()
endif
if vulkan_enabled
    foreach shader : ['primitive', 'image']
        foreach stage : ['vert', 'frag']
            stem = 'vulkan_' + shader + '_' + stage + '_spv'
            nk_sources += custom_target('vulkan-' + shader + '-' + stage + '-spv',
                input : 'src/render/shaders/vulkan_' + shader + '.' + stage,
                output : stem + '.h',
                command : [glslang_validator, '-V', '-S', stage, '-x',
                           '--vn', 'nk_' + stem, '@INPUT@', '-o', '@OUTPUT@'],
            )
        endforeach
    endforeach
    nk_sources += files('src/render/vulkan_renderer.cpp')
    nk_cpp_args += ['-DNK_HAVE_VULKAN']
    if host_system == 'windows'
        nk_cpp_args += vulkan_args
        # find_library can return an absolute SDK path. Use it for in-tree
        # links only and let installed consumers supply their own library path.
        nk_consumer_deps += vulkan_dep
        nk_pkgconfig_libs += '-lvulkan-1'
    else
        nk_deps += vulkan_dep
    endif
endif
summary('Vulkan renderer', vulkan_enabled, bool_yn : true)

# --- Sanitizer support ---

windows_sanitizer_runtime_dir = ''
if get_option('b_sanitize') != 'none'
    # The frame-pointer flag is a GCC/Clang spelling; MSVC does not know it
    # (its debug runtimes already keep frame pointers where it matters).
    if cpp_compiler.get_id() in ['clang', 'clang-cl', 'gcc']
        foreach lang : nk_enabled_languages
            add_project_arguments('-fno-omit-frame-pointer', language : lang)
            add_project_link_arguments('-fno-omit-frame-pointer', language : lang)
        endforeach
    endif

    if host_system == 'windows' and cpp_compiler.get_id() == 'clang'
        # Meson's MSVC-ABI linker does not forward the GNU Clang sanitizer
        # driver flags. The driver must select and link its own runtime.
        windows_vscrt = get_option('b_vscrt')
        if windows_vscrt == 'from_buildtype'
            windows_vscrt = get_option('buildtype') == 'debug' ? 'mdd' : 'md'
        elif windows_vscrt == 'static_from_buildtype'
            windows_vscrt = get_option('buildtype') == 'debug' ? 'mtd' : 'mt'
        endif
        if get_option('b_sanitize').contains('address') and windows_vscrt in ['mdd', 'mtd']
            error('Windows Clang AddressSanitizer requires the release CRT. Use -Db_vscrt=md or --native-file ci/windows-asan-clang.ini (debug symbols remain enabled).')
        endif
        add_project_link_arguments('-fsanitize=' + get_option('b_sanitize'), language : 'cpp')
        if windows_vscrt == 'md'
            # Clang selects the dynamic CRT sanitizer thunk from _DLL even
            # when the link command contains only precompiled objects.
            add_project_link_arguments('-D_DLL', language : 'cpp')
        endif
        if get_option('b_sanitize').contains('address')
            asan_arch = host_cpu == 'x86' ? 'i386' : host_cpu
            asan_dll = 'clang_rt.asan_dynamic-' + asan_arch + '.dll'
            asan_dll_path = run_command(cpp_compiler.cmd_array(),
                '--print-file-name=' + asan_dll, check : true).stdout().strip()
            fs = import('fs')
            if not fs.is_file(asan_dll_path)
                error('Missing Windows Clang sanitizer runtime: ' + asan_dll)
            endif
            windows_sanitizer_runtime_dir = fs.parent(asan_dll_path)
        endif
    endif
endif

# --- Build library ---

# The generated header rides along as a source so every internal target that
# consumes nk_dep gets the build directory on its include path.
nk_sources += [nk_version_h]

if host_system == 'windows'
    nk_lib = static_library('NodalKit', nk_sources,
        include_directories : nk_inc,
        dependencies : nk_deps,
        install : true,
        cpp_args : nk_cpp_args,
    )
else
    # Each 0.x minor has its own runtime identity. Keep RC suffixes out
    # of the loader's numeric version fields.
    nk_library_version = meson.project_version().split('-')[0]
    nk_abi_version = nk_version_parts[0]
    if nk_abi_version == '0'
        nk_abi_version += '.' + nk_version_parts[1]
    endif
    nk_lib = shared_library('NodalKit', nk_sources,
        version : nk_library_version,
        soversion : nk_abi_version,
        darwin_versions : [nk_abi_version, nk_library_version],
        include_directories : nk_inc,
        dependencies : nk_deps,
        install : true,
        cpp_args : nk_cpp_args,
    )
endif

# include_directories('.') adds both the source root and the build root, so
# in-tree consumers of nk_dep can include the generated nk_version.h.
nk_dep = declare_dependency(
    include_directories : [nk_inc, include_directories('.')],
    link_with : nk_lib,
    dependencies : nk_consumer_deps,
    sources : [nk_version_h],
)

install_subdir('include/nk',
    install_dir : get_option('includedir') / 'nk',
    strip_directory : true,
)

install_data(nk_version_h,
    install_dir : get_option('includedir'),
)

pkgconfig.generate(
    libraries : [nk_lib] + nk_pkgconfig_libs,
    libraries_private : nk_pkgconfig_private_deps,
    filebase : 'nodalkit',
    name : 'NodalKit',
    description : 'C++-first GUI toolkit for modern desktop applications',
    version : meson.project_version(),
)

if not meson.is_subproject()
    subdir('examples')
    subdir('tests')
    subdir('tools')
endif
