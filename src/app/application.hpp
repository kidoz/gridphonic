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
    AppController(std::shared_ptr<IApplicationLogger> logger,
                  std::shared_ptr<IPlaybackService> playback);

    [[nodiscard]] const core::Project& project() const;
    [[nodiscard]] std::expected<void, std::string> new_project(std::string title);
    [[nodiscard]] std::expected<void, std::string> save_as(const std::filesystem::path& path);
    [[nodiscard]] std::expected<void, std::string> open(const std::filesystem::path& path);
    [[nodiscard]] std::expected<void, std::string> play_transport();
    [[nodiscard]] std::expected<core::EntityId, std::string>
    create_pattern(std::string name, std::uint16_t rows = 16);
    [[nodiscard]] std::expected<void, std::string>
    edit_cell(core::EntityId id, std::uint16_t row, std::uint16_t channel, core::PatternCell cell);
    [[nodiscard]] std::expected<void, std::string> set_order(std::vector<core::EntityId> order);
    [[nodiscard]] std::expected<void, std::string> set_tempo(core::TempoBpm bpm);
    [[nodiscard]] bool undo();
    [[nodiscard]] bool redo();
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] bool can_undo() const;
    [[nodiscard]] bool can_redo() const;
    [[nodiscard]] const std::filesystem::path& project_path() const;
    [[nodiscard]] std::expected<void, std::string> save();
    // Worker I/O returns to these UI-thread completion boundaries.
    [[nodiscard]] std::expected<void, std::string> adopt_project(core::Project project,
                                                                 std::filesystem::path path);
    void accept_save(std::filesystem::path path, std::uint64_t revision);
    [[nodiscard]] std::uint64_t revision() const;

    void stop_transport();
    [[nodiscard]] bool transport_playing() const;
    [[nodiscard]] std::string_view playback_backend_name() const;

  private:
    core::Project project_;
    core::UndoHistory history_;
    std::uint64_t revision_{};
    std::filesystem::path project_path_;
    std::shared_ptr<IApplicationLogger> logger_;
    std::shared_ptr<IPlaybackService> playback_;
};

// File workers own their input copies and return results without touching the session.
[[nodiscard]] std::expected<core::Project, std::string>
read_project_file(const std::filesystem::path& path);
[[nodiscard]] std::expected<void, std::string> write_project_file(const std::filesystem::path& path,
                                                                  const core::Project& project);

struct CompositionRoot
{
    AppController app_controller;
    audio::OfflineRenderer offline_renderer;
};

[[nodiscard]] CompositionRoot make_composition_root();

} // namespace gridphonic::app
