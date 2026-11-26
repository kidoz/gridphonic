#include "io/project_repository.hpp"

#include "io/temporary_file.hpp"

#include <array>
#include <cmath>
#include <filesystem>
#include <formatx/json.hpp>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <string_view>
#include <system_error>
#include <vector>

namespace gridphonic::io {
namespace {

namespace json = formatx::json;

[[nodiscard]] json::value make_string(std::string_view value)
{
    return json::value{formatx::string{value}};
}

[[nodiscard]] json::value make_track(const core::Track& track)
{
    json::object object;
    object.members.emplace_back("id", json::value{track.id.value});
    object.members.emplace_back("name", make_string(track.name));
    object.members.emplace_back("muted", json::value{track.muted});
    object.members.emplace_back("solo", json::value{track.solo});
    object.members.emplace_back("gain_db", json::value{track.gain_db == 0.0 ? 0.0 : track.gain_db});
    object.members.emplace_back("pan", json::value{track.pan == 0.0 ? 0.0 : track.pan});
    return json::value{object};
}

[[nodiscard]] std::expected<std::uint64_t, std::string> unsigned_integer(const json::value& value,
                                                                         std::string_view field)
{
    if (const auto* parsed = value.as_unsigned_integer()) {
        return *parsed;
    }
    if (const auto* parsed = value.as_integer(); parsed != nullptr && *parsed >= 0) {
        return static_cast<std::uint64_t>(*parsed);
    }
    return std::unexpected{std::string{field} + " must be an unsigned integer"};
}

[[nodiscard]] std::expected<double, std::string> number(const json::value& value,
                                                        std::string_view field)
{
    const auto parsed = value.as_number();
    if (!parsed || !std::isfinite(*parsed)) {
        return std::unexpected{std::string{field} + " must be a finite number"};
    }
    return *parsed;
}

[[nodiscard]] std::expected<std::string, std::string> string(const json::value& value,
                                                             std::string_view field)
{
    const auto* parsed = value.as_string();
    if (parsed == nullptr) {
        return std::unexpected{std::string{field} + " must be a string"};
    }
    return std::string{*parsed};
}

[[nodiscard]] std::expected<bool, std::string> boolean(const json::value& value,
                                                       std::string_view field)
{
    const auto* parsed = value.as_bool();
    if (parsed == nullptr) {
        return std::unexpected{std::string{field} + " must be a boolean"};
    }
    return *parsed;
}

[[nodiscard]] std::expected<const json::object*, std::string> object(const json::value& value,
                                                                     std::string_view field)
{
    const auto* parsed = value.as_object();
    if (parsed == nullptr) {
        return std::unexpected{std::string{field} + " must be an object"};
    }
    return parsed;
}

[[nodiscard]] std::expected<const json::array*, std::string> array(const json::value& value,
                                                                   std::string_view field)
{
    const auto* parsed = value.as_array();
    if (parsed == nullptr) {
        return std::unexpected{std::string{field} + " must be an array"};
    }
    return parsed;
}

[[nodiscard]] std::expected<const json::value*, std::string> required(const json::object& object,
                                                                      std::string_view field)
{
    const json::value* value = object.find(field);
    if (value == nullptr) {
        return std::unexpected{"missing required project field: " + std::string{field}};
    }
    return value;
}

[[nodiscard]] std::expected<core::Track, std::string> parse_track(const json::value& value)
{
    auto track_object = object(value, "track");
    if (!track_object) {
        return std::unexpected{track_object.error()};
    }

    auto id_value = required(**track_object, "id");
    auto name_value = required(**track_object, "name");
    if (!id_value || !name_value) {
        return std::unexpected{!id_value ? id_value.error() : name_value.error()};
    }

    auto id = unsigned_integer(**id_value, "track.id");
    auto name = string(**name_value, "track.name");
    if (!id || !name || *id == 0 || name->empty()) {
        return std::unexpected{"invalid track id or name"};
    }

    auto muted = false;
    auto solo = false;
    auto gain_db = 0.0;
    auto pan = 0.0;

    if (const json::value* muted_value = (*track_object)->find("muted")) {
        auto parsed = boolean(*muted_value, "track.muted");
        if (!parsed) {
            return std::unexpected{parsed.error()};
        }
        muted = *parsed;
    }
    if (const json::value* solo_value = (*track_object)->find("solo")) {
        auto parsed = boolean(*solo_value, "track.solo");
        if (!parsed) {
            return std::unexpected{parsed.error()};
        }
        solo = *parsed;
    }
    if (const json::value* gain_value = (*track_object)->find("gain_db")) {
        auto parsed = number(*gain_value, "track.gain_db");
        if (!parsed) {
            return std::unexpected{parsed.error()};
        }
        gain_db = *parsed;
    }
    if (const json::value* pan_value = (*track_object)->find("pan")) {
        auto parsed = number(*pan_value, "track.pan");
        if (!parsed) {
            return std::unexpected{parsed.error()};
        }
        pan = *parsed;
    }

    return core::Track{
        .id = core::EntityId{*id},
        .name = std::move(*name),
        .muted = muted,
        .solo = solo,
        .gain_db = gain_db,
        .pan = pan,
    };
}

[[nodiscard]] std::expected<std::vector<core::Track>, std::string>
parse_tracks(const json::value& value)
{
    auto tracks_array = array(value, "tracks");
    if (!tracks_array) {
        return std::unexpected{tracks_array.error()};
    }
    if ((*tracks_array)->empty() || (*tracks_array)->size() > 32) {
        return std::unexpected{"project must contain at least one track"};
    }

    std::vector<core::Track> tracks;
    tracks.reserve((*tracks_array)->size());
    for (const json::value& track_value : (*tracks_array)->values) {
        auto track = parse_track(track_value);
        if (!track) {
            return std::unexpected{track.error()};
        }
        tracks.push_back(std::move(*track));
    }
    return tracks;
}

[[nodiscard]] json::value integer(std::uint64_t value)
{
    return json::value{value};
}

[[nodiscard]] std::expected<std::uint64_t, std::string>
integer_field(const json::object& obj, std::string_view name, std::uint64_t maximum)
{
    auto value = required(obj, name);
    if (!value) {
        return std::unexpected{value.error()};
    }
    auto result = unsigned_integer(**value, name);
    if (!result || *result > maximum) {
        return std::unexpected{"invalid integer field: " + std::string{name}};
    }
    return result;
}

[[nodiscard]] std::expected<const json::array*, std::string>
array_field(const json::object& obj, std::string_view name, std::size_t maximum)
{
    auto value = required(obj, name);
    if (!value) {
        return std::unexpected{value.error()};
    }
    auto result = array(**value, name);
    if (!result || (*result)->size() > maximum) {
        return std::unexpected{"invalid array field: " + std::string{name}};
    }
    return result;
}

void append_song(json::object& root, const core::Project& project)
{
    root.members.emplace_back("ppq",
                              integer(static_cast<std::uint64_t>(project.tempo_map().ppq().value)));
    root.members.emplace_back("rows_per_beat", integer(project.rows_per_beat()));
    json::array tempos;
    for (const auto& change : project.tempo_map().tempo_changes()) {
        json::object item;
        item.members.emplace_back("tick", integer(static_cast<std::uint64_t>(change.tick.value)));
        item.members.emplace_back("bpm", json::value{change.bpm.value});
        tempos.values.emplace_back(item);
    }
    root.members.emplace_back("tempo", json::value{tempos});
    json::array signatures;
    for (const auto& change : project.tempo_map().time_signature_changes()) {
        json::object item;
        item.members.emplace_back("tick", integer(static_cast<std::uint64_t>(change.tick.value)));
        item.members.emplace_back("numerator", integer(change.signature.numerator));
        item.members.emplace_back("denominator", integer(change.signature.denominator));
        signatures.values.emplace_back(item);
    }
    root.members.emplace_back("time_signatures", json::value{signatures});
    json::array patterns;
    for (const auto& pattern : project.patterns()) {
        json::object item;
        item.members.emplace_back("id", integer(pattern.id.value));
        item.members.emplace_back("name", make_string(pattern.name));
        item.members.emplace_back("rows", integer(pattern.data.rows()));
        json::array channels;
        for (auto id : pattern.channel_tracks) {
            channels.values.push_back(integer(id.value));
        }
        item.members.emplace_back("channel_tracks", json::value{channels});
        json::array cells;
        for (std::uint16_t row = 0; row < pattern.data.rows(); ++row) {
            for (std::uint16_t ch = 0; ch < pattern.data.channels(); ++ch) {
                const auto& cell = pattern.data.cell(row, ch);
                if (cell == core::PatternCell{}) {
                    continue;
                }
                json::object entry;
                entry.members.emplace_back("row", integer(row));
                entry.members.emplace_back("channel", integer(ch));
                entry.members.emplace_back("note_action",
                                           integer(static_cast<std::uint8_t>(cell.note_action)));
                if (cell.note) {
                    entry.members.emplace_back("note", integer(*cell.note));
                }
                if (cell.instrument) {
                    entry.members.emplace_back("instrument", integer(*cell.instrument));
                }
                if (cell.volume) {
                    entry.members.emplace_back("volume", integer(*cell.volume));
                }
                if (cell.pan) {
                    entry.members.emplace_back("pan",
                                               json::value{static_cast<std::int64_t>(*cell.pan)});
                }
                entry.members.emplace_back("effect",
                                           integer(static_cast<std::uint8_t>(cell.effect)));
                entry.members.emplace_back("effect_value", integer(cell.effect_value));
                cells.values.emplace_back(entry);
            }
        }
        item.members.emplace_back("cells", json::value{cells});
        patterns.values.emplace_back(item);
    }
    root.members.emplace_back("patterns", json::value{patterns});
    json::array order;
    for (auto id : project.order()) {
        order.values.push_back(integer(id.value));
    }
    root.members.emplace_back("order", json::value{order});
}

[[nodiscard]] std::expected<core::PatternCell, std::string> parse_cell(const json::object& obj)
{
    core::PatternCell cell;
    auto action = integer_field(obj, "note_action", 2);
    auto effect =
        integer_field(obj, "effect", static_cast<std::uint8_t>(core::EffectKind::NoteCut));
    auto effect_value = integer_field(obj, "effect_value", 255);
    if (!action || !effect || !effect_value) {
        return std::unexpected{"invalid cell action or effect"};
    }
    cell.note_action = static_cast<core::NoteAction>(*action);
    cell.effect = static_cast<core::EffectKind>(*effect);
    cell.effect_value = static_cast<std::uint8_t>(*effect_value);
    if (obj.find("note")) {
        auto value = integer_field(obj, "note", 127);
        if (!value) {
            return std::unexpected{value.error()};
        }
        cell.note = static_cast<std::uint8_t>(*value);
    }
    if (obj.find("instrument")) {
        auto value = integer_field(obj, "instrument", 65535);
        if (!value || *value == 0) {
            return std::unexpected{"invalid instrument slot"};
        }
        cell.instrument = static_cast<std::uint16_t>(*value);
    }
    if (obj.find("volume")) {
        auto value = integer_field(obj, "volume", 127);
        if (!value) {
            return std::unexpected{value.error()};
        }
        cell.volume = static_cast<std::uint8_t>(*value);
    }
    if (auto* value = obj.find("pan")) {
        auto parsed = value->as_integer();
        auto positive = value->as_unsigned_integer();
        if (parsed && *parsed >= -127 && *parsed <= 127) {
            cell.pan = static_cast<std::int8_t>(*parsed);
        } else if (positive && *positive <= 127) {
            cell.pan = static_cast<std::int8_t>(*positive);
        } else {
            return std::unexpected{"invalid integer pan"};
        }
    }
    return cell;
}

[[nodiscard]] std::expected<core::SongPattern, std::string> parse_pattern(const json::value& value)
{
    auto obj = object(value, "pattern");
    if (!obj) {
        return std::unexpected{obj.error()};
    }
    auto id = integer_field(**obj, "id", std::numeric_limits<std::uint64_t>::max() - 1);
    auto rows = integer_field(**obj, "rows", 256);
    auto name_value = required(**obj, "name");
    auto channels = array_field(**obj, "channel_tracks", 32);
    auto cells = array_field(**obj, "cells", 8192);
    if (!id || *id == 0 || !rows || *rows == 0 || !name_value || !channels ||
        (*channels)->empty() || !cells) {
        return std::unexpected{"invalid pattern fields"};
    }
    auto name = string(**name_value, "pattern.name");
    if (!name || name->empty() || name->size() > 4096) {
        return std::unexpected{"invalid pattern name"};
    }
    core::SongPattern pattern{core::EntityId{*id},
                              *name,
                              core::Pattern{static_cast<std::uint16_t>((*channels)->size()),
                                            static_cast<std::uint16_t>(*rows)},
                              {}};
    for (const auto& channel : (*channels)->values) {
        auto track = unsigned_integer(channel, "channel track");
        if (!track) {
            return std::unexpected{track.error()};
        }
        pattern.channel_tracks.push_back(core::EntityId{*track});
    }
    std::vector<bool> seen(static_cast<std::size_t>(*rows) * (*channels)->size(), false);
    for (const auto& entry : (*cells)->values) {
        auto cell_obj = object(entry, "cell");
        if (!cell_obj) {
            return std::unexpected{cell_obj.error()};
        }
        auto row = integer_field(**cell_obj, "row", *rows - 1);
        auto channel = integer_field(**cell_obj, "channel", (*channels)->size() - 1);
        auto cell = parse_cell(**cell_obj);
        if (!row || !channel || !cell) {
            return std::unexpected{"invalid pattern cell"};
        }
        const auto index = static_cast<std::size_t>(*row) * (*channels)->size() +
                           static_cast<std::size_t>(*channel);
        if (seen[index]) {
            return std::unexpected{"duplicate pattern cell"};
        }
        seen[index] = true;
        pattern.data.cell(static_cast<std::uint16_t>(*row), static_cast<std::uint16_t>(*channel)) =
            *cell;
    }
    return pattern;
}

[[nodiscard]] std::expected<void, std::string> parse_song(const json::object& root,
                                                          core::Project& project)
{
    auto ppq = integer_field(root, "ppq", 32767);
    auto rows_per_beat = integer_field(root, "rows_per_beat", 64);
    auto tempos = array_field(root, "tempo", 4096);
    auto signatures = array_field(root, "time_signatures", 4096);
    auto patterns = array_field(root, "patterns", 64);
    auto order = array_field(root, "order", 256);
    if (!ppq || *ppq == 0 || !rows_per_beat || *rows_per_beat == 0 || !tempos ||
        (*tempos)->empty() || !signatures || (*signatures)->empty() || !patterns || !order) {
        return std::unexpected{"invalid song fields"};
    }
    core::TempoMap tempo{core::PpqResolution{static_cast<std::int32_t>(*ppq)}};
    std::int64_t previous = -1;
    for (const auto& value : (*tempos)->values) {
        auto obj = object(value, "tempo");
        if (!obj) {
            return std::unexpected{obj.error()};
        }
        auto tick = integer_field(**obj, "tick", 1000000000);
        auto bpm_value = required(**obj, "bpm");
        if (!tick || !bpm_value) {
            return std::unexpected{"invalid tempo change"};
        }
        auto bpm = number(**bpm_value, "bpm");
        if (!bpm || *bpm < 1 || *bpm > 1000 || static_cast<std::int64_t>(*tick) <= previous ||
            (previous == -1 && *tick != 0)) {
            return std::unexpected{
                "tempo changes must start at zero and increase, with BPM in [1, 1000]"};
        }
        auto result = tempo.add_tempo_change(core::PpqTick{static_cast<std::int64_t>(*tick)},
                                             core::TempoBpm{*bpm});
        if (!result) {
            return result;
        }
        previous = static_cast<std::int64_t>(*tick);
    }
    previous = -1;
    for (const auto& value : (*signatures)->values) {
        auto obj = object(value, "time signature");
        if (!obj) {
            return std::unexpected{obj.error()};
        }
        auto tick = integer_field(**obj, "tick", 1000000000);
        auto numerator = integer_field(**obj, "numerator", 255);
        auto denominator = integer_field(**obj, "denominator", 128);
        if (!tick || !numerator || *numerator == 0 || !denominator || *denominator == 0 ||
            (*denominator & (*denominator - 1)) != 0 ||
            static_cast<std::int64_t>(*tick) <= previous || (previous == -1 && *tick != 0)) {
            return std::unexpected{"invalid time signature or ordering"};
        }
        auto result = tempo.add_time_signature_change(
            core::PpqTick{static_cast<std::int64_t>(*tick)},
            core::TimeSignature{static_cast<std::uint8_t>(*numerator),
                                static_cast<std::uint8_t>(*denominator)});
        if (!result) {
            return result;
        }
        previous = static_cast<std::int64_t>(*tick);
    }
    std::vector<core::SongPattern> parsed_patterns;
    std::size_t total_cells = 0;
    for (const auto& value : (*patterns)->values) {
        auto pattern = parse_pattern(value);
        if (!pattern) {
            return std::unexpected{pattern.error()};
        }
        total_cells += static_cast<std::size_t>(pattern->data.rows()) * pattern->data.channels();
        if (total_cells > 65536) {
            return std::unexpected{"project cell limit exceeded"};
        }
        parsed_patterns.push_back(std::move(*pattern));
    }
    std::vector<core::EntityId> parsed_order;
    for (const auto& value : (*order)->values) {
        auto id = unsigned_integer(value, "order pattern ID");
        if (!id) {
            return std::unexpected{id.error()};
        }
        parsed_order.push_back(core::EntityId{*id});
    }
    project.tempo_map() = std::move(tempo);
    return project.replace_song(std::move(parsed_patterns), std::move(parsed_order),
                                static_cast<std::uint16_t>(*rows_per_beat));
}

[[nodiscard]] std::string format_error(const formatx::error& error)
{
    return "invalid Gridphonic JSON at line " + std::to_string(error.position.line) + ", column " +
           std::to_string(error.position.column) + ": " + error.message;
}

// FormatX rejects duplicate keys by comparing each key with every earlier key of the same
// object, which is quadratic in the number of members. Legitimate project objects have at most
// eleven members, so this linear streaming pass bounds the members of every object (and the
// total number of values) before the duplicate check runs on a document.
constexpr std::size_t max_members_per_object = 64;
constexpr std::size_t max_json_values = 2000000;

class StructuralLimits final : public json::sax_handler
{
  public:
    [[nodiscard]] std::expected<void, formatx::error> on_null() override
    {
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error> on_boolean(bool /*value*/) override
    {
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error> on_integer(std::int64_t /*value*/) override
    {
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error>
    on_unsigned_integer(std::uint64_t /*value*/) override
    {
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error> on_real(double /*value*/) override
    {
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error> on_string(std::string_view /*value*/) override
    {
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error> on_start_array() override
    {
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error> on_end_array() override
    {
        return {};
    }
    [[nodiscard]] std::expected<void, formatx::error> on_start_object() override
    {
        members_.push_back(0);
        return count_value();
    }
    [[nodiscard]] std::expected<void, formatx::error>
    on_object_key(std::string_view /*key*/) override
    {
        if (++members_.back() > max_members_per_object) {
            return std::unexpected{formatx::error{
                .kind = formatx::error_kind::unsupported,
                .message = "Gridphonic project rejected: an object has more than " +
                           std::to_string(max_members_per_object) + " members",
            }};
        }
        return {};
    }
    [[nodiscard]] std::expected<void, formatx::error> on_end_object() override
    {
        members_.pop_back();
        return {};
    }

  private:
    [[nodiscard]] std::expected<void, formatx::error> count_value()
    {
        if (++values_ > max_json_values) {
            return std::unexpected{formatx::error{
                .kind = formatx::error_kind::unsupported,
                .message = "Gridphonic project rejected: more than " +
                           std::to_string(max_json_values) + " JSON values",
            }};
        }
        return {};
    }

    std::vector<std::size_t> members_;
    std::size_t values_{};
};

} // namespace

std::string serialize_project(const core::Project& project)
{
    if (!project.validate()) {
        return {};
    }
    json::object root;
    root.members.emplace_back("schema", json::value{std::uint64_t{2}});
    root.members.emplace_back("extension", make_string(".gridphonic"));
    root.members.emplace_back("title", make_string(project.metadata().title));
    root.members.emplace_back("author", make_string(project.metadata().author));

    json::array tracks;
    tracks.values.reserve(project.tracks().size());
    for (const core::Track& track : project.tracks()) {
        tracks.values.push_back(make_track(track));
    }
    root.members.emplace_back("tracks", json::value{tracks});

    append_song(root, project);
    auto serialized = json::stringify(json::value{root}, json::serialize_options{
                                                             .pretty = true,
                                                         });
    if (!serialized) {
        return {};
    }
    return std::string{*serialized} + '\n';
}

std::expected<core::Project, std::string> parse_project(std::string_view text)
{
    if (text.size() > std::size_t{16} * 1024 * 1024) {
        return std::unexpected{"project file exceeds 16 MiB limit"};
    }
    StructuralLimits limits;
    if (auto bounded = json::sax_parse(text, limits,
                                       json::parse_options{
                                           .max_depth = 16,
                                           .reject_duplicate_keys = false,
                                       });
        !bounded) {
        return std::unexpected{bounded.error().kind == formatx::error_kind::unsupported
                                   ? bounded.error().message
                                   : format_error(bounded.error())};
    }
    auto parsed = json::parse(text, json::parse_options{
                                        .max_depth = 16,
                                        .reject_duplicate_keys = true,
                                    });
    if (!parsed) {
        return std::unexpected{format_error(parsed.error())};
    }

    auto root = object(*parsed, "project root");
    if (!root) {
        return std::unexpected{root.error()};
    }

    auto schema_value = required(**root, "schema");
    auto extension_value = required(**root, "extension");
    auto title_value = required(**root, "title");
    auto tracks_value = required(**root, "tracks");
    if (!schema_value || !extension_value || !title_value || !tracks_value) {
        return std::unexpected{"Gridphonic project is missing required fields"};
    }

    auto schema = unsigned_integer(**schema_value, "schema");
    if (!schema || (*schema != 1 && *schema != 2)) {
        return std::unexpected{"unsupported or missing Gridphonic project schema"};
    }

    auto extension = string(**extension_value, "extension");
    if (!extension || *extension != ".gridphonic") {
        return std::unexpected{"invalid Gridphonic project extension marker"};
    }

    auto title = string(**title_value, "title");
    auto tracks = parse_tracks(**tracks_value);
    if (!title || !tracks) {
        return std::unexpected{!title ? title.error() : tracks.error()};
    }

    core::Project project;
    project.metadata().title = std::move(*title);
    if (const json::value* author_value = (*root)->find("author")) {
        auto author = string(*author_value, "author");
        if (!author) {
            return std::unexpected{author.error()};
        }
        project.metadata().author = std::move(*author);
    }

    auto replaced = project.replace_tracks(std::move(*tracks));
    if (!replaced) {
        return std::unexpected{replaced.error()};
    }
    if (*schema == 2) {
        if (auto result = parse_song(**root, project); !result) {
            return std::unexpected{result.error()};
        }
    }
    if (auto valid = project.validate(); !valid) {
        return std::unexpected{valid.error()};
    }
    return project;
}

std::expected<void, std::string> save_project(const std::filesystem::path& path,
                                              const core::Project& project)
{
    if (path.extension() != ".gridphonic") {
        return std::unexpected{"Gridphonic project files must use the .gridphonic extension"};
    }
    const auto serialized = serialize_project(project);
    if (serialized.empty() || serialized.size() > std::size_t{16} * 1024 * 1024) {
        return std::unexpected{"project validation or serialization failed"};
    }
    auto temporary = TemporaryFile::create(path);
    if (!temporary) {
        return std::unexpected{temporary.error()};
    }
    temporary->stream() << serialized;
    return temporary->commit();
}

std::expected<core::Project, std::string> load_project(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return std::unexpected{"failed to open project file"};
    }
    std::string text;
    std::array<char, 8192> buffer{};
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<std::size_t>(input.gcount());
        if (text.size() + count > std::size_t{16} * 1024 * 1024) {
            return std::unexpected{"project file exceeds 16 MiB limit"};
        }
        text.append(buffer.data(), count);
    }
    if (input.bad() || !input.eof()) {
        return std::unexpected{"failed to read project file"};
    }
    return parse_project(text);
}

} // namespace gridphonic::io
