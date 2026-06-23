# Gridphonic

![Status](https://img.shields.io/badge/status-foundation%20slice-yellow)
![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C)
![Meson](https://img.shields.io/badge/build-Meson-00bcd4)
![Version](https://img.shields.io/badge/version-0.1.0-blue)
![NodalKit](https://img.shields.io/badge/UI-NodalKit-6f42c1)
![Catch2](https://img.shields.io/badge/tests-Catch2%20v3-2ea44f)
![FormatX](https://img.shields.io/badge/JSON-FormatX-0a7f5a)

Gridphonic is a sample-accurate tracker and MIDI workstation written in C++23.

The repository currently contains a foundation implementation slice: module libraries for musical
time, MIDI, tracker sequencing, DSP, audio scheduling/rendering, project/WAV I/O, application
boundaries, a first macOS click-playback path, a NodalKit desktop shell, command-line entry
points, and Catch2 tests.

## Current Scope

Implemented foundations:

- C++23/Meson project split into `core`, `midi`, `tracker`, `dsp`, `audio`, `io`, `app`,
  `frontend`, and `platform` boundaries.
- NodalKit desktop shell smoke path.
- CtorWire composition proof and LogSpine-backed app logging.
- FormatX strict JSON serialization for `.gridphonic` project files.
- SMF import/export, tracker sequencing, WAV float/PCM24 export, deterministic scheduler, and
  offline render proof tests.
- Snapshot-backed CoreAudio metronome proof on macOS, reached from the NodalKit Play/Stop controls
  through the application playback service boundary.
- Meson targets for format, clang-tidy, tests, and quality gates.

Not complete yet:

- Full tracker and piano-roll editing workflows.
- Production tracker/MIDI real-time playback, callback allocation instrumentation, and backend
  configuration.
- Full `.gridphonic` musical schema and migrations.
- Synth/sampler/resampler/true-peak implementation and measurements.
- TSan verification.

## Requirements

- C++23 compiler.
- Meson `>= 1.11`.
- Ninja.
- Python 3.
- `just` for shortcut commands.
- `clang-format` and `clang-tidy` for quality targets.

Dependencies are consumed through Meson wraps: NodalKit, LogSpine, CtorWire, FormatX, and Catch2 v3.

## Quick Start

```sh
just setup
just build
just test
```

Run the desktop smoke path:

```sh
just smoke
```

Run the desktop app:

```sh
just run
```

Render a WAV proof file:

```sh
just render render.wav
```

## Quality Gates

```sh
just format-check
just tidy
just quality
```

Direct Meson commands remain supported:

```sh
meson setup build -Dbuild_app=true -Dbuild_tests=true -Dbuild_tools=true -Ddeveloper_mode=true
meson compile -C build
meson test -C build --print-errorlogs
meson compile -C build quality
```

Sanitizer workflow:

```sh
just setup-asan
just test-asan
```

## Project Layout

```text
src/core       Musical time, project model, tracks, undo history
src/midi       SMF import/export and MIDI event model
src/tracker    Pattern cells, row operations, order sequencing
src/dsp        Gain, pan, dither, measurement helpers
src/audio      Scheduler, playback snapshots, bounded queues, click playback, offline render proof
src/io         .gridphonic JSON and WAV I/O
src/app        Controllers, service boundaries, logging adapter
src/frontend   NodalKit UI shell
src/platform   Host adapters, clock, and CoreAudio metronome proof
tests/         Catch2 test suite
tools/         Formatting, clang-tidy, and render helpers
```

## License

Released under the [MIT License](LICENSE).
