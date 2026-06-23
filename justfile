set dotenv-load := false

builddir := "build"
asan_builddir := "build-asan"

default:
    @just --list

setup:
    meson setup {{builddir}} -Dbuild_app=true -Dbuild_tests=true -Dbuild_tools=true -Ddeveloper_mode=true

setup-fresh:
    rm -rf {{builddir}}
    meson setup {{builddir}} -Dbuild_app=true -Dbuild_tests=true -Dbuild_tools=true -Ddeveloper_mode=true

build:
    meson compile -C {{builddir}}

test:
    meson test -C {{builddir}} --print-errorlogs

format:
    meson compile -C {{builddir}} format

format-check:
    meson compile -C {{builddir}} format-check

tidy:
    meson compile -C {{builddir}} tidy

clang-tidy:
    meson compile -C {{builddir}} clang-tidy

quality:
    meson compile -C {{builddir}} quality

run:
    {{builddir}}/gridphonic

smoke:
    {{builddir}}/gridphonic --smoke

render output="render.wav":
    {{builddir}}/gridphonic-render {{output}}

setup-asan:
    meson setup {{asan_builddir}} -Dbuild_tests=true -Ddeveloper_mode=true -Db_sanitize=address,undefined -Dbuildtype=debug

test-asan:
    meson compile -C {{asan_builddir}}
    meson test -C {{asan_builddir}} --print-errorlogs
