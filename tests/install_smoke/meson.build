project('nodalkit-install-smoke', 'cpp',
    default_options : ['warning_level=3', 'werror=true', 'cpp_std=c++20'])

nodalkit_dep = dependency('nodalkit', method : 'pkg-config')

install_smoke = executable('nk_sdk_consumer_smoke',
    'main.cpp',
    dependencies : nodalkit_dep,
)

test('install_smoke', install_smoke)

dispatch = executable('nk_sdk_dispatch', 'dispatch.cpp', dependencies : nodalkit_dep)
test('virtual_dispatch', dispatch)
