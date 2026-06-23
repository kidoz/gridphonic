#include "io/project_repository.hpp"

#include <cmath>
#include <filesystem>
#include <formatx/json.hpp>
#include <fstream>
#include <optional>
#include <sstream>
#include <string_view>
#include <system_error>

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
    object.members.emplace_back("gain_db", json::value{track.gain_db});
    object.members.emplace_back("pan", json::value{track.pan});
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
    if ((*tracks_array)->empty()) {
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

[[nodiscard]] std::string format_error(const formatx::error& error)
{
    return "invalid Gridphonic JSON at line " + std::to_string(error.position.line) + ", column " +
           std::to_string(error.position.column) + ": " + error.message;
}

} // namespace

std::string serialize_project(const core::Project& project)
{
    json::object root;
    root.members.emplace_back("schema", json::value{std::uint64_t{1}});
    root.members.emplace_back("extension", make_string(".gridphonic"));
    root.members.emplace_back("title", make_string(project.metadata().title));
    root.members.emplace_back("author", make_string(project.metadata().author));

    json::array tracks;
    tracks.values.reserve(project.tracks().size());
    for (const core::Track& track : project.tracks()) {
        tracks.values.push_back(make_track(track));
    }
    root.members.emplace_back("tracks", json::value{tracks});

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
    if (!schema || *schema != 1) {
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
    return project;
}

std::expected<void, std::string> save_project(const std::filesystem::path& path,
                                              const core::Project& project)
{
    if (path.extension() != ".gridphonic") {
        return std::unexpected{"Gridphonic project files must use the .gridphonic extension"};
    }
    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream output(temporary);
        if (!output) {
            return std::unexpected{"failed to open temporary project file"};
        }
        output << serialize_project(project);
        if (!output) {
            return std::unexpected{"failed to write project file"};
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(temporary);
        return std::unexpected{"failed to replace project file: " + error.message()};
    }
    return {};
}

std::expected<core::Project, std::string> load_project(const std::filesystem::path& path)
{
    std::ifstream input(path);
    if (!input) {
        return std::unexpected{"failed to open project file"};
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return parse_project(buffer.str());
}

} // namespace gridphonic::io
