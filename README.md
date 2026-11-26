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
- Project-backed tracker note editing, pattern creation/repetition/order changes, tempo editing,
  bounded undo/redo and New/Open/Save/Save As with unsaved-change handling.
- CtorWire composition proof and LogSpine-backed app logging.
- FormatX strict schema 2 serialization for tracks, tempo/time signatures, patterns and order,
  with migration from schema 1.
- SMF import/export, tracker sequencing, WAV float/PCM24 export, deterministic scheduler, and
  offline render proof tests.
- Snapshot-backed CoreAudio metronome proof on macOS, reached from the NodalKit Play/Stop controls
  through the application playback service boundary.
- Meson targets for format, clang-tidy, tests, and quality gates.

Not complete yet:

- Full tracker and piano-roll editing workflows.
- Production tracker/MIDI real-time playback, callback allocation instrumentation, and backend
  configuration.
- Instrument/assets, MIDI clips and remaining musical project schema.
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

## First Tracker Editing Workflow

Click **+ Pattern**, focus the grid and press **Enter** to arm note entry. The keys
`Z S X D C V G B H N J M` enter a chromatic octave; `[` / `]` change octave. Use `1` for
note-off, `2` for cut, and Delete/Backspace to clear while entry is armed. Arrows and
Home/End/Page Up/Page Down navigate. Escape disarms entry. Entries advance one row.

**Repeat** shares the selected pattern; **Up/Down/Remove** edit its order occurrences.
Undo/Redo restores edits. Space starts and stops the metronome. Use Ctrl/Cmd+S (or Save As) and
enter a full `.gridphonic` path;
Ctrl/Cmd+O opens it again. New/Open/window close prompt for unsaved changes. File operations
run in the background and temporarily block musical edits. The current history retains
16 states. Instrument/effect-column editing and piano-roll editing are not implemented yet.

**Play is still a metronome proof; entered notes do not yet drive instruments.**
`gridphonic-render` still produces a click example rather than rendering a saved song.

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
src/core       Musical time, project-owned patterns/order/tracks, bounded undo history
src/midi       SMF import/export and MIDI event model
src/tracker    Pattern type aliases and row-event extraction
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
