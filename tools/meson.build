frame_diag_diff = executable('nk_frame_diag_diff',
    'frame_diag_diff.cpp',
    dependencies : nk_dep,
)

debug_bundle_view = executable('nk_debug_bundle_view',
    'debug_bundle_view.cpp',
    dependencies : nk_dep,
)

frame_diag_view = executable('nk_frame_diag_view',
    'frame_diag_view.cpp',
    dependencies : nk_dep,
)

render_snapshot_view = executable('nk_render_snapshot_view',
    'render_snapshot_view.cpp',
    dependencies : nk_dep,
)

atspi_snapshot_view = executable('nk_atspi_snapshot_view',
    'atspi_snapshot_view.cpp',
    dependencies : nk_dep,
)

widget_debug_view = executable('nk_widget_debug_view',
    'widget_debug_view.cpp',
    dependencies : nk_dep,
)

trace_diff = executable('nk_trace_diff',
    'trace_diff.cpp',
    dependencies : nk_dep,
)

trace_view = executable('nk_trace_view',
    'trace_view.cpp',
    dependencies : nk_dep,
)

trace_capture_harness = executable('nk_trace_capture_harness',
    'trace_capture_harness.cpp',
    'trace_capture_baseline.cpp',
    dependencies : nk_dep,
)

if host_system == 'windows'
    renderer_benchmark = executable('nk_windows_renderer_benchmark',
        'windows_renderer_benchmark.cpp',
        dependencies : nk_dep,
    )
    benchmark_backends = ['d3d11', 'd3d12']
    if vulkan_enabled
        benchmark_backends += 'vulkan'
    endif
    foreach backend : benchmark_backends
        foreach workload : ['text', 'scroll', 'localized-redraw', 'resize']
            benchmark(backend + '-' + workload, renderer_benchmark,
                args : [backend, workload], suite : 'windows-renderers',
                timeout : 120,
            )
        endforeach
    endforeach
endif

overlay_screenshot_harness = executable('nk_overlay_screenshot_harness',
    'overlay_screenshot_harness.cpp',
    dependencies : nk_dep,
)

python = import('python').find_installation()

run_target('install-smoke',
    command : [
        python,
        meson.project_source_root() / 'tools' / 'run_install_smoke.py',
        '--source-dir', meson.project_source_root(),
        '--work-dir', meson.project_build_root() / 'install_smoke',
        '--vulkan', vulkan_enabled ? 'enabled' : 'disabled',
    ],
)

frame_diag_baseline = meson.project_source_root() / 'tests' / 'fixtures' / 'frame_diag_baseline.json'
frame_diag_candidate_ok = meson.project_source_root() / 'tests' / 'fixtures' / 'frame_diag_candidate_ok.json'
frame_diag_candidate_bad = meson.project_source_root() / 'tests' / 'fixtures' / 'frame_diag_candidate_bad.json'
trace_baseline = meson.project_source_root() / 'tests' / 'fixtures' / 'trace_baseline.json'
trace_candidate_ok = meson.project_source_root() / 'tests' / 'fixtures' / 'trace_candidate_ok.json'
trace_candidate_bad = meson.project_source_root() / 'tests' / 'fixtures' / 'trace_candidate_bad.json'
stable_mixed_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_mixed_frame_diagnostics.json'
stable_mixed_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_mixed_trace.json'
stable_text_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_text_heavy_frame_diagnostics.json'
stable_text_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_text_heavy_trace.json'
stable_list_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_list_heavy_frame_diagnostics.json'
stable_list_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_list_heavy_trace.json'
stable_animation_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_animation_heavy_frame_diagnostics.json'
stable_animation_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_animation_heavy_trace.json'
stable_localized_redraw_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_localized_redraw_frame_diagnostics.json'
stable_localized_redraw_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_localized_redraw_trace.json'
stable_metal_localized_redraw_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_metal_localized_redraw_frame_diagnostics.json'
stable_metal_localized_redraw_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_metal_localized_redraw_trace.json'
stable_win32_text_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_win32_text_heavy_frame_diagnostics.json'
stable_win32_text_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_win32_text_heavy_trace.json'
stable_win32_list_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_win32_list_heavy_frame_diagnostics.json'
stable_win32_list_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_win32_list_heavy_trace.json'
stable_win32_animation_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_win32_animation_heavy_frame_diagnostics.json'
stable_win32_animation_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_win32_animation_heavy_trace.json'
stable_macos_text_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_macos_text_heavy_frame_diagnostics.json'
stable_macos_text_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_macos_text_heavy_trace.json'
stable_macos_list_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_macos_list_heavy_frame_diagnostics.json'
stable_macos_list_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_macos_list_heavy_trace.json'
stable_macos_animation_artifact = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_macos_animation_heavy_frame_diagnostics.json'
stable_macos_animation_trace = meson.project_source_root() / 'tests' / 'fixtures' / 'stable_macos_animation_heavy_trace.json'
trace_capture_harness_mixed_artifact = meson.project_build_root() / 'trace_capture_harness_mixed_artifact.json'
trace_capture_harness_mixed_trace = meson.project_build_root() / 'trace_capture_harness_mixed_trace.json'
trace_capture_harness_text_artifact = meson.project_build_root() / 'trace_capture_harness_text_artifact.json'
trace_capture_harness_text_trace = meson.project_build_root() / 'trace_capture_harness_text_trace.json'
trace_capture_harness_list_artifact = meson.project_build_root() / 'trace_capture_harness_list_artifact.json'
trace_capture_harness_list_trace = meson.project_build_root() / 'trace_capture_harness_list_trace.json'
trace_capture_harness_animation_artifact = meson.project_build_root() / 'trace_capture_harness_animation_artifact.json'
trace_capture_harness_animation_trace = meson.project_build_root() / 'trace_capture_harness_animation_trace.json'
trace_capture_harness_localized_redraw_artifact = meson.project_build_root() / 'trace_capture_harness_localized_redraw_artifact.json'
trace_capture_harness_localized_redraw_trace = meson.project_build_root() / 'trace_capture_harness_localized_redraw_trace.json'
trace_capture_harness_metal_localized_redraw_artifact = meson.project_build_root() / 'trace_capture_harness_metal_localized_redraw_artifact.json'
trace_capture_harness_metal_localized_redraw_trace = meson.project_build_root() / 'trace_capture_harness_metal_localized_redraw_trace.json'
overlay_screenshot_layout = meson.project_build_root() / 'overlay_layout_bounds.ppm'
overlay_screenshot_dirty = meson.project_build_root() / 'overlay_dirty_widgets.ppm'
overlay_screenshot_inspector = meson.project_build_root() / 'overlay_inspector.ppm'
overlay_screenshot_docked = meson.project_build_root() / 'overlay_inspector_docked.ppm'
overlay_screenshot_filter = meson.project_build_root() / 'overlay_widget_filter.ppm'
overlay_screenshot_render_focus = meson.project_build_root() / 'overlay_render_focus.ppm'
sanitizers_enabled = get_option('b_sanitize') != 'none'

frame_diag_diff_args = [
    '--max-total-ms-regression=0.5',
    '--max-frame-total-ms-regression=0.5',
    '--max-frame-layout-ms-regression=0.3',
    '--max-frame-snapshot-ms-regression=0.3',
    '--max-frame-render-ms-regression=0.5',
    '--max-frame-present-ms-regression=0.3',
    '--max-render-node-regression=2',
    '--max-text-shape-regression=1',
    '--max-image-upload-regression=1',
    '--max-model-materialize-regression=1',
    '--max-frame-redraw-request-regression=1',
    '--max-frame-layout-request-regression=1',
]

trace_diff_args = [
    '--max-frame-ms-regression=1.0',
    '--max-over-budget-frame-regression=0',
    '--max-slow-frame-regression=0',
    '--max-very-slow-frame-regression=0',
    '--max-posted-task-regression=1',
    '--max-timeout-regression=0',
    '--max-interval-regression=0',
    '--max-idle-regression=0',
    '--max-unlabeled-runtime-regression=0',
]

test('frame_diag_diff_ok',
    frame_diag_diff,
    args : [frame_diag_baseline, frame_diag_candidate_ok] + frame_diag_diff_args,
)

test('frame_diag_diff_regression',
    frame_diag_diff,
    args : [frame_diag_baseline, frame_diag_candidate_bad] + frame_diag_diff_args,
    expected_fail : true,
)

test('debug_bundle_view',
    debug_bundle_view,
    args : [meson.project_source_root() / 'tests' / 'fixtures' / 'debug_bundle_fixture', '--summary-only'],
)

test('frame_diag_view',
    frame_diag_view,
    args : [frame_diag_baseline, '--summary-only'],
)

test('frame_diag_view_filter',
    frame_diag_view,
    args : [frame_diag_baseline, '--reason=widget-redraw'],
)

test('render_snapshot_view',
    render_snapshot_view,
    args : [meson.project_source_root() / 'tests' / 'fixtures' / 'render_snapshot_fixture.json'],
)

test('render_snapshot_view_filter',
    render_snapshot_view,
    args : [
        meson.project_source_root() / 'tests' / 'fixtures' / 'render_snapshot_fixture.json',
        '--kind=text',
        '--source-widget=fixture-label',
    ],
)

test('atspi_snapshot_view',
    atspi_snapshot_view,
    args : [meson.project_source_root() / 'tests' / 'fixtures' / 'atspi_widget_debug_fixture.json', '--summary-only'],
)

test('atspi_snapshot_view_filter',
    atspi_snapshot_view,
    args : [
        meson.project_source_root() / 'tests' / 'fixtures' / 'atspi_widget_debug_fixture.json',
        '--role=push button',
        '--action=activate',
        '--find=search',
    ],
)

test('widget_debug_view',
    widget_debug_view,
    args : [meson.project_source_root() / 'tests' / 'fixtures' / 'widget_debug_fixture.json', '--summary-only'],
)

test('widget_debug_view_filter',
    widget_debug_view,
    args : [
        meson.project_source_root() / 'tests' / 'fixtures' / 'widget_debug_fixture.json',
        '--find=accent',
    ],
)

test('widget_debug_view_state_filter',
    widget_debug_view,
    args : [
        meson.project_source_root() / 'tests' / 'fixtures' / 'widget_debug_fixture.json',
        '--state=focused',
    ],
)

test('trace_diff_ok',
    trace_diff,
    args : [trace_baseline, trace_candidate_ok] + trace_diff_args,
)

test('trace_diff_regression',
    trace_diff,
    args : [trace_baseline, trace_candidate_bad] + trace_diff_args,
    expected_fail : true,
)

test('trace_view',
    trace_view,
    args : [trace_baseline, '--summary-only'],
)

test('trace_view_filter',
    trace_view,
    args : [trace_baseline, '--reason=idle', '--label=baseline.idle'],
)

test('trace_capture_harness',
    trace_capture_harness,
    args : [
        'mixed',
        trace_capture_harness_mixed_artifact,
        trace_capture_harness_mixed_trace,
    ] + (sanitizers_enabled ? [] : [
        '--baseline-artifact=' + stable_mixed_artifact,
        '--baseline-trace=' + stable_mixed_trace,
    ]),
    is_parallel : false,
)

# The text-heavy / list-heavy / animation-heavy baselines reflect wall-clock
# frame timing, which is platform-dependent: Linux uses FreeType + fontconfig
# text shaping with a stub surface present, Windows uses DirectWrite + Win32 GDI
# BitBlt, and macOS uses CoreText + AppKit. Different glyph metrics and per-frame
# present costs mean a single fixture set isn't portable, so each supported host
# pins its own baseline. macOS gates measured work counters while reporting timing
# as advisory. Sanitizers run code-path coverage without baseline comparisons.
host_system = host_machine.system()
heavy_baseline_args = []
if not sanitizers_enabled and host_system == 'linux'
    heavy_text_baseline_artifact = stable_text_artifact
    heavy_text_baseline_trace = stable_text_trace
    heavy_list_baseline_artifact = stable_list_artifact
    heavy_list_baseline_trace = stable_list_trace
    heavy_animation_baseline_artifact = stable_animation_artifact
    heavy_animation_baseline_trace = stable_animation_trace
    heavy_baselines_supported = true
elif not sanitizers_enabled and host_system == 'windows'
    heavy_text_baseline_artifact = stable_win32_text_artifact
    heavy_text_baseline_trace = stable_win32_text_trace
    heavy_list_baseline_artifact = stable_win32_list_artifact
    heavy_list_baseline_trace = stable_win32_list_trace
    heavy_animation_baseline_artifact = stable_win32_animation_artifact
    heavy_animation_baseline_trace = stable_win32_animation_trace
    heavy_baselines_supported = true
elif not sanitizers_enabled and host_system == 'darwin'
    heavy_text_baseline_artifact = stable_macos_text_artifact
    heavy_text_baseline_trace = stable_macos_text_trace
    heavy_list_baseline_artifact = stable_macos_list_artifact
    heavy_list_baseline_trace = stable_macos_list_trace
    heavy_animation_baseline_artifact = stable_macos_animation_artifact
    heavy_animation_baseline_trace = stable_macos_animation_trace
    heavy_baseline_args = ['--baseline-policy=counters']
    heavy_baselines_supported = true
else
    heavy_baselines_supported = false
endif

test('trace_capture_harness_text_heavy',
    trace_capture_harness,
    args : [
        'text-heavy',
        trace_capture_harness_text_artifact,
        trace_capture_harness_text_trace,
    ] + (heavy_baselines_supported ? [
        '--baseline-artifact=' + heavy_text_baseline_artifact,
        '--baseline-trace=' + heavy_text_baseline_trace,
    ] + heavy_baseline_args : []),
    is_parallel : false,
)

test('trace_capture_harness_list_heavy',
    trace_capture_harness,
    args : [
        'list-heavy',
        trace_capture_harness_list_artifact,
        trace_capture_harness_list_trace,
    ] + (heavy_baselines_supported ? [
        '--baseline-artifact=' + heavy_list_baseline_artifact,
        '--baseline-trace=' + heavy_list_baseline_trace,
    ] + heavy_baseline_args : []),
    is_parallel : false,
)

test('trace_capture_harness_animation_heavy',
    trace_capture_harness,
    args : [
        'animation-heavy',
        trace_capture_harness_animation_artifact,
        trace_capture_harness_animation_trace,
    ] + (heavy_baselines_supported ? [
        '--baseline-artifact=' + heavy_animation_baseline_artifact,
        '--baseline-trace=' + heavy_animation_baseline_trace,
    ] + heavy_baseline_args : []),
    is_parallel : false,
)

test('trace_capture_harness_localized_redraw',
    trace_capture_harness,
    args : [
        'localized-redraw',
        trace_capture_harness_localized_redraw_artifact,
        trace_capture_harness_localized_redraw_trace,
    ] + (sanitizers_enabled ? [] : [
        '--baseline-artifact=' + stable_localized_redraw_artifact,
        '--baseline-trace=' + stable_localized_redraw_trace,
    ]),
    is_parallel : false,
)

if host_machine.system() == 'darwin'
    foreach scenario : ['text-heavy', 'list-heavy', 'animation-heavy']
        fixture_name = scenario.replace('-', '_')
        test('trace_capture_harness_metal_' + fixture_name,
            trace_capture_harness,
            args : [
                scenario,
                meson.project_build_root() / ('trace_capture_harness_metal_' + fixture_name + '_artifact.json'),
                meson.project_build_root() / ('trace_capture_harness_metal_' + fixture_name + '_trace.json'),
                '--backend=metal',
            ] + (sanitizers_enabled ? [] : [
                '--baseline-artifact=' + meson.project_source_root() / 'tests' / 'fixtures' / ('stable_metal_' + fixture_name + '_frame_diagnostics.json'),
                '--baseline-trace=' + meson.project_source_root() / 'tests' / 'fixtures' / ('stable_metal_' + fixture_name + '_trace.json'),
                '--baseline-policy=counters',
            ]),
            is_parallel : false,
        )
    endforeach

    test('trace_capture_harness_metal_localized_redraw',
        trace_capture_harness,
        args : [
            'localized-redraw',
            trace_capture_harness_metal_localized_redraw_artifact,
            trace_capture_harness_metal_localized_redraw_trace,
            '--backend=metal',
            '--capture-startup',
        ] + (sanitizers_enabled ? [] : [
            '--baseline-artifact=' + stable_metal_localized_redraw_artifact,
            '--baseline-trace=' + stable_metal_localized_redraw_trace,
        ]),
        is_parallel : false,
    )
endif

test('overlay_screenshot_harness',
    overlay_screenshot_harness,
    args : [
        overlay_screenshot_layout,
        overlay_screenshot_dirty,
        overlay_screenshot_inspector,
        overlay_screenshot_docked,
        overlay_screenshot_filter,
        overlay_screenshot_render_focus,
    ],
)
