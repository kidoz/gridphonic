#include "app/application.hpp"
#include "core/project.hpp"
#include "io/project_repository.hpp"
#include "io/wav_writer.hpp"
#include "tracker/pattern.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
class TemporaryDirectory
{
  public:
    TemporaryDirectory()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 100; ++attempt) {
            path_ =
                std::filesystem::temp_directory_path() /
                ("gridphonic-edit-test-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(path_)) {
                return;
            }
        }
        throw std::runtime_error{"cannot create test directory"};
    }
    ~TemporaryDirectory()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    [[nodiscard]] std::filesystem::path file(std::string_view name) const
    {
        return path_ / name;
    }

  private:
    std::filesystem::path path_;
};

std::string replace_once(std::string text, std::string_view before, std::string_view after)
{
    const auto at = text.find(before);
    REQUIRE(at != std::string::npos);
    text.replace(at, before.size(), after);
    return text;
}
} // namespace

TEST_CASE("Tracker edits undo redo and survive reopening with shared pattern references")
{
    using namespace gridphonic;
    TemporaryDirectory directory;
    app::AppController controller;
    auto pattern = controller.create_pattern("Verse");
    REQUIRE(pattern);
    REQUIRE(controller.edit_cell(*pattern, 0, 0, core::PatternCell{.note = 60, .volume = 100}));
    REQUIRE(controller.edit_cell(*pattern, 4, 0,
                                 core::PatternCell{.note_action = core::NoteAction::Off}));
    REQUIRE(controller.set_order({*pattern, *pattern}));
    REQUIRE(controller.set_tempo(core::TempoBpm{123.5}));
    CHECK(controller.project().tempo_map().tempo_changes().front().bpm.value == 123.5);
    const auto saved = io::serialize_project(controller.project());
    REQUIRE(controller.save_as(directory.file("song.gridphonic")));
    CHECK_FALSE(controller.dirty());
    REQUIRE(controller.edit_cell(*pattern, 0, 0, core::PatternCell{.note = 67}));
    CHECK(controller.dirty());
    REQUIRE(controller.undo());
    CHECK_FALSE(controller.dirty());
    CHECK(io::serialize_project(controller.project()) == saved);
    REQUIRE(controller.redo());
    CHECK(controller.project().find_pattern(*pattern)->data.cell(0, 0).note == 67);
    REQUIRE(controller.undo());
    REQUIRE(controller.new_project("Other"));
    REQUIRE(controller.open(directory.file("song.gridphonic")));
    CHECK(io::serialize_project(controller.project()) == saved);
    CHECK(controller.project().order() == std::vector<core::EntityId>{*pattern, *pattern});
    CHECK_FALSE(controller.dirty());
    CHECK_FALSE(controller.can_undo());
    auto second = controller.create_pattern("Chorus");
    REQUIRE(second);
    CHECK(*second != *pattern);
}

TEST_CASE("Failed edits loads and saves preserve the session and redo history")
{
    using namespace gridphonic;
    TemporaryDirectory directory;
    app::AppController controller;
    auto id = controller.create_pattern("Pattern");
    REQUIRE(id);
    REQUIRE(controller.save_as(directory.file("song.gridphonic")));
    REQUIRE(controller.edit_cell(*id, 0, 0, core::PatternCell{.note = 60}));
    REQUIRE(controller.undo());
    const auto before = io::serialize_project(controller.project());
    const auto revision = controller.revision();
    CHECK_FALSE(controller.edit_cell(*id, 0, 1, {}));
    CHECK_FALSE(controller.set_order({core::EntityId{999}}));
    CHECK_FALSE(controller.set_tempo(core::TempoBpm{0.5}));
    CHECK_FALSE(controller.open(directory.file("missing.gridphonic")));
    CHECK_FALSE(controller.save_as(directory.file("absent") / "fail.gridphonic"));
    CHECK(controller.revision() == revision);
    CHECK(controller.can_redo());
    CHECK_FALSE(controller.dirty());
    CHECK(controller.project_path() == directory.file("song.gridphonic"));
    CHECK(io::serialize_project(controller.project()) == before);
    REQUIRE(controller.redo());
    REQUIRE(controller.undo());
    REQUIRE(controller.edit_cell(*id, 1, 0, core::PatternCell{.note = 62}));
    CHECK_FALSE(controller.can_redo());
    controller.accept_save(directory.file("stale.gridphonic"), revision);
    CHECK(controller.dirty());
    CHECK(controller.project_path() == directory.file("song.gridphonic"));
}

TEST_CASE("Schema two preserves all current musical fields and migrates schema one")
{
    using namespace gridphonic;
    const auto old = io::parse_project(
        R"({"schema":1,"extension":".gridphonic","title":"Old","tracks":[{"id":7,"name":"Lead"}]})");
    REQUIRE(old);
    CHECK(old->patterns().empty());
    CHECK(old->order().empty());
    CHECK(old->tempo_map().tempo_changes().front().bpm.value == 120.0);
    core::Project project = *old;
    REQUIRE(project.add_track("Bass"));
    project.tempo_map() = core::TempoMap{core::PpqResolution{1000}};
    REQUIRE(project.tempo_map().add_tempo_change(core::PpqTick{1234}, core::TempoBpm{137.25}));
    REQUIRE(project.tempo_map().add_time_signature_change(core::PpqTick{2000},
                                                          core::TimeSignature{7, 8}));
    auto id = project.create_pattern("Verse \"α\"", 256);
    REQUIRE(id);
    REQUIRE(project.set_cell(*id, 255, 1,
                             core::PatternCell{.note = 127,
                                               .instrument = 300,
                                               .volume = 0,
                                               .pan = -127,
                                               .effect = core::EffectKind::Vibrato,
                                               .effect_value = 255}));
    REQUIRE(project.set_cell(*id, 1, 0, core::PatternCell{.note_action = core::NoteAction::Cut}));
    REQUIRE(project.set_cell(*id, 2, 0, core::PatternCell{.note_action = core::NoteAction::Off}));
    REQUIRE(project.set_order({*id, *id}));
    auto text = io::serialize_project(project);
    auto loaded = io::parse_project(text);
    REQUIRE(loaded);
    CHECK(io::serialize_project(*loaded) == text);
    CHECK(loaded->find_pattern(*id)->data.cell(255, 1) ==
          project.find_pattern(*id)->data.cell(255, 1));
    CHECK(loaded->find_pattern(*id)->channel_tracks[0].value == 7);
    CHECK(loaded->tempo_map().ppq().value == 1000);
    CHECK(loaded->tempo_map().time_signature_changes().back().signature.denominator == 8);
}

TEST_CASE("Schema two rejects malformed cells references timing and oversized input")
{
    using namespace gridphonic;
    core::Project project;
    auto id = project.create_pattern("Pattern");
    REQUIRE(id);
    REQUIRE(project.set_cell(*id, 0, 0, core::PatternCell{.note = 60}));
    const auto text = io::serialize_project(project);
    for (const auto& [before, after] : std::vector<std::pair<std::string, std::string>>{
             {"\"schema\": 2", "\"schema\": 3"},
             {"\"ppq\": 960", "\"ppq\": 0"},
             {"\"rows_per_beat\": 4", "\"rows_per_beat\": 0"},
             {"\"rows\": 16", "\"rows\": 257"},
             {"\"note\": 60", "\"note\": 128"},
             {"\"row\": 0", "\"row\": 16"},
             {"\"channel\": 0", "\"channel\": 1"},
             {"\"note_action\": 0", "\"note_action\": 1"},
             {"\"bpm\": 120", "\"bpm\": 0.1"},
             {"\"denominator\": 4", "\"denominator\": 3"}}) {
        INFO(before);
        CHECK_FALSE(io::parse_project(replace_once(text, before, after)));
    }
    CHECK_FALSE(io::parse_project(std::string(16 * 1024 * 1024 + 1, ' ')));
    auto bad_patterns = project.patterns();
    bad_patterns[0].channel_tracks[0] = core::EntityId{999};
    CHECK_FALSE(project.replace_song(bad_patterns, {*id}, 4));
    bad_patterns = project.patterns();
    bad_patterns.push_back(bad_patterns.front());
    CHECK_FALSE(project.replace_song(bad_patterns, {*id}, 4));
    CHECK(io::serialize_project(project) == text);
    CHECK_FALSE(project.replace_tracks({core::Track{
        .id = core::EntityId{std::numeric_limits<std::uint64_t>::max()}, .name = "Bad"}}));
}

TEST_CASE("Saving replaces existing files without clobbering unrelated temporary files")
{
    using namespace gridphonic;
    TemporaryDirectory directory;
    const auto path = directory.file("song.gridphonic");
    const auto unrelated = directory.file("song.gridphonic.tmp");
    {
        std::ofstream file(unrelated);
        file << "keep";
    }
    core::Project project;
    REQUIRE(io::save_project(path, project));
    project.metadata().title = "Updated";
    REQUIRE(io::save_project(path, project));
    auto loaded = io::load_project(path);
    REQUIRE(loaded);
    CHECK(loaded->metadata().title == "Updated");
    {
        std::ifstream file(unrelated);
        std::string text;
        file >> text;
        CHECK(text == "keep");
    }
    const auto blocked = directory.file("directory.gridphonic");
    REQUIRE(std::filesystem::create_directory(blocked));
    {
        std::ofstream file(blocked / "keep");
        file << "keep";
    }
    CHECK_FALSE(io::save_project(blocked, project));
    CHECK(std::filesystem::exists(blocked / "keep"));
    CHECK_FALSE(io::load_project(blocked));
    for (const auto& entry : std::filesystem::directory_iterator(path.parent_path())) {
        CHECK(entry.path().filename().string().find(".tmp-") == std::string::npos);
    }
}

TEST_CASE("Pattern boundaries and rational row timing do not alias or accumulate truncation")
{
    using namespace gridphonic;
    core::Pattern pattern{2, 4};
    CHECK_THROWS_AS(pattern.cell(0, 2), std::out_of_range);
    CHECK_THROWS_AS(pattern.delete_row(4), std::out_of_range);
    CHECK_THROWS_AS(pattern.insert_row(5), std::out_of_range);
    CHECK_THROWS_AS((core::Pattern{33, 4}), std::invalid_argument);
    pattern.cell(3, 1).note = 60;
    const auto events = tracker::sequence_pattern(pattern, core::PpqResolution{1000}, 3);
    REQUIRE(events.size() == 1);
    CHECK(events.front().tick.value == 1000);
    CHECK_THROWS_AS(tracker::sequence_pattern(pattern, core::PpqResolution{960}, 0),
                    std::invalid_argument);
    pattern.insert_row(4);
    CHECK(pattern.rows() == 5);
    pattern.delete_row(4);
    CHECK(pattern.cell(3, 1).note == 60);
}

TEST_CASE("Undo retention is bounded and no-op edits do not dirty a saved project")
{
    using namespace gridphonic;
    app::AppController controller;
    auto id = controller.create_pattern("Pattern");
    REQUIRE(id);
    controller.accept_save("song.gridphonic", controller.revision());
    REQUIRE(controller.edit_cell(*id, 0, 0, {}));
    REQUIRE(controller.set_order({*id}));
    REQUIRE(controller.set_tempo(core::TempoBpm{120.0}));
    CHECK_FALSE(controller.dirty());
    for (std::uint8_t note = 0; note < 30; ++note) {
        REQUIRE(controller.edit_cell(*id, 0, 0, core::PatternCell{.note = note}));
    }
    int undos = 0;
    while (controller.undo()) {
        ++undos;
    }
    CHECK(undos == 16);
    int redos = 0;
    while (controller.redo()) {
        ++redos;
    }
    CHECK(redos == 16);
    CHECK(controller.project().find_pattern(*id)->data.cell(0, 0).note == 29);
}

TEST_CASE("Replacing tempo and signature at an existing tick keeps the newest value")
{
    using namespace gridphonic;
    core::TempoMap tempo;
    REQUIRE(tempo.add_tempo_change(core::PpqTick{0}, core::TempoBpm{125.0}));
    REQUIRE(tempo.add_time_signature_change(core::PpqTick{0}, core::TimeSignature{3, 8}));
    CHECK(tempo.tempo_changes().size() == 1);
    CHECK(tempo.time_signature_changes().size() == 1);
    CHECK(tempo.time_signature_changes().front().signature.numerator == 3);
    CHECK(tempo.time_signature_changes().front().signature.denominator == 8);
    CHECK(tempo.tick_to_sample_frame(core::PpqTick{960}, core::SampleRate{48000}).value == 23040);
}

TEST_CASE("Project parser rejects duplicate cells and dangling order and channel IDs")
{
    using namespace gridphonic;
    const std::string prefix =
        R"({"schema":2,"extension":".gridphonic","title":"x","tracks":[{"id":1,"name":"Track"}],"ppq":960,"rows_per_beat":4,"tempo":[{"tick":0,"bpm":120}],"time_signatures":[{"tick":0,"numerator":4,"denominator":4}],)";
    CHECK_FALSE(io::parse_project(prefix + R"("patterns":[],"order":[99]})"));
    CHECK_FALSE(io::parse_project(
        prefix +
        R"("patterns":[{"id":1,"name":"x","rows":16,"channel_tracks":[99],"cells":[]}],"order":[1]})"));
    const std::string cell =
        R"({"row":0,"channel":0,"note_action":0,"note":60,"effect":0,"effect_value":0})";
    std::string duplicate = prefix;
    duplicate += R"("patterns":[{"id":1,"name":"x","rows":16,"channel_tracks":[1],"cells":[)";
    duplicate += cell;
    duplicate += ',';
    duplicate += cell;
    duplicate += R"(]}],"order":[1]})";
    CHECK_FALSE(io::parse_project(duplicate));
}

TEST_CASE("Saving follows symlinks and keeps the permission bits of the replaced file")
{
    using namespace gridphonic;
    TemporaryDirectory directory;
    const auto real = directory.file("real.gridphonic");
    const auto link = directory.file("link.gridphonic");
    {
        std::ofstream file(real);
        file << "original";
    }
    const auto private_bits =
        std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
    std::filesystem::permissions(real, private_bits);
    std::error_code error;
    std::filesystem::create_symlink(real.filename(), link, error);
    REQUIRE_FALSE(error);

    core::Project project;
    project.metadata().title = "Saved through the link";
    REQUIRE(io::save_project(link, project));

    CHECK(std::filesystem::is_symlink(std::filesystem::symlink_status(link)));
    auto loaded = io::load_project(real);
    REQUIRE(loaded);
    CHECK(loaded->metadata().title == "Saved through the link");
    const std::filesystem::perms mode_bits = std::filesystem::perms::owner_all |
                                             std::filesystem::perms::group_all |
                                             std::filesystem::perms::others_all;
    CHECK((std::filesystem::status(real).permissions() & mode_bits) == private_bits);
    for (const auto& entry : std::filesystem::directory_iterator(real.parent_path())) {
        CHECK(entry.path().filename().string().find(".tmp-") == std::string::npos);
    }
}

TEST_CASE("WAV writing replaces its target and never touches other temporary files")
{
    using namespace gridphonic;
    TemporaryDirectory directory;
    const auto target = directory.file("render.wav");
    const auto unrelated = directory.file("render.wav.tmp");
    {
        std::ofstream file(unrelated);
        file << "keep";
    }
    const std::array<float, 8> samples{0.0F, 0.5F, 1.0F, -1.0F, 0.25F, -0.25F, 0.0F, 0.0F};
    const io::WavWriteOptions options{.format = io::WavFormat::Pcm24};
    REQUIRE(io::write_wav_file(target, samples, options));
    {
        std::ifstream file(target, std::ios::binary);
        std::string marker(4, '\0');
        file.read(marker.data(), static_cast<std::streamsize>(marker.size()));
        CHECK(marker == "RIFF");
    }
    {
        std::ifstream file(unrelated);
        std::string kept;
        file >> kept;
        CHECK(kept == "keep");
    }
    const auto blocked = directory.file("blocked.wav");
    REQUIRE(std::filesystem::create_directory(blocked));
    CHECK_FALSE(io::write_wav_file(blocked, samples, options));
    for (const auto& entry : std::filesystem::directory_iterator(target.parent_path())) {
        CHECK(entry.path().filename().string().find(".tmp-") == std::string::npos);
    }
}

TEST_CASE("Project parser bounds object members and total values before checking duplicates")
{
    using namespace gridphonic;
    core::Project project;
    auto pattern = project.create_pattern("Pattern");
    REQUIRE(pattern);
    const auto text = io::serialize_project(project);
    const auto with_probe = [&text](std::size_t count) {
        std::string members;
        for (std::size_t index = 0; index < count; ++index) {
            if (index != 0) {
                members += ',';
            }
            members += "\"member" + std::to_string(index) + "\":0";
        }
        return replace_once(text, R"("schema": 2)", "\"probe\": {" + members + R"(}, "schema": 2)");
    };
    CHECK(io::parse_project(with_probe(64)));
    CHECK_FALSE(io::parse_project(with_probe(65)));
    // Before the bound existed this document was accepted after a quadratic scan.
    CHECK_FALSE(io::parse_project(with_probe(200000)));

    std::string values = "\"probe\": [";
    for (std::size_t index = 0; index < 2000001; ++index) {
        values += "0,";
    }
    values += R"(0], "schema": 2)";
    const auto rejected = io::parse_project(replace_once(text, R"("schema": 2)", values));
    REQUIRE_FALSE(rejected);
    CHECK(rejected.error().find("more than 2000000 JSON values") != std::string::npos);
}
