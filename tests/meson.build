catch2_test_dep = dependency('catch2-with-main', required : false)
if not catch2_test_dep.found()
    catch2_proj = subproject('catch2', default_options : ['tests=false', 'install=false'])
    catch2_test_dep = catch2_proj.get_variable('catch2_with_main_dep')
endif

test_python = import('python').find_installation()
renderer_test_runner = files('../tools/run_renderer_test.py')

# Point LeakSanitizer at our suppressions file for every test run. This is a no-op
# for non-sanitizer builds (LSAN_OPTIONS is ignored) and, under -Db_sanitize, stops
# the third-party libdbus/AT-SPI atk-bridge leaks from failing the suite while still
# catching genuine NodalKit leaks. See lsan_suppressions.txt.
#
# fast_unwind_on_malloc=0: distro libraries are built without frame pointers, so
# the fast unwinder records garbage PCs inside them and module-name suppressions
# like leak:libfontconfig never match. The slow unwinder walks their DWARF CFI
# and produces the real modules.
test_environment = environment()
test_environment.set('LSAN_OPTIONS', 'suppressions=' + (meson.current_source_dir() / 'lsan_suppressions.txt') + ':fast_unwind_on_malloc=0')
if windows_sanitizer_runtime_dir != ''
    test_environment.prepend('PATH', windows_sanitizer_runtime_dir)
endif
add_test_setup('nodalkit',
    env : test_environment,
    is_default : true,
)

test_signal = executable('test_signal',
    'signal_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('signal', test_signal)

test('process_launch', process_launch, args : ['--headless'])

test_actions = executable('test_actions', 'actions_test.cpp', dependencies : [nk_dep, catch2_test_dep])
test('actions', test_actions)

test_event_loop = executable('test_event_loop',
    'event_loop_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('event_loop', test_event_loop)

test_property = executable('test_property',
    'property_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('property', test_property)

test_box = executable('test_box', 'box_test.cpp', dependencies : [nk_dep, catch2_test_dep])
test('box', test_box)

test_app = executable('test_basic_app',
    'basic_app_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
# Under sanitizers, disable the leak pass for this one test only: its
# accessibility worker thread tears down third-party (GIO/AT-SPI bus) blobs
# that LSAN reports as (<unknown module>) on CI images, so no stack-based
# suppression can ever match them. Memory-error detection stays on, and every
# other sanitized test keeps the full leak gate for NodalKit code.
# The suite drives real Wayland/Vulkan frames across ~140 cases; instrumented
# drivers on a sanitizer build push it past meson's default 30s budget.
basic_app_test_kwargs = {'timeout': 180}
if get_option('b_sanitize') != 'none'
    basic_app_test_kwargs += {'env': {'ASAN_OPTIONS': 'detect_leaks=0'}}
endif
test('basic_app', test_app, kwargs: basic_app_test_kwargs)

test_text_shaper = executable('test_text_shaper',
    'text_shaper_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('text_shaper', test_text_shaper)

test_renderer = executable('test_renderer',
    'renderer_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('renderer', test_renderer)

vulkan_test_deps = [nk_dep, catch2_test_dep]
if host_system == 'linux'
    vulkan_test_deps += cpp_compiler.find_library('dl')
endif
vulkan_test_args = []
vulkan_test_sources = files('vulkan_renderer_test.cpp')
if host_system == 'windows' and vulkan_enabled
    # The test resolver replaces one object from the static archive. No fault
    # switches or layer overrides are compiled into the installed library.
    vulkan_test_sources += files('win32_vulkan_faults.cpp')
    vulkan_test_args += vulkan_args + ['-DNK_TEST_WIN32_VULKAN']
endif
test_vulkan_renderer = executable('test_vulkan_renderer',
    vulkan_test_sources,
    cpp_args : vulkan_test_args,
    dependencies : vulkan_test_deps,
)
test('vulkan_renderer', test_python,
    args : [renderer_test_runner, test_vulkan_renderer], timeout : 120)

if host_system == 'windows' and vulkan_enabled
    foreach fault : ['loader', 'driver', 'dispatch', 'submit', 'device-lost', 'reset-fence', 'record']
        startup = fault in ['loader', 'driver', 'dispatch']
        test('vulkan_failure_' + fault, test_python,
            args : [renderer_test_runner, test_vulkan_renderer,
                    startup ? 'Win32 Vulkan startup falls back to software' : 'Vulkan recovers after a failed frame'],
            env : {'NK_TEST_VULKAN_FAULT' : fault},
            timeout : 30,
        )
    endforeach
elif host_system == 'linux' and vulkan_enabled
    vulkan_faults = shared_library('vulkan_test_faults',
        'vulkan_fault_injection.cpp',
        dependencies : [vulkan_dep, cpp_compiler.find_library('dl')],
        install : false,
    )
    foreach fault : ['submit', 'reset-fence', 'record']
        fault_env = {
            'LD_PRELOAD' : vulkan_faults.full_path(),
            'NK_TEST_VULKAN_FAULT' : fault,
        }
        if get_option('b_sanitize').contains('address')
            # The intentional LD_PRELOAD interposer precedes the ASan runtime.
            # Keep memory/leak checks and fatal errors; relax only this loader check.
            fault_env += {'ASAN_OPTIONS' : 'verify_asan_link_order=0:halt_on_error=1:abort_on_error=1:print_summary=1'}
        endif
        test('vulkan_failure_' + fault, test_vulkan_renderer,
            args : ['Vulkan recovers after a failed frame'],
            env : fault_env,
            timeout : 30,
        )
    endforeach
endif

test_theme = executable('test_theme',
    'theme_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('theme', test_theme)

test_service_locator = executable('test_service_locator',
    'service_locator_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('service_locator', test_service_locator)

test_state_store = executable('test_state_store',
    'state_store_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('state_store', test_state_store)

test_model = executable('test_model',
    'model_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('model', test_model)

test_trace_capture_baseline = executable('test_trace_capture_baseline',
    'trace_capture_baseline_test.cpp',
    '../tools/trace_capture_baseline.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('trace_capture_baseline', test_trace_capture_baseline)

test_settings = executable('test_settings',
    'settings_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('settings', test_settings)

test_message_catalog = executable('test_message_catalog',
    'message_catalog_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('message_catalog', test_message_catalog)

test_log_view = executable('test_log_view',
    'log_view_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('log_view', test_log_view)

test_drag_drop = executable('test_drag_drop',
    'drag_drop_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('drag_drop', test_drag_drop)

if host_system == 'windows'
    test_directx_renderer = executable('test_directx_renderer',
        'directx_renderer_test.cpp',
        dependencies : [nk_dep, catch2_test_dep],
    )
    test('directx_renderer', test_python,
        args : [renderer_test_runner, test_directx_renderer], timeout : 120)
    test_win32_native = executable('test_win32_native',
        'win32_native_test.cpp',
        dependencies : [nk_dep, catch2_test_dep],
    )
    # Exercises the system clipboard shared with the editor tests.
    test('win32_native', test_win32_native, is_parallel : false)
    test_win32_uia = executable('test_win32_uia',
        'win32_uia_test.cpp',
        dependencies : [nk_dep, catch2_test_dep],
    )
    # Non-parallel: drives real native windows through the UIA client API.
    test('win32_uia', test_win32_uia, is_parallel : false, timeout : 120)
endif

test_widget_controls = executable('test_widget_controls',
    'widget_controls_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('widget_controls', test_widget_controls)

test_search_field = executable('test_search_field',
    'search_field_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('search_field', test_search_field)

test_text_area_editing = executable('test_text_area_editing',
    'text_area_editing_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('text_area_editing', test_text_area_editing)

test_widget_views = executable('test_widget_views',
    'widget_views_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('widget_views', test_widget_views)

test_showcase_navigation = executable('test_showcase_navigation',
    'showcase_navigation_test.cpp',
    include_directories : include_directories('..'),
    dependencies : [nk_dep, catch2_test_dep],
)
test('showcase_navigation', test_showcase_navigation)

test_trading_terminal_model = executable('test_trading_terminal_model',
    'trading_terminal_model_test.cpp',
    '../examples/trading_terminal/trading_terminal_app.cpp',
    '../examples/trading_terminal/trading_model.cpp',
    '../examples/trading_terminal/candlestick_chart.cpp',
    '../examples/trading_terminal/order_ticket.cpp',
    '../examples/trading_terminal/orders_view.cpp',
    '../examples/trading_terminal/watchlist_view.cpp',
    '../examples/trading_terminal/positions_view.cpp',
    '../examples/trading_terminal/instrument_chart_panel.cpp',
    include_directories : include_directories('..'),
    dependencies : [nk_dep, catch2_test_dep],
)
test('trading_terminal_model', test_trading_terminal_model)

test_editor_scale_validation = executable('test_editor_scale_validation',
    'editor_scale_validation_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('editor_scale_validation', test_editor_scale_validation)

# Public API link audit: references every public symbol declared in
# include/nk/**/*.h and fails the build if any symbol has no implementation
# in libNodalKit (Shortcut-class bugs). Intentionally headless — catches
# no runtime issues, only link-time gaps.
test_public_api_audit = executable('test_public_api_audit',
    'public_api_audit/main.cpp',
    dependencies : [nk_dep],
)
test('public_api_audit', test_public_api_audit)

if host_machine.system() == 'linux'
    test_clipboard_transfer = executable('test_clipboard_transfer',
        'clipboard_transfer_test.cpp',
        '../src/platform/linux/clipboard_transfer.cpp',
        include_directories : include_directories('..'),
        dependencies : [nk_dep, catch2_test_dep],
    )
    test('clipboard_transfer', test_clipboard_transfer)
    test_wayland_drop = executable('test_wayland_drop',
        'wayland_drop_test.cpp',
        '../src/platform/linux/wayland_drop.cpp',
        dependencies : [nk_dep, catch2_test_dep],
    )
    test('wayland_drop', test_wayland_drop)

    test_wayland_portal_contract = executable('test_wayland_portal_contract',
        'wayland_portal_contract_test.cpp',
        '../src/platform/linux/wayland_portal_helpers.cpp',
        include_directories : include_directories('..'),
        dependencies : [nk_dep, catch2_test_dep],
    )
    test('wayland_portal_contract', test_wayland_portal_contract)
endif

test_accessibility_tree = executable('test_accessibility_tree',
    'accessibility_tree_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('accessibility_tree', test_accessibility_tree)

if host_system == 'darwin'
    test_metal_renderer = executable('test_metal_renderer',
        'metal_renderer_test.mm',
        dependencies : [nk_dep, catch2_test_dep, cocoa_dep],
    )
    test('metal_renderer', test_python,
        args : [renderer_test_runner, test_metal_renderer],
        env : {'MTL_DEBUG_LAYER': '1'},
        timeout : 60,
    )

    test_macos_accessibility = executable('test_macos_accessibility',
        'macos_accessibility_test.mm',
        '../examples/showcase/showcase_app.cpp',
        '../examples/desktop_gallery.cpp',
        '../examples/showcase/showcase_pattern.cpp',
        '../examples/showcase/showcase_profile.cpp',
        dependencies : [nk_dep, catch2_test_dep, cocoa_dep],
    )
    # Secure-input checks require exclusive ownership of native keyboard focus.
    test('macos_accessibility', test_macos_accessibility, is_parallel : false)
endif

test_desktop_controls = executable('test_desktop_controls', 'desktop_controls_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('desktop_controls', test_desktop_controls)
test_advanced_controls = executable('test_advanced_controls',
    'advanced_controls_test.cpp',
    '../examples/desktop_gallery.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('advanced_controls', test_advanced_controls)

test_professional_controls = executable('test_professional_controls',
    'professional_controls_test.cpp',
    dependencies : [nk_dep, catch2_test_dep],
)
test('professional_controls', test_professional_controls)
