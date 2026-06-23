#include "app/application.hpp"

#include <array>
#include <memory>
#include <utility>

namespace gridphonic::app {

AppController::AppController() : AppController(std::make_shared<NullApplicationLogger>()) {}

AppController::AppController(std::shared_ptr<IApplicationLogger> logger)
    : logger_(std::move(logger))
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

CompositionRoot make_composition_root()
{
    return CompositionRoot{};
}

} // namespace gridphonic::app
