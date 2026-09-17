#pragma once

#include "core/pattern.hpp"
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
    double pan{0.0};
};

struct ProjectMetadata
{
    std::string title{"Untitled"};
    std::string author;
};

struct SongPattern
{
    EntityId id;
    std::string name;
    Pattern data;
    std::vector<EntityId> channel_tracks;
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

    [[nodiscard]] const std::vector<SongPattern>& patterns() const;
    [[nodiscard]] const std::vector<EntityId>& order() const;
    [[nodiscard]] const SongPattern* find_pattern(EntityId id) const;
    [[nodiscard]] std::expected<EntityId, std::string> create_pattern(std::string name,
                                                                      std::uint16_t rows = 16);
    [[nodiscard]] std::expected<void, std::string>
    set_cell(EntityId id, std::uint16_t row, std::uint16_t channel, PatternCell cell);
    [[nodiscard]] std::expected<void, std::string> set_order(std::vector<EntityId> order);
    [[nodiscard]] std::expected<void, std::string> replace_song(std::vector<SongPattern> patterns,
                                                                std::vector<EntityId> order,
                                                                std::uint16_t rows_per_beat);
    [[nodiscard]] std::uint16_t rows_per_beat() const;
    [[nodiscard]] std::expected<void, std::string> validate() const;

  private:
    ProjectMetadata metadata_;
    TempoMap tempo_map_;
    std::vector<Track> tracks_;
    std::uint64_t next_id_{1};
    std::vector<SongPattern> patterns_;
    std::vector<EntityId> order_;
    std::uint16_t rows_per_beat_{4};
};

// Whole-project transactions are bounded to 16 retained undo/redo states in this slice.
class UndoHistory
{
  public:
    void apply(Project& project, Project next, std::string name);
    [[nodiscard]] bool undo(Project& project);
    [[nodiscard]] bool redo(Project& project);
    void mark_saved();
    void reset();
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] std::size_t undo_depth() const;
    [[nodiscard]] std::size_t redo_depth() const;

  private:
    struct Entry
    {
        Project project;
        std::uint64_t revision;
        std::string name;
    };
    std::vector<Entry> undo_stack_;
    std::vector<Entry> redo_stack_;
    std::uint64_t revision_{};
    std::uint64_t saved_revision_{};
    std::uint64_t next_revision_{1};
};

} // namespace gridphonic::core
