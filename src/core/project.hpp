#pragma once

#include "core/tempo_map.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace gridphonic::core {

struct EntityId
{
    std::uint64_t value{};

    [[nodiscard]] constexpr auto operator<=>(const EntityId&) const = default;
};

struct Track
{
    EntityId id{};
    std::string name;
    bool muted{false};
    bool solo{false};
    double gain_db{0.0};
    double pan{-0.0};
};

struct ProjectMetadata
{
    std::string title{"Untitled"};
    std::string author;
};

class Project
{
  public:
    Project();

    [[nodiscard]] const ProjectMetadata& metadata() const;
    [[nodiscard]] ProjectMetadata& metadata();
    [[nodiscard]] const TempoMap& tempo_map() const;
    [[nodiscard]] TempoMap& tempo_map();
    [[nodiscard]] const std::vector<Track>& tracks() const;
    [[nodiscard]] std::expected<EntityId, std::string> add_track(std::string name);
    [[nodiscard]] std::expected<void, std::string> rename_track(EntityId id, std::string name);
    [[nodiscard]] std::expected<void, std::string> replace_tracks(std::vector<Track> tracks);
    [[nodiscard]] std::optional<Track> find_track(EntityId id) const;

  private:
    ProjectMetadata metadata_;
    TempoMap tempo_map_;
    std::vector<Track> tracks_;
    std::uint64_t next_id_{1};
};

class UndoHistory
{
  public:
    void apply(std::string command_name);
    [[nodiscard]] std::optional<std::string> undo();
    [[nodiscard]] std::optional<std::string> redo();
    [[nodiscard]] std::size_t undo_depth() const;
    [[nodiscard]] std::size_t redo_depth() const;

  private:
    std::vector<std::string> undo_stack_;
    std::vector<std::string> redo_stack_;
};

} // namespace gridphonic::core
