#include "core/project.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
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
    if (name.empty() || name.size() > 4096) {
        return std::unexpected{"track name must not be empty"};
    }
    if (tracks_.size() >= 32 || next_id_ == std::numeric_limits<std::uint64_t>::max()) {
        return std::unexpected{"track capacity exceeded"};
    }
    const EntityId id{next_id_++};
    tracks_.push_back(Track{.id = id, .name = std::move(name)});
    return id;
}

std::expected<void, std::string> Project::rename_track(EntityId id, std::string name)
{
    if (name.empty() || name.size() > 4096) {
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

    Project next = *this;
    next.tracks_ = std::move(tracks);
    next.next_id_ = highest_id + 1;
    if (auto valid = next.validate(); !valid) {
        return valid;
    }
    *this = std::move(next);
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

const std::vector<SongPattern>& Project::patterns() const
{
    return patterns_;
}
const std::vector<EntityId>& Project::order() const
{
    return order_;
}
std::uint16_t Project::rows_per_beat() const
{
    return rows_per_beat_;
}
const SongPattern* Project::find_pattern(EntityId id) const
{
    auto it = std::ranges::find(patterns_, id, &SongPattern::id);
    return it == patterns_.end() ? nullptr : &*it;
}

namespace {
bool valid_cell(const PatternCell& cell)
{
    return (!cell.note || *cell.note <= 127) && (!cell.volume || *cell.volume <= 127) &&
           (!cell.pan || *cell.pan >= -127) && (!cell.instrument || *cell.instrument > 0) &&
           cell.effect <= EffectKind::NoteCut && cell.note_action <= NoteAction::Cut &&
           (!cell.note || cell.note_action == NoteAction::None);
}
} // namespace

std::expected<void, std::string> Project::validate() const
{
    if (tracks_.empty() || tracks_.size() > 32 || patterns_.size() > 64 || order_.size() > 256 ||
        rows_per_beat_ == 0 || rows_per_beat_ > 64 || metadata_.title.size() > 4096 ||
        metadata_.author.size() > 4096) {
        return std::unexpected{"project size or timing limit exceeded"};
    }
    std::vector<EntityId> track_ids;
    for (const auto& track : tracks_) {
        if (track.id.value == 0 || track.id.value == std::numeric_limits<std::uint64_t>::max() ||
            track.name.empty() || track.name.size() > 4096 || !std::isfinite(track.gain_db) ||
            !std::isfinite(track.pan) || track.pan < -1 || track.pan > 1 ||
            std::ranges::find(track_ids, track.id) != track_ids.end()) {
            return std::unexpected{"invalid track"};
        }
        track_ids.push_back(track.id);
    }
    std::size_t cells = 0;
    std::vector<EntityId> ids;
    for (const auto& pattern : patterns_) {
        cells += static_cast<std::size_t>(pattern.data.rows()) * pattern.data.channels();
        if (cells > 65536 || pattern.id.value == 0 ||
            pattern.id.value == std::numeric_limits<std::uint64_t>::max() || pattern.name.empty() ||
            pattern.name.size() > 4096 ||
            pattern.channel_tracks.size() != pattern.data.channels() ||
            std::ranges::find(ids, pattern.id) != ids.end()) {
            return std::unexpected{"invalid pattern or pattern capacity exceeded"};
        }
        ids.push_back(pattern.id);
        std::vector<EntityId> assigned;
        for (auto track : pattern.channel_tracks) {
            if (std::ranges::find(track_ids, track) == track_ids.end() ||
                std::ranges::find(assigned, track) != assigned.end()) {
                return std::unexpected{"invalid pattern track reference"};
            }
            assigned.push_back(track);
        }
        for (std::uint16_t row = 0; row < pattern.data.rows(); ++row) {
            for (std::uint16_t channel = 0; channel < pattern.data.channels(); ++channel) {
                if (!valid_cell(pattern.data.cell(row, channel))) {
                    return std::unexpected{"invalid pattern cell"};
                }
            }
        }
    }
    for (auto id : order_) {
        if (std::ranges::find(ids, id) == ids.end()) {
            return std::unexpected{"invalid order pattern reference"};
        }
    }
    if (tempo_map_.ppq().value <= 0 || tempo_map_.ppq().value > 32767 ||
        tempo_map_.tempo_changes().size() > 4096 ||
        tempo_map_.time_signature_changes().size() > 4096) {
        return std::unexpected{"invalid tempo map size or PPQ"};
    }
    for (const auto& change : tempo_map_.tempo_changes()) {
        if (change.tick.value < 0 || change.tick.value > 1000000000 ||
            !std::isfinite(change.bpm.value) || change.bpm.value < 1 || change.bpm.value > 1000) {
            return std::unexpected{"tempo must be 1..1000 BPM and tick 0..1000000000"};
        }
    }
    for (const auto& change : tempo_map_.time_signature_changes()) {
        const auto denominator = static_cast<std::uint32_t>(change.signature.denominator);
        if (change.tick.value < 0 || change.tick.value > 1000000000 ||
            change.signature.numerator == 0 || denominator == 0 ||
            (denominator & (denominator - 1U)) != 0) {
            return std::unexpected{"invalid time signature"};
        }
    }
    return {};
}

std::expected<void, std::string> Project::replace_song(std::vector<SongPattern> patterns,
                                                       std::vector<EntityId> order,
                                                       std::uint16_t rows_per_beat)
{
    Project next = *this;
    next.patterns_ = std::move(patterns);
    next.order_ = std::move(order);
    next.rows_per_beat_ = rows_per_beat;
    if (auto valid = next.validate(); !valid) {
        return valid;
    }
    *this = std::move(next);
    return {};
}

std::expected<EntityId, std::string> Project::create_pattern(std::string name, std::uint16_t rows)
{
    if (rows == 0 || rows > 256 || tracks_.empty() || tracks_.size() > 32) {
        return std::unexpected{"invalid pattern dimensions"};
    }
    std::uint64_t highest = 0;
    for (const auto& pattern : patterns_) {
        highest = std::max(highest, pattern.id.value);
    }
    if (highest >= std::numeric_limits<std::uint64_t>::max() - 1) {
        return std::unexpected{"pattern IDs exhausted"};
    }
    EntityId id{highest + 1};
    auto patterns = patterns_;
    std::vector<EntityId> channels;
    channels.reserve(tracks_.size());
    for (const auto& track : tracks_) {
        channels.push_back(track.id);
    }
    patterns.push_back(SongPattern{id, std::move(name),
                                   Pattern{static_cast<std::uint16_t>(channels.size()), rows},
                                   std::move(channels)});
    auto order = order_;
    order.push_back(id);
    if (auto result = replace_song(std::move(patterns), std::move(order), rows_per_beat_);
        !result) {
        return std::unexpected{result.error()};
    }
    return id;
}

std::expected<void, std::string> Project::set_cell(EntityId id, std::uint16_t row,
                                                   std::uint16_t channel, PatternCell cell)
{
    auto pattern = std::ranges::find(patterns_, id, &SongPattern::id);
    if (pattern == patterns_.end() || row >= pattern->data.rows() ||
        channel >= pattern->data.channels() || !valid_cell(cell)) {
        return std::unexpected{"invalid pattern cell edit"};
    }
    pattern->data.cell(row, channel) = cell;
    return {};
}

std::expected<void, std::string> Project::set_order(std::vector<EntityId> order)
{
    if (order.size() > 256) {
        return std::unexpected{"order limit is 256 entries"};
    }
    for (auto id : order) {
        if (!find_pattern(id)) {
            return std::unexpected{"unknown pattern in order"};
        }
    }
    order_ = std::move(order);
    return {};
}

void UndoHistory::apply(Project& project, Project next, std::string name)
{
    undo_stack_.push_back(Entry{project, revision_, std::move(name)});
    if (undo_stack_.size() > 16) {
        undo_stack_.erase(undo_stack_.begin());
    }
    redo_stack_.clear();
    project = std::move(next);
    revision_ = next_revision_++;
}

bool UndoHistory::undo(Project& project)
{
    if (undo_stack_.empty()) {
        return false;
    }
    redo_stack_.push_back(Entry{project, revision_, undo_stack_.back().name});
    project = std::move(undo_stack_.back().project);
    revision_ = undo_stack_.back().revision;
    undo_stack_.pop_back();
    return true;
}
bool UndoHistory::redo(Project& project)
{
    if (redo_stack_.empty()) {
        return false;
    }
    undo_stack_.push_back(Entry{project, revision_, redo_stack_.back().name});
    project = std::move(redo_stack_.back().project);
    revision_ = redo_stack_.back().revision;
    redo_stack_.pop_back();
    return true;
}
void UndoHistory::mark_saved()
{
    saved_revision_ = revision_;
}
void UndoHistory::reset()
{
    *this = UndoHistory{};
}
bool UndoHistory::dirty() const
{
    return revision_ != saved_revision_;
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
