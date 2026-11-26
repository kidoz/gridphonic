project(
    'gridphonic',
    'cpp',
    version: '0.1.0',
    license: 'MIT',
    meson_version: '>=1.11.0',
    default_options: [
        'cpp_std=c++23',
        'warning_level=3',
        'b_ndebug=if-release',
        'catch2:tests=false',
        'catch2:install=false',
        'ctorwire:build_tests=false',
        'ctorwire:build_examples=false',
        'ctorwire:werror=false',
        'formatx:benchmarks=false',
        'formatx:examples=false',
        'formatx:fuzzing=false',
        'formatx:simd=false',
        'formatx:tests=false',
        'logspine:build_examples=false',
        'logspine:build_tests=false',
        'logspine:build_benchmarks=false',
        'logspine:network=false',
        'logspine:werror=false',
        'nodalkit:werror=false',
    ],
)

cpp = meson.get_compiler('cpp')
python = import('python').find_installation('python3')

project_args = []
if cpp.get_id() in ['clang', 'apple-clang', 'gcc']
    project_args += [
        '-Wall',
        '-Wextra',
        '-Wpedantic',
        '-Wconversion',
        '-Wsign-conversion',
        '-Wshadow',
    ]
endif
if get_option('werror')
    project_args += ['-Werror']
endif
if get_option('developer_mode')
    project_args += ['-DGRIDPHONIC_DEVELOPER_MODE=1']
endif

src_inc = include_directories('src')

# The pinned wraps are the only source of these dependencies. Looking for a system-installed
# copy first would silently replace an inspected revision with whatever the machine has.
ctorwire_project = subproject(
    'ctorwire',
    default_options: [
        'build_tests=false',
        'build_examples=false',
        'werror=false',
    ],
)
ctorwire_dep = ctorwire_project.get_variable('ctorwire_dep')

logspine_project = subproject(
    'logspine',
    default_options: [
        'build_examples=false',
        'build_tests=false',
        'build_benchmarks=false',
        'network=false',
        'werror=false',
    ],
)
logspine_dep = logspine_project.get_variable('logspine_dep')

formatx_project = subproject(
    'formatx',
    default_options: [
        'benchmarks=false',
        'examples=false',
        'fuzzing=false',
        'simd=false',
        'tests=false',
    ],
)
formatx_dep = formatx_project.get_variable('formatx_dep')

core_sources = files(
    'src/core/project.cpp',
    'src/core/pattern.cpp',
    'src/core/tempo_map.cpp',
)
gridphonic_core = static_library(
    'gridphonic_core',
    core_sources,
    include_directories: src_inc,
    cpp_args: project_args,
)
gridphonic_core_dep = declare_dependency(
    link_with: gridphonic_core,
    include_directories: src_inc,
)

midi_sources = files('src/midi/smf.cpp')
gridphonic_midi = static_library(
    'gridphonic_midi',
    midi_sources,
    include_directories: src_inc,
    cpp_args: project_args,
    dependencies: [gridphonic_core_dep],
)
gridphonic_midi_dep = declare_dependency(
    link_with: gridphonic_midi,
    include_directories: src_inc,
    dependencies: [gridphonic_core_dep],
)

tracker_sources = files('src/tracker/pattern.cpp')
gridphonic_tracker = static_library(
    'gridphonic_tracker',
    tracker_sources,
    include_directories: src_inc,
    cpp_args: project_args,
    dependencies: [gridphonic_core_dep],
)
gridphonic_tracker_dep = declare_dependency(
    link_with: gridphonic_tracker,
    include_directories: src_inc,
    dependencies: [gridphonic_core_dep],
)

dsp_sources = files('src/dsp/gain.cpp')
gridphonic_dsp = static_library(
    'gridphonic_dsp',
    dsp_sources,
    include_directories: src_inc,
    cpp_args: project_args,
)
gridphonic_dsp_dep = declare_dependency(
    link_with: gridphonic_dsp,
    include_directories: src_inc,
)

audio_sources = files(
    'src/audio/click_playback.cpp',
    'src/audio/offline_renderer.cpp',
    'src/audio/playback_snapshot.cpp',
    'src/audio/scheduler.cpp',
)
gridphonic_audio = static_library(
    'gridphonic_audio',
    audio_sources,
    include_directories: src_inc,
    cpp_args: project_args,
    dependencies: [gridphonic_core_dep, gridphonic_tracker_dep, gridphonic_dsp_dep],
)
gridphonic_audio_dep = declare_dependency(
    link_with: gridphonic_audio,
    include_directories: src_inc,
    dependencies: [gridphonic_core_dep, gridphonic_tracker_dep, gridphonic_dsp_dep],
)

io_sources = files(
    'src/io/project_repository.cpp',
    'src/io/temporary_file.cpp',
    'src/io/wav_writer.cpp',
)
gridphonic_io = static_library(
    'gridphonic_io',
    io_sources,
    include_directories: src_inc,
    cpp_args: project_args,
    dependencies: [gridphonic_core_dep, gridphonic_dsp_dep, formatx_dep],
)
gridphonic_io_dep = declare_dependency(
    link_with: gridphonic_io,
    include_directories: src_inc,
    dependencies: [gridphonic_core_dep, gridphonic_dsp_dep, formatx_dep],
)

app_sources = files(
    'src/app/application.cpp',
    'src/app/logspine_logger.cpp',
    'src/app/services.cpp',
)
gridphonic_app = static_library(
    'gridphonic_app',
    app_sources,
    include_directories: src_inc,
    cpp_args: project_args,
    dependencies: [
        gridphonic_core_dep,
        gridphonic_midi_dep,
        gridphonic_tracker_dep,
        gridphonic_audio_dep,
        gridphonic_io_dep,
        logspine_dep,
    ],
)
gridphonic_app_dep = declare_dependency(
    link_with: gridphonic_app,
    include_directories: src_inc,
    dependencies: [
        gridphonic_core_dep,
        gridphonic_midi_dep,
        gridphonic_tracker_dep,
        gridphonic_audio_dep,
        gridphonic_io_dep,
        logspine_dep,
    ],
)

platform_sources = files(
    'src/platform/clock.cpp',
    'src/platform/metronome_player.cpp',
)
platform_deps = [gridphonic_audio_dep]
if host_machine.system() == 'darwin'
    platform_deps += dependency('appleframeworks', modules: ['AudioToolbox'])
endif
gridphonic_platform = static_library(
    'gridphonic_platform',
    platform_sources,
    include_directories: src_inc,
    cpp_args: project_args,
    dependencies: platform_deps,
)
gridphonic_platform_dep = declare_dependency(
    link_with: gridphonic_platform,
    include_directories: src_inc,
    dependencies: platform_deps,
)

if get_option('build_app')
    nodalkit_project = subproject(
        'nodalkit',
        default_options: [
            'werror=false',
        ],
    )
    nodalkit_dep = nodalkit_project.get_variable('nk_dep')
    executable(
        'gridphonic',
        files('src/frontend/main.cpp'),
        dependencies: [gridphonic_app_dep, gridphonic_platform_dep, ctorwire_dep, nodalkit_dep],
        cpp_args: project_args,
        install: true,
    )
endif

if get_option('build_tools')
    executable(
        'gridphonic-render',
        files('tools/gridphonic_render.cpp'),
        dependencies: [gridphonic_audio_dep, gridphonic_io_dep],
        cpp_args: project_args,
        install: true,
    )
endif

if get_option('build_tests')
    catch2_dep = dependency('catch2-with-main', fallback: ['catch2', 'catch2_with_main_dep'])
    test_exe = executable(
        'gridphonic_tests',
        files('tests/gridphonic_tests.cpp', 'tests/tracker_editing_tests.cpp'),
        dependencies: [
            catch2_dep,
            ctorwire_dep,
            gridphonic_core_dep,
            gridphonic_midi_dep,
            gridphonic_tracker_dep,
            gridphonic_dsp_dep,
            gridphonic_audio_dep,
            gridphonic_io_dep,
            gridphonic_app_dep,
        ],
        cpp_args: project_args,
    )
    test('gridphonic_tests', test_exe)
    if get_option('build_app')
        frontend_test_exe = executable(
            'gridphonic_frontend_tests',
            files('tests/frontend_tracker_tests.cpp'),
            dependencies: [catch2_dep, gridphonic_app_dep, nodalkit_dep],
            cpp_args: project_args,
        )
        test('gridphonic_frontend_tests', frontend_test_exe)
    endif
endif

if get_option('enable_format')
    run_target(
        'format',
        command: [python, files('tools/format.py')],
    )
    run_target(
        'format-check',
        command: [python, files('tools/format_check.py')],
    )
endif

if get_option('enable_clang_tidy')
    run_target(
        'clang-tidy',
        command: [python, files('tools/run_clang_tidy.py'), meson.current_build_dir()],
    )
    run_target(
        'tidy',
        command: [python, files('tools/run_clang_tidy.py'), meson.current_build_dir()],
    )
endif

run_target(
    'quality',
    command: [python, files('tools/quality.py'), meson.current_build_dir()],
)
