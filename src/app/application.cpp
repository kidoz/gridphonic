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

core::Project& AppController::project()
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
    project_ = std::move(next_project);
    logger_->info("project.lifecycle", "new project", fields);
    return {};
}

std::expected<void, std::string> AppController::save_as(const std::filesystem::path& path)
{
    auto result = io::save_project(path, project_);
    const std::array fields{LogField{.key = "path", .value = path.string()}};
    if (result) {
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
    project_ = std::move(*loaded);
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

CompositionRoot make_composition_root()
{
    return CompositionRoot{};
}

} // namespace gridphonic::app
