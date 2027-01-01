project('nodalkit-parent-smoke', 'cpp', default_options : ['cpp_std=c++20'])

nodalkit = subproject('nodalkit')
consumer = executable('consumer', 'main.cpp', dependencies : nodalkit.get_variable('nk_dep'))
test('consumer', consumer)
