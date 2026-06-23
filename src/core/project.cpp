#include "core/project.hpp"

#include <algorithm>
#include <utility>

namespace gridphonic::core {

Project::Project() : tracks_{Track{.id = EntityId{1}, .name = "Track 1"}}, next_id_{2} {}

const ProjectMetadata& Project::metadata() const
{
    return metadata_;
}

ProjectMetadata& Project::metadata()
{
    return metadata_;
}

const TempoMap& Project::tempo_map() const
{
    return tempo_map_;
}

TempoMap& Project::tempo_map()
{
    return tempo_map_;
}

const std::vector<Track>& Project::tracks() const
{
    return tracks_;
}

std::expected<EntityId, std::string> Project::add_track(std::string name)
{
    if (name.empty()) {
        return std::unexpected{"track name must not be empty"};
    }
    const EntityId id{next_id_++};
    tracks_.push_back(Track{.id = id, .name = std::move(name)});
    return id;
}

std::expected<void, std::string> Project::rename_track(EntityId id, std::string name)
{
    if (name.empty()) {
        return std::unexpected{"track name must not be empty"};
    }
    auto track = std::ranges::find(tracks_, id, &Track::id);
    if (track == tracks_.end()) {
        return std::unexpected{"track not found"};
    }
    track->name = std::move(name);
    return {};
}

std::expected<void, std::string> Project::replace_tracks(std::vector<Track> tracks)
{
    if (tracks.empty()) {
        return std::unexpected{"project must contain at least one track"};
    }
    std::uint64_t highest_id = 0;
    std::vector<EntityId> ids;
    ids.reserve(tracks.size());
    for (const Track& track : tracks) {
        if (track.id.value == 0) {
            return std::unexpected{"track id must be positive"};
        }
        if (track.name.empty()) {
            return std::unexpected{"track name must not be empty"};
        }
        if (std::ranges::find(ids, track.id) != ids.end()) {
            return std::unexpected{"track ids must be unique"};
        }
        ids.push_back(track.id);
        highest_id = std::max(highest_id, track.id.value);
    }

    tracks_ = std::move(tracks);
    next_id_ = highest_id + 1;
    return {};
}

std::optional<Track> Project::find_track(EntityId id) const
{
    auto track = std::ranges::find(tracks_, id, &Track::id);
    if (track == tracks_.end()) {
        return std::nullopt;
    }
    return *track;
}

void UndoHistory::apply(std::string command_name)
{
    undo_stack_.push_back(std::move(command_name));
    redo_stack_.clear();
}

std::optional<std::string> UndoHistory::undo()
{
    if (undo_stack_.empty()) {
        return std::nullopt;
    }
    std::string command = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    redo_stack_.push_back(command);
    return command;
}

std::optional<std::string> UndoHistory::redo()
{
    if (redo_stack_.empty()) {
        return std::nullopt;
    }
    std::string command = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    undo_stack_.push_back(command);
    return command;
}

std::size_t UndoHistory::undo_depth() const
{
    return undo_stack_.size();
}

std::size_t UndoHistory::redo_depth() const
{
    return redo_stack_.size();
}

} // namespace gridphonic::core
