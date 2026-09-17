#include "app/application.hpp"

#include "audio/playback_snapshot.hpp"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace gridphonic::app {

AppController::AppController() : AppController(std::make_shared<NullApplicationLogger>()) {}

AppController::AppController(std::shared_ptr<IApplicationLogger> logger)
    : AppController(std::move(logger), std::make_shared<NullPlaybackService>())
{
}

AppController::AppController(std::shared_ptr<IApplicationLogger> logger,
                             std::shared_ptr<IPlaybackService> playback)
    : logger_(std::move(logger)), playback_(std::move(playback))
{
    logger_->info("app.lifecycle", "app controller created", {});
}

const core::Project& AppController::project() const
{
    return project_;
}

std::expected<void, std::string> AppController::new_project(std::string title)
{
    core::Project next_project;
    if (!title.empty()) {
        next_project.metadata().title = std::move(title);
    }
    const std::array fields{LogField{.key = "title", .value = next_project.metadata().title}};
    if (auto valid = next_project.validate(); !valid) {
        return valid;
    }
    if (transport_playing()) {
        stop_transport();
    }
    project_ = std::move(next_project);
    history_.reset();
    project_path_.clear();
    ++revision_;
    logger_->info("project.lifecycle", "new project", fields);
    return {};
}

std::expected<void, std::string> AppController::save_as(const std::filesystem::path& path)
{
    auto result = io::save_project(path, project_);
    const std::array fields{LogField{.key = "path", .value = path.string()}};
    if (result) {
        accept_save(path, revision_);
        logger_->info("project.io", "project saved", fields);
    } else {
        logger_->error("project.io", "project save failed", fields);
    }
    return result;
}

std::expected<void, std::string> AppController::open(const std::filesystem::path& path)
{
    auto loaded = io::load_project(path);
    const std::array fields{LogField{.key = "path", .value = path.string()}};
    if (!loaded) {
        logger_->error("project.io", "project open failed", fields);
        return std::unexpected{loaded.error()};
    }
    if (auto adopted = adopt_project(std::move(*loaded), path); !adopted) {
        return adopted;
    }
    logger_->info("project.io", "project opened", fields);
    return {};
}

std::expected<void, std::string> AppController::play_transport()
{
    auto snapshot = audio::build_project_metronome_snapshot(project_);
    const std::array fields{
        LogField{.key = "backend", .value = std::string{playback_->backend_name()}}};
    if (!snapshot) {
        logger_->error("transport.lifecycle", "transport snapshot failed", fields);
        return std::unexpected{snapshot.error()};
    }

    auto result = playback_->start(*snapshot);
    if (result) {
        logger_->info("transport.lifecycle", "transport started", fields);
    } else {
        logger_->error("transport.lifecycle", "transport start failed", fields);
    }
    return result;
}

void AppController::stop_transport()
{
    playback_->stop();
    const std::array fields{
        LogField{.key = "backend", .value = std::string{playback_->backend_name()}}};
    logger_->info("transport.lifecycle", "transport stopped", fields);
}

bool AppController::transport_playing() const
{
    return playback_->is_playing();
}

std::string_view AppController::playback_backend_name() const
{
    return playback_->backend_name();
}

std::expected<core::EntityId, std::string> AppController::create_pattern(std::string name,
                                                                         std::uint16_t rows)
{
    core::Project next = project_;
    auto id = next.create_pattern(std::move(name), rows);
    if (!id) {
        return std::unexpected{id.error()};
    }
    ++revision_;
    history_.apply(project_, std::move(next), "Create pattern");
    return id;
}
std::expected<void, std::string> AppController::edit_cell(core::EntityId id, std::uint16_t row,
                                                          std::uint16_t channel,
                                                          core::PatternCell cell)
{
    core::Project next = project_;
    if (auto result = next.set_cell(id, row, channel, cell); !result) {
        return result;
    }
    if (project_.find_pattern(id)->data.cell(row, channel) != cell) {
        ++revision_;
        history_.apply(project_, std::move(next), "Edit note");
    }
    return {};
}
std::expected<void, std::string> AppController::set_order(std::vector<core::EntityId> order)
{
    if (order == project_.order()) {
        return {};
    }
    core::Project next = project_;
    if (auto result = next.set_order(std::move(order)); !result) {
        return result;
    }
    ++revision_;
    history_.apply(project_, std::move(next), "Arrange patterns");
    return {};
}
std::expected<void, std::string> AppController::set_tempo(core::TempoBpm bpm)
{
    core::Project next = project_;
    if (auto result = next.tempo_map().add_tempo_change(core::PpqTick{0}, bpm); !result) {
        return result;
    }
    if (auto valid = next.validate(); !valid) {
        return valid;
    }
    if (project_.tempo_map().tempo_changes().front().bpm.value != bpm.value) {
        ++revision_;
        history_.apply(project_, std::move(next), "Set tempo");
    }
    return {};
}
bool AppController::undo()
{
    if (!history_.undo(project_)) {
        return false;
    }
    ++revision_;
    return true;
}
bool AppController::redo()
{
    if (!history_.redo(project_)) {
        return false;
    }
    ++revision_;
    return true;
}
bool AppController::dirty() const
{
    return history_.dirty();
}
bool AppController::can_undo() const
{
    return history_.undo_depth() != 0;
}
bool AppController::can_redo() const
{
    return history_.redo_depth() != 0;
}
const std::filesystem::path& AppController::project_path() const
{
    return project_path_;
}
std::expected<void, std::string> AppController::save()
{
    if (project_path_.empty()) {
        return std::unexpected{"choose a project path with Save As"};
    }
    return save_as(project_path_);
}

std::uint64_t AppController::revision() const
{
    return revision_;
}
void AppController::accept_save(std::filesystem::path path, std::uint64_t revision)
{
    if (revision != revision_) {
        return;
    }
    project_path_ = std::move(path);
    history_.mark_saved();
}
std::expected<void, std::string> AppController::adopt_project(core::Project project,
                                                              std::filesystem::path path)
{
    if (auto valid = project.validate(); !valid) {
        return valid;
    }
    if (transport_playing()) {
        stop_transport();
    }
    project_ = std::move(project);
    project_path_ = std::move(path);
    history_.reset();
    ++revision_;
    return {};
}

std::expected<core::Project, std::string> read_project_file(const std::filesystem::path& path)
{
    return io::load_project(path);
}
std::expected<void, std::string> write_project_file(const std::filesystem::path& path,
                                                    const core::Project& project)
{
    return io::save_project(path, project);
}

CompositionRoot make_composition_root()
{
    return CompositionRoot{};
}

} // namespace gridphonic::app
