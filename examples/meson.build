executable('hello_world',
    'hello_world.cpp',
    dependencies : nk_dep,
)

executable('counter',
    'counter.cpp',
    dependencies : nk_dep,
)

executable('shared_actions', 'shared_actions.cpp', dependencies : nk_dep)

executable('professional_controls', 'professional_controls.cpp', dependencies : nk_dep)
executable('desktop_controls', 'desktop_controls.cpp', 'desktop_gallery.cpp', dependencies : nk_dep)

executable('search_input',
    'search_input.cpp',
    dependencies : nk_dep,
)

executable('multiline_input',
    'multiline_input.cpp',
    dependencies : nk_dep,
)

executable('long_task',
    'long_task.cpp',
    dependencies : nk_dep,
)

process_launch = executable('process_launch',
    'process_launch.cpp',
    dependencies : nk_dep,
)

executable('accessibility_probe',
    'accessibility_probe.cpp',
    dependencies : nk_dep,
)

executable('showcase',
    [
        'showcase/main.cpp',
        'showcase/showcase_app.cpp',
        'desktop_gallery.cpp',
        'showcase/showcase_pattern.cpp',
        'showcase/showcase_profile.cpp',
    ],
    dependencies : nk_dep,
)

trading_feed = get_option('trading_feed')
trading_curl = dependency('libcurl', version : '>=8.13.0', method : 'pkg-config', required : trading_feed)
trading_json = dependency('nlohmann_json', version : '>=3.10', method : 'pkg-config', required : trading_feed)
trading_deps = [nk_dep]
trading_args = []
trading_sources = files(
    'trading_terminal/trading_terminal_app.cpp',
    'trading_terminal/trading_model.cpp',
    'trading_terminal/market_feed.cpp',
    'trading_terminal/candlestick_chart.cpp',
    'trading_terminal/order_ticket.cpp',
    'trading_terminal/orders_view.cpp',
    'trading_terminal/watchlist_view.cpp',
    'trading_terminal/positions_view.cpp',
    'trading_terminal/instrument_chart_panel.cpp',
)
if trading_curl.found() and trading_json.found()
    trading_deps += [trading_curl, trading_json, dependency('threads')]
    trading_args += ['-DTRADING_FEED']
    trading_sources += files('trading_terminal/hyperliquid.cpp')
endif

summary('Trading terminal feed', trading_curl.found() and trading_json.found())
executable('trading_terminal',
    'trading_terminal/main.cpp',
    trading_sources,
    dependencies : trading_deps,
    cpp_args : trading_args,
)
