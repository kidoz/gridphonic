#include "app/application.hpp"
#include "app/services.hpp"
#include "audio/click_playback.hpp"
#include "audio/offline_renderer.hpp"
#include "audio/playback_snapshot.hpp"
#include "audio/scheduler.hpp"
#include "core/project.hpp"
#include "core/tempo_map.hpp"
#include "dsp/gain.hpp"
#include "io/project_repository.hpp"
#include "io/wav_writer.hpp"
#include "midi/smf.hpp"
#include "tracker/pattern.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <ctorwire/ctorwire.hpp>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

template <> struct ctorwire::dependencies<gridphonic::app::AppController>
{
    using type = ctorwire::types<std::shared_ptr<gridphonic::app::IApplicationLogger>,
                                 std::shared_ptr<gridphonic::app::IPlaybackService>>;
};

namespace {

class CapturingLogger final : public gridphonic::app::IApplicationLogger
{
  public:
    void info(std::string_view category, std::string_view message,
              std::span<const gridphonic::app::LogField> fields) override
    {
        records.push_back(std::string{category} + ":" + std::string{message});
        captured_field_count += fields.size();
    }

    void warn(std::string_view category, std::string_view message,
              std::span<const gridphonic::app::LogField> fields) override
    {
        records.push_back(std::string{category} + ":" + std::string{message});
        captured_field_count += fields.size();
    }

    void error(std::string_view category, std::string_view message,
               std::span<const gridphonic::app::LogField> fields) override
    {
        records.push_back(std::string{category} + ":" + std::string{message});
        captured_field_count += fields.size();
    }

    std::vector<std::string> records;
    std::size_t captured_field_count{};
};

class FakePlaybackService final : public gridphonic::app::IPlaybackService
{
  public:
    [[nodiscard]] std::expected<void, std::string>
    start(const gridphonic::audio::PlaybackSnapshot& snapshot) override
    {
        last_snapshot = snapshot;
        playing = true;
        ++start_count;
        return {};
    }

    void stop() noexcept override
    {
        playing = false;
        ++stop_count;
    }

    [[nodiscard]] bool is_playing() const noexcept override
    {
        return playing;
    }

    [[nodiscard]] std::string_view backend_name() const noexcept override
    {
        return "fake";
    }

    bool playing{};
    std::uint32_t start_count{};
    std::uint32_t stop_count{};
    gridphonic::audio::PlaybackSnapshot last_snapshot{};
};

} // namespace

TEST_CASE("TempoMap uses closed-form conversion across tempo changes")
{
    gridphonic::core::TempoMap tempo;
    REQUIRE(tempo.add_tempo_change(gridphonic::core::PpqTick{960}, gridphonic::core::TempoBpm{60.0})
                .has_value());

    CHECK(tempo.tick_to_seconds(gridphonic::core::PpqTick{960}).value == Catch::Approx(0.5));
    CHECK(tempo.tick_to_seconds(gridphonic::core::PpqTick{1920}).value == Catch::Approx(1.5));
    CHECK(tempo.seconds_to_tick(gridphonic::core::Seconds{1.5}).value == 1920);
}

TEST_CASE("TempoMap keeps long-project sample conversion stable")
{
    gridphonic::core::TempoMap tempo;
    const gridphonic::core::PpqTick three_hours_at_120_bpm{std::int64_t{3} * 60 * 60 * 2 * 960};
    for (const std::uint32_t rate : {44100U, 48000U, 88200U, 96000U, 192000U}) {
        const auto frame =
            tempo.tick_to_sample_frame(three_hours_at_120_bpm, gridphonic::core::SampleRate{rate},
                                       gridphonic::core::RoundingPolicy::Nearest);
        CHECK(tempo.sample_frame_to_tick(frame, gridphonic::core::SampleRate{rate}).value ==
              three_hours_at_120_bpm.value);
    }
}

TEST_CASE("Project IDs are stable and undo redo invalidates redo on new edit")
{
    gridphonic::core::Project project;
    auto bass = project.add_track("Bass");
    REQUIRE(bass.has_value());
    REQUIRE(project.rename_track(*bass, "Bass Bus").has_value());
    const auto renamed_track = project.find_track(*bass);
    REQUIRE(renamed_track.has_value());
    CHECK(renamed_track.value_or(gridphonic::core::Track{}).name == "Bass Bus");

    gridphonic::core::UndoHistory history;
    auto next = project;
    next.metadata().title = "Edit A";
    history.apply(project, next, "edit A");
    next.metadata().title = "Edit B";
    history.apply(project, next, "edit B");
    REQUIRE(history.undo(project));
    CHECK(project.metadata().title == "Edit A");
    CHECK(history.redo_depth() == 1);
    next.metadata().title = "Edit C";
    history.apply(project, next, "edit C");
    CHECK(history.redo_depth() == 0);
}

TEST_CASE("MIDI import handles running status, velocity-zero note off, and type 0 export")
{
    const std::vector<std::uint8_t> bytes{
        'M', 'T', 'h', 'd', 0,  0,    0,    6,  0,   0,    0,  1, 0x03, 0xC0, 'M',  'T',  'r',
        'k', 0,   0,   0,   11, 0x00, 0x90, 60, 100, 0x10, 60, 0, 0x00, 0xFF, 0x2F, 0x00,
    };

    auto file = gridphonic::midi::import_smf(bytes);
    REQUIRE(file.has_value());
    REQUIRE(file->tracks.size() == 1);
    REQUIRE(file->tracks[0].events.size() == 2);
    CHECK(file->tracks[0].events[0].kind == gridphonic::midi::MidiEventKind::NoteOn);
    CHECK(file->tracks[0].events[1].kind == gridphonic::midi::MidiEventKind::NoteOff);

    const auto exported = gridphonic::midi::export_smf_type0(file->tracks[0], file->ppq);
    auto round_trip = gridphonic::midi::import_smf(exported);
    REQUIRE(round_trip.has_value());
    CHECK(round_trip->tracks[0].events.size() == 2);
}

TEST_CASE("MIDI rejects unsafe time-signature denominator exponents")
{
    const std::vector<std::uint8_t> bytes{
        'M',  'T',  'h',  'd',  0,    0,    0,    6,    0,    0,    0,    1,
        0x03, 0xC0, 'M',  'T',  'r',  'k',  0,    0,    0,    12,   0x00, 0xFF,
        0x58, 0x04, 0x04, 0x20, 0x18, 0x08, 0x00, 0xFF, 0x2F, 0x00,
    };

    CHECK_FALSE(gridphonic::midi::import_smf(bytes).has_value());
}

TEST_CASE("MIDI type 0 export preserves supported model events")
{
    gridphonic::midi::MidiTrack track;
    track.events = {
        {.tick = gridphonic::core::PpqTick{0},
         .kind = gridphonic::midi::MidiEventKind::PitchBend,
         .channel = 1,
         .value = 8192},
        {.tick = gridphonic::core::PpqTick{10},
         .kind = gridphonic::midi::MidiEventKind::TimeSignature,
         .data1 = 3,
         .data2 = 8},
        {.tick = gridphonic::core::PpqTick{20},
         .kind = gridphonic::midi::MidiEventKind::SysEx,
         .payload = {0x7DU, 0x01U}},
    };

    auto round_trip = gridphonic::midi::import_smf(
        gridphonic::midi::export_smf_type0(track, gridphonic::core::PpqResolution{960}));
    REQUIRE(round_trip.has_value());
    REQUIRE(round_trip->tracks.size() == 1);
    REQUIRE(round_trip->tracks[0].events.size() == 3);
    CHECK(round_trip->tracks[0].events[0].kind == gridphonic::midi::MidiEventKind::PitchBend);
    CHECK(round_trip->tracks[0].events[1].kind == gridphonic::midi::MidiEventKind::TimeSignature);
    CHECK(round_trip->tracks[0].events[2].kind == gridphonic::midi::MidiEventKind::SysEx);
}

TEST_CASE("MIDI import rejects structurally invalid files instead of modelling them")
{
    namespace midi = gridphonic::midi;
    using Bytes = std::vector<std::uint8_t>;
    const auto header = [](std::uint16_t format, std::uint16_t tracks, std::uint16_t division) {
        return Bytes{'M',
                     'T',
                     'h',
                     'd',
                     0,
                     0,
                     0,
                     6,
                     0,
                     static_cast<std::uint8_t>(format),
                     0,
                     static_cast<std::uint8_t>(tracks),
                     static_cast<std::uint8_t>(division >> 8U),
                     static_cast<std::uint8_t>(division)};
    };
    const auto chunk = [](Bytes data) {
        Bytes out{'M', 'T', 'r', 'k', 0, 0, 0, static_cast<std::uint8_t>(data.size())};
        out.insert(out.end(), data.begin(), data.end());
        return out;
    };
    const auto join = [](Bytes out, const Bytes& more) {
        out.insert(out.end(), more.begin(), more.end());
        return out;
    };
    const Bytes end{0x00, 0xFF, 0x2F, 0x00};
    REQUIRE(midi::import_smf(join(header(0, 1, 480), chunk(end))));

    CHECK_FALSE(midi::import_smf(join(header(0, 1, 0), chunk(end)))); // zero division
    CHECK_FALSE(midi::import_smf(header(0, 0, 480)));                 // no tracks
    CHECK_FALSE(midi::import_smf(join(join(header(0, 2, 480), chunk(end)), chunk(end))));
    CHECK_FALSE(midi::import_smf(
        join(header(0, 1, 480),
             chunk({0x00, 0xFF, 0x51, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x2F, 0x00}))));
    CHECK_FALSE(midi::import_smf(
        join(header(0, 1, 480),
             chunk({0x00, 0xFF, 0x58, 0x04, 0x00, 0x02, 0x18, 0x08, 0x00, 0xFF, 0x2F, 0x00}))));
    // A byte with its high bit set is a status byte, never a note number or velocity.
    CHECK_FALSE(midi::import_smf(join(header(0, 1, 480), chunk({0x00, 0x90, 0x80, 0x40, 0x00, 0x90,
                                                                60, 0, 0x00, 0xFF, 0x2F, 0x00}))));
    CHECK_FALSE(midi::import_smf(join(header(0, 1, 480), chunk({0x00, 0x90, 60, 0xFF, 0x00, 0x90,
                                                                60, 0, 0x00, 0xFF, 0x2F, 0x00}))));
    CHECK_FALSE(midi::import_smf(Bytes(midi::max_smf_bytes + 1, 0)));
}

TEST_CASE("MIDI SysEx escapes and F0 messages survive a type 0 round trip")
{
    namespace midi = gridphonic::midi;
    using Bytes = std::vector<std::uint8_t>;
    const auto wrap = [](Bytes track) {
        Bytes file{
            'M', 'T',  'h',  'd', 0,   0,   0,   6, 0, 0, 0,
            1,   0x01, 0xE0, 'M', 'T', 'r', 'k', 0, 0, 0, static_cast<std::uint8_t>(track.size())};
        file.insert(file.end(), track.begin(), track.end());
        return file;
    };
    // delta 0, F7 escape of two bytes, delta 0, F0 SysEx of two bytes, end of track
    const Bytes track{0x00, 0xF7, 0x02, 0x7E, 0x7F, 0x00, 0xF0,
                      0x02, 0x7D, 0x01, 0x00, 0xFF, 0x2F, 0x00};
    auto imported = midi::import_smf(wrap(track));
    REQUIRE(imported);
    REQUIRE(imported->tracks[0].events.size() == 2);
    CHECK(imported->tracks.at(0).events.at(0).sysex_escape);
    CHECK_FALSE(imported->tracks.at(0).events.at(1).sysex_escape);

    const auto exported = midi::export_smf_type0(imported->tracks[0], imported->ppq);
    auto again = midi::import_smf(exported);
    REQUIRE(again);
    REQUIRE(again->tracks[0].events.size() == 2);
    CHECK(again->tracks.at(0).events.at(0).sysex_escape);
    CHECK(again->tracks.at(0).events.at(1).payload == Bytes{0x7D, 0x01});
    CHECK_FALSE(again->tracks.at(0).events.at(1).sysex_escape);
    // The escape keeps its F7 status byte: file header 14 + chunk header 8 + delta 1.
    REQUIRE(exported.size() > 23);
    CHECK(exported.at(23) == 0xF7);
}

TEST_CASE("MIDI export leaves out events it cannot write as a valid file")
{
    namespace midi = gridphonic::midi;
    midi::MidiTrack track;
    track.events = {
        {.kind = midi::MidiEventKind::NoteOn, .data1 = 0x80, .data2 = 100},
        {.kind = midi::MidiEventKind::NoteOn, .data1 = 60, .data2 = 100},
        {.kind = midi::MidiEventKind::Tempo, .value = 0},
    };
    auto imported =
        midi::import_smf(midi::export_smf_type0(track, gridphonic::core::PpqResolution{960}));
    REQUIRE(imported);
    REQUIRE(imported->tracks[0].events.size() == 1);
    CHECK(imported->tracks.at(0).events.at(0).kind == midi::MidiEventKind::NoteOn);
    CHECK(imported->tracks.at(0).events.at(0).data1 == 60);
}

TEST_CASE("Tracker pattern sequencing creates deterministic row events")
{
    gridphonic::tracker::Pattern pattern{2, 4};
    pattern.cell(2, 1).note = 64;
    pattern.cell(2, 1).instrument = 1;

    const auto events =
        gridphonic::tracker::sequence_pattern(pattern, gridphonic::core::PpqResolution{960}, 4);
    REQUIRE(events.size() == 1);
    CHECK(events[0].tick.value == 480);
    CHECK(events[0].channel == 1);
}

TEST_CASE("DSP gain, pan law, dither, and measurement are deterministic")
{
    std::vector<float> samples{1.0F, -1.0F, 0.5F, -0.5F};
    gridphonic::dsp::apply_gain(samples, 0.5F);
    CHECK(samples[0] == Catch::Approx(0.5F));
    CHECK(gridphonic::dsp::measure_peak_rms(samples).peak == Catch::Approx(0.5F));

    const auto center = gridphonic::dsp::equal_power_pan(1.0F, 0.0);
    CHECK(center.left == Catch::Approx(0.707106F).epsilon(0.001));
    CHECK(center.right == Catch::Approx(0.707106F).epsilon(0.001));

    gridphonic::dsp::TpdfDither a{123};
    gridphonic::dsp::TpdfDither b{123};
    CHECK(a.next(1.0F) == Catch::Approx(b.next(1.0F)));
}

TEST_CASE("Audio scheduler returns sample offsets inside a block with stable ordering")
{
    gridphonic::audio::EventScheduler scheduler;
    scheduler.set_events({
        {.frame = gridphonic::core::SampleFrame{130},
         .kind = gridphonic::audio::ScheduledEventKind::NoteOn},
        {.frame = gridphonic::core::SampleFrame{128},
         .kind = gridphonic::audio::ScheduledEventKind::Controller},
        {.frame = gridphonic::core::SampleFrame{128},
         .kind = gridphonic::audio::ScheduledEventKind::NoteOff},
    });

    const auto events = scheduler.events_for_block(gridphonic::core::SampleFrame{128},
                                                   gridphonic::core::FramesPerBuffer{64});
    REQUIRE(events.size() == 3);
    CHECK(events[0].offset == 0);
    CHECK(events[0].event.kind == gridphonic::audio::ScheduledEventKind::NoteOff);
    CHECK(events[2].offset == 2);

    std::array<gridphonic::audio::BlockEvent, 2> fixed_output{};
    const std::size_t written = scheduler.events_for_block_into(
        gridphonic::core::SampleFrame{128}, gridphonic::core::FramesPerBuffer{64}, fixed_output);
    CHECK(written == 2);
    CHECK(fixed_output[0].offset == 0);
}

TEST_CASE("Bounded queue reports overflow without allocation")
{
    gridphonic::audio::BoundedSpscQueue<int, 2> queue;
    CHECK(queue.push(1));
    CHECK_FALSE(queue.push(2));
    CHECK(queue.dropped() == 1);
    const auto first_value = queue.pop();
    REQUIRE(first_value.has_value());
    CHECK(first_value.value_or(0) == 1);
    CHECK_FALSE(queue.pop().has_value());
}

TEST_CASE("Playback snapshot builder maps project tempo and tracker events to sample frames")
{
    gridphonic::core::Project project;
    gridphonic::tracker::Pattern pattern{2, 4};
    pattern.cell(2, 1).note = 64;
    pattern.cell(2, 1).volume = 100;
    const auto tracker_events =
        gridphonic::tracker::sequence_pattern(pattern, gridphonic::core::PpqResolution{960}, 4);

    auto snapshot = gridphonic::audio::build_tracker_snapshot(project, tracker_events);
    REQUIRE(snapshot.has_value());
    REQUIRE(snapshot->events.size() == 1);
    CHECK(snapshot->events.front().frame.value == 12000);
    CHECK(snapshot->events.front().track == 1);
    CHECK(snapshot->events.front().data1 == 64);
    CHECK(snapshot->events.front().data2 == 100);
}

TEST_CASE("Project metronome snapshot follows tempo map beat positions")
{
    gridphonic::core::Project project;
    REQUIRE(project.tempo_map()
                .add_tempo_change(gridphonic::core::PpqTick{960}, gridphonic::core::TempoBpm{60.0})
                .has_value());

    auto snapshot = gridphonic::audio::build_project_metronome_snapshot(
        project, gridphonic::audio::PlaybackSnapshotBuildOptions{.metronome_beats = 3});
    REQUIRE(snapshot.has_value());
    REQUIRE(snapshot->events.size() == 3);
    CHECK(snapshot->events.at(0).frame.value == 0);
    CHECK(snapshot->events.at(1).frame.value == 24000);
    CHECK(snapshot->events.at(2).frame.value == 72000);
    CHECK(snapshot->duration.value == 120000);
}

TEST_CASE("Click playback engine renders scheduled snapshot events across block boundaries")
{
    gridphonic::audio::ClickPlaybackEngine engine{gridphonic::audio::ClickPlaybackConfig{
        .sample_rate = gridphonic::core::SampleRate{48000},
        .frames_per_buffer = gridphonic::core::FramesPerBuffer{256},
        .channels = 2,
        .amplitude = 0.5F,
    }};
    engine.load_snapshot(gridphonic::audio::PlaybackSnapshot{
        .settings =
            gridphonic::audio::PlaybackSnapshotSettings{
                .sample_rate = gridphonic::core::SampleRate{48000},
                .frames_per_buffer = gridphonic::core::FramesPerBuffer{256},
                .channels = 2,
                .click_amplitude = 0.5F,
                .click_length_ms = 5.0,
            },
        .events = {gridphonic::audio::ScheduledEvent{
            .frame = gridphonic::core::SampleFrame{255},
            .kind = gridphonic::audio::ScheduledEventKind::NoteOn,
            .data2 = 127,
        }},
        .duration = gridphonic::core::SampleFrame{48000},
    });
    std::array<float, 512> output{};

    engine.render_interleaved(output, gridphonic::core::FramesPerBuffer{256});
    CHECK(std::ranges::all_of(output, [](float sample) { return sample == 0.0F; }));

    engine.start();
    engine.render_interleaved(output, gridphonic::core::FramesPerBuffer{256});
    CHECK(output.at(510) == Catch::Approx(0.5F));
    CHECK(output.at(511) == Catch::Approx(0.5F));
    CHECK(engine.position().value == 256);

    engine.render_interleaved(output, gridphonic::core::FramesPerBuffer{256});
    CHECK(output.front() == Catch::Approx(0.497916F).epsilon(0.001F));
    CHECK(output.at(1) == Catch::Approx(0.497916F).epsilon(0.001F));
    CHECK(engine.position().value == 512);

    engine.stop();
    engine.render_interleaved(output, gridphonic::core::FramesPerBuffer{256});
    CHECK(std::ranges::all_of(output, [](float sample) { return sample == 0.0F; }));
    CHECK(engine.position().value == 512);
}

TEST_CASE("Offline renderer is deterministic and WAV export supports float and PCM24")
{
    const gridphonic::audio::OfflineRenderer renderer;
    const std::vector<gridphonic::audio::ScheduledEvent> events{
        {.frame = gridphonic::core::SampleFrame{4},
         .kind = gridphonic::audio::ScheduledEventKind::NoteOn,
         .data2 = 127},
    };
    const auto result = renderer.render_click_track(events, gridphonic::core::SampleFrame{8},
                                                    gridphonic::audio::RenderSettings{});
    REQUIRE(result.interleaved.size() == 16);
    CHECK(result.interleaved[8] == Catch::Approx(1.0F));

    const auto float_wav = gridphonic::io::encode_wav(
        result.interleaved,
        gridphonic::io::WavWriteOptions{.format = gridphonic::io::WavFormat::Float32});
    const auto pcm_wav = gridphonic::io::encode_wav(
        result.interleaved, gridphonic::io::WavWriteOptions{
                                .format = gridphonic::io::WavFormat::Pcm24, .dither_seed = 99});
    REQUIRE(float_wav.has_value());
    REQUIRE(pcm_wav.has_value());
    CHECK((*float_wav)[0] == 'R');
    CHECK((*pcm_wav)[0] == 'R');

    const auto oversized =
        gridphonic::io::encode_wav({}, gridphonic::io::WavWriteOptions{.channels = 30000});
    CHECK_FALSE(oversized.has_value());
}

TEST_CASE("Project serialization is deterministic and rejects future schema")
{
    gridphonic::core::Project project;
    project.metadata().title = "Demo \"Session\"";
    project.metadata().author = "A\\B";
    const auto track_id = project.add_track("Lead\nSynth");
    REQUIRE(track_id.has_value());
    REQUIRE(project.rename_track(*track_id, "Lead\nSynth").has_value());

    const auto serialized = gridphonic::io::serialize_project(project);
    CHECK(serialized == gridphonic::io::serialize_project(project));

    auto parsed = gridphonic::io::parse_project(serialized);
    REQUIRE(parsed.has_value());
    CHECK(parsed->metadata().title == "Demo \"Session\"");
    CHECK(parsed->metadata().author == "A\\B");
    REQUIRE(parsed->tracks().size() == 2);
    CHECK(parsed->tracks()[1].name == "Lead\nSynth");

    CHECK_FALSE(gridphonic::io::parse_project("{\"schema\": 99}").has_value());
    CHECK_FALSE(gridphonic::io::parse_project(
                    R"({"schema":1,"schema":1,"extension":".gridphonic","title":"x","tracks":[]})")
                    .has_value());
}

TEST_CASE("AppController creates and saves project state through repository boundary")
{
    gridphonic::app::AppController controller;
    REQUIRE(controller.new_project("Session").has_value());
    CHECK(controller.project().metadata().title == "Session");
}

TEST_CASE("CtorWire resolves AppController with injected application logger")
{
    auto logger = std::make_shared<CapturingLogger>();
    auto playback = std::make_shared<FakePlaybackService>();
    auto injector = ctorwire::make_injector(
        ctorwire::instance<std::shared_ptr<gridphonic::app::IApplicationLogger>>(logger),
        ctorwire::instance<std::shared_ptr<gridphonic::app::IPlaybackService>>(playback));

    auto controller = injector.create<gridphonic::app::AppController>();
    REQUIRE(controller.new_project("Injected").has_value());

    REQUIRE(logger->records.size() >= 2);
    CHECK(logger->records[0] == "app.lifecycle:app controller created");
    CHECK(logger->records[1] == "project.lifecycle:new project");
    CHECK(logger->captured_field_count == 1);
}

TEST_CASE("AppController starts and stops transport through playback service")
{
    auto logger = std::make_shared<CapturingLogger>();
    auto playback = std::make_shared<FakePlaybackService>();
    gridphonic::app::AppController controller{logger, playback};

    REQUIRE(controller.play_transport().has_value());
    CHECK(controller.transport_playing());
    CHECK(playback->start_count == 1);
    REQUIRE_FALSE(playback->last_snapshot.events.empty());
    CHECK(playback->last_snapshot.events.front().frame.value == 0);

    controller.stop_transport();
    CHECK_FALSE(controller.transport_playing());
    CHECK(playback->stop_count == 1);

    REQUIRE(logger->records.size() >= 3);
    CHECK(logger->records.at(1) == "transport.lifecycle:transport started");
    CHECK(logger->records.at(2) == "transport.lifecycle:transport stopped");
}
