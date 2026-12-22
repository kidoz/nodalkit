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

executable('trading_terminal',
    [
        'trading_terminal/main.cpp',
        'trading_terminal/trading_terminal_app.cpp',
        'trading_terminal/trading_model.cpp',
        'trading_terminal/candlestick_chart.cpp',
        'trading_terminal/order_ticket.cpp',
        'trading_terminal/orders_view.cpp',
        'trading_terminal/watchlist_view.cpp',
        'trading_terminal/positions_view.cpp',
        'trading_terminal/instrument_chart_panel.cpp',
    ],
    dependencies : nk_dep,
)
