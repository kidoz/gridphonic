#pragma once

#include "app/services.hpp"
#include "audio/offline_renderer.hpp"
#include "core/project.hpp"
#include "io/project_repository.hpp"

#include <expected>
#include <filesystem>
#include <memory>
#include <string>

namespace gridphonic::app {

class AppController
{
  public:
    AppController();
    explicit AppController(std::shared_ptr<IApplicationLogger> logger);

    [[nodiscard]] const core::Project& project() const;
    [[nodiscard]] core::Project& project();
    [[nodiscard]] std::expected<void, std::string> new_project(std::string title);
    [[nodiscard]] std::expected<void, std::string> save_as(const std::filesystem::path& path);
    [[nodiscard]] std::expected<void, std::string> open(const std::filesystem::path& path);

  private:
    core::Project project_;
    std::shared_ptr<IApplicationLogger> logger_;
};

struct CompositionRoot
{
    AppController app_controller;
    audio::OfflineRenderer offline_renderer;
};

[[nodiscard]] CompositionRoot make_composition_root();

} // namespace gridphonic::app
