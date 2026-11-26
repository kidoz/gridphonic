#include "app/application.hpp"
#include "app/logspine_logger.hpp"
#include "app/services.hpp"
#include "platform/metronome_player.hpp"
#include "ui_editors.hpp"
#include "ui_widgets.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <ctorwire/ctorwire.hpp>
#include <exception>
#include <functional>
#include <memory>
#include <nk/accessibility/accessible.h>
#include <nk/accessibility/role.h>
#include <nk/platform/application.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/runtime/event_loop.h>
#include <nk/style/theme.h>
#include <nk/widgets/color_well.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/scroll_area.h>
#include <nk/widgets/segmented_control.h>
#include <nk/widgets/spin_button.h>
#include <nk/widgets/split_view.h>
#include <nk/widgets/switch_widget.h>
#include <nk/widgets/text_field.h>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

template <> struct ctorwire::dependencies<gridphonic::app::AppController>
{
    using type = ctorwire::types<std::shared_ptr<gridphonic::app::IApplicationLogger>,
                                 std::shared_ptr<gridphonic::app::IPlaybackService>>;
};

namespace {

using namespace gridphonic::frontend;

// Compact-density fixed dimensions from the handoff.
constexpr float kTitlebar = 30.0F;
constexpr float kToolbar = 46.0F;
constexpr float kProjectStrip = 30.0F;
constexpr float kStatusBar = 26.0F;
constexpr float kTabBar = 34.0F;
constexpr float kRenderStrip = 44.0F;
constexpr float kOrderRow = 22.0F;
constexpr float kInstRow = 24.0F;
constexpr float kLeftSidebar = 264.0F;
constexpr float kMixer = 316.0F;

/// Color-scheme selection mode — order matches the Appearance segmented
/// control ("Dark | Light | System").
enum class SchemeMode : std::uint8_t
{
    Dark,
    Light,
    System,
};

[[nodiscard]] const char* to_string(SchemeMode mode)
{
    switch (mode) {
    case SchemeMode::Dark:
        return "dark";
    case SchemeMode::Light:
        return "light";
    case SchemeMode::System:
        return "system";
    }
    return "system";
}

/// Resolve a scheme mode against current platform preferences ("System" follows
/// the OS appearance; explicit modes win — Ableton-12-style OS awareness).
[[nodiscard]] bool scheme_resolves_dark(const nk::Application& application, SchemeMode mode)
{
    if (mode == SchemeMode::Dark) {
        return true;
    }
    if (mode == SchemeMode::Light) {
        return false;
    }
    return application.system_preferences().color_scheme == nk::ColorScheme::Dark;
}

/// Shared UI wiring context. Held in a shared_ptr so dialog callbacks (theme
/// switch) can rebuild the window contents safely.
struct UiContext
{
    Palette palette;
    nk::Window* window = nullptr;
    gridphonic::app::AppController* controller = nullptr;
    gridphonic::app::IApplicationLogger* logger = nullptr;
    std::function<void(SchemeMode /*mode*/)> set_scheme;
    SchemeMode scheme_mode = SchemeMode::System;
    std::shared_ptr<StripWidget> status_bar;
    std::shared_ptr<StripWidget> project_strip;
    std::shared_ptr<TrackerGrid> tracker;
    std::shared_ptr<Box> order_box;
    std::shared_ptr<nk::SpinButton> tempo;
    std::shared_ptr<PushButton> play_button;
    std::shared_ptr<PushButton> undo_button;
    std::shared_ptr<PushButton> redo_button;
    nk::EventLoop* event_loop = nullptr;
    std::jthread file_worker;
    bool busy = false;
    std::size_t selected_order{};
};

// --- small helpers ----------------------------------------------------------

[[nodiscard]] Segment sep(const Palette& p)
{
    return {"\xC2\xB7", mono(11.0F, nk::FontWeight::Regular), p.text_faint};
}

[[nodiscard]] std::shared_ptr<StripWidget> field_label(const Palette& p, std::string text)
{
    auto strip = StripWidget::create(p, 18.0F, nk::Color{0, 0, 0, 0});
    strip->pad(0.0F).left(
        {std::move(text), sans(10.5F, nk::FontWeight::SemiBold), p.text_tertiary});
    return strip;
}

void log_action(gridphonic::app::IApplicationLogger& logger, std::string_view action)
{
    const std::array fields{
        gridphonic::app::LogField{.key = "action", .value = std::string{action}}};
    logger.info("ui.action", "frontend action", fields);
}

void open_preferences(const std::shared_ptr<UiContext>& ctx);
void open_export(const std::shared_ptr<UiContext>& ctx);
std::shared_ptr<nk::Widget> build_workstation(const std::shared_ptr<UiContext>& ctx);

void refresh_transport(const std::shared_ptr<UiContext>& ctx);
void toggle_transport(const std::shared_ptr<UiContext>& ctx);
void refresh_project(const std::shared_ptr<UiContext>& ctx, bool rebuild_order);
void project_command(const std::shared_ptr<UiContext>& ctx, std::string_view command);

/// Logs a failure and shows it to the user. The title names the operation that failed.
void show_error(const std::shared_ptr<UiContext>& ctx, std::string_view category,
                std::string_view log_message, std::string title, const std::string& message)
{
    const std::array fields{gridphonic::app::LogField{.key = "error", .value = message}};
    ctx->logger->error(category, log_message, fields);
    auto dialog = nk::Dialog::create(std::move(title), message);
    dialog->add_button("Close", nk::DialogResponse::Close);
    dialog->present(*ctx->window);
}

void show_project_error(const std::shared_ptr<UiContext>& ctx, const std::string& message)
{
    show_error(ctx, "project.ui", "project operation failed", "Project operation failed", message);
}

/// Left-hand status segments: transport state, playback backend and the fixed device format.
[[nodiscard]] std::vector<Segment> status_segments(const UiContext& ctx)
{
    const auto& p = ctx.palette;
    const auto font = mono(11.0F, nk::FontWeight::Regular);
    return {
        {ctx.controller->transport_playing() ? "Playing" : "Ready",
         sans(11.0F, nk::FontWeight::Medium), p.text_secondary},
        sep(p),
        {std::string{ctx.controller->playback_backend_name()}, font, p.text_tertiary},
        sep(p),
        {"48 kHz \xC2\xB7 256", font, p.text_tertiary},
        sep(p),
        {"0 xruns", font, p.text_tertiary},
    };
}

/// Makes the Play button and the status bar agree with the transport, whatever changed it.
void refresh_transport(const std::shared_ptr<UiContext>& ctx)
{
    const bool playing = ctx->controller->transport_playing();
    if (ctx->play_button) {
        ctx->play_button->set_active(playing);
        ctx->play_button->set_style(playing ? PushButton::Style::Primary
                                            : PushButton::Style::AccentOutline);
        ctx->play_button->set_text(playing ? "II" : "\xE2\x96\xB6");
    }
    if (ctx->status_bar) {
        ctx->status_bar->set_left(status_segments(*ctx));
    }
}

void toggle_transport(const std::shared_ptr<UiContext>& ctx)
{
    if (ctx->controller->transport_playing()) {
        ctx->controller->stop_transport();
    } else if (const auto result = ctx->controller->play_transport(); !result) {
        // Report the failure instead of leaving a "Playing" state with nothing playing.
        show_error(ctx, "ui.transport", "transport start failed", "Playback could not start",
                   result.error());
    }
    refresh_transport(ctx);
    log_action(*ctx->logger,
               ctx->controller->transport_playing() ? "transport.play" : "transport.stop");
}

void refresh_project(const std::shared_ptr<UiContext>& ctx, bool rebuild_order)
{
    refresh_transport(ctx);
    const auto& project = ctx->controller->project();
    const auto& order = project.order();
    if (ctx->selected_order >= order.size()) {
        ctx->selected_order = order.empty() ? 0 : order.size() - 1;
    }
    if (ctx->tracker) {
        ctx->tracker->set_pattern(order.empty() ? gridphonic::core::EntityId{}
                                                : order[ctx->selected_order]);
        ctx->tracker->set_editing_enabled(!ctx->busy);
    }
    const std::string title = project.metadata().title + (ctx->controller->dirty() ? " *" : "");
    ctx->window->set_title(title + " — Gridphonic");
    if (ctx->project_strip) {
        ctx->project_strip->set_left(
            {{title, mono(11.0F, nk::FontWeight::SemiBold), ctx->palette.text_primary},
             {ctx->controller->project_path().empty()
                  ? "Not saved"
                  : ctx->controller->project_path().filename().string(),
              mono(11.0F, nk::FontWeight::Regular), ctx->palette.text_tertiary}});
        ctx->project_strip->set_right(
            {{ctx->busy ? "File operation in progress…"
                        : "Pattern editing · Playback: metronome only",
              mono(10.0F, nk::FontWeight::Regular), ctx->palette.text_dim}});
    }
    if (ctx->undo_button) {
        ctx->undo_button->set_sensitive(!ctx->busy && ctx->controller->can_undo());
    }
    if (ctx->redo_button) {
        ctx->redo_button->set_sensitive(!ctx->busy && ctx->controller->can_redo());
    }
    if (ctx->tempo) {
        ctx->tempo->set_sensitive(!ctx->busy);
        ctx->tempo->set_value(project.tempo_map().tempo_changes().front().bpm.value);
    }
    if (!rebuild_order || !ctx->order_box) {
        return;
    }
    ctx->order_box->clear();
    const std::weak_ptr<UiContext> weak = ctx;
    for (std::size_t index = 0; index < order.size(); ++index) {
        const auto* pattern = project.find_pattern(order[index]);
        ListRow::Spec spec;
        spec.index = std::to_string(index);
        spec.primary = pattern ? pattern->name : "Missing pattern";
        spec.height = kOrderRow;
        auto row = ListRow::create(ctx->palette, spec);
        row->set_selected(index == ctx->selected_order);
        (void)row->on_clicked().connect([weak, index] {
            if (auto locked = weak.lock()) {
                locked->event_loop->post([weak, index] {
                    if (auto owner = weak.lock()) {
                        owner->selected_order = index;
                        refresh_project(owner, true);
                        owner->tracker->grab_focus();
                    }
                });
            }
        });
        ctx->order_box->append(row);
    }
}

void run_project_file(const std::shared_ptr<UiContext>& ctx, const std::filesystem::path& path,
                      bool save, std::function<void()> after = {})
{
    if (ctx->busy) {
        return;
    }
    ctx->busy = true;
    refresh_project(ctx, false);
    auto snapshot = ctx->controller->project();
    const auto revision = ctx->controller->revision();
    const std::weak_ptr<UiContext> weak = ctx;
    auto* loop = ctx->event_loop;
    ctx->file_worker = std::jthread([weak, loop, path = std::filesystem::path{path}, save, revision,
                                     snapshot = std::move(snapshot), after = std::move(after)] {
        std::expected<gridphonic::core::Project, std::string> loaded{
            std::unexpected{"not loading"}};
        std::expected<void, std::string> written;
        try {
            if (save) {
                written = gridphonic::app::write_project_file(path, snapshot);
            } else {
                loaded = gridphonic::app::read_project_file(path);
            }
        } catch (const std::exception& error) {
            if (save) {
                written = std::unexpected{std::string{error.what()}};
            } else {
                loaded = std::unexpected{std::string{error.what()}};
            }
        }
        loop->post([weak, path = std::filesystem::path{path}, save, revision,
                    loaded = std::move(loaded), written = std::move(written), after]() mutable {
            auto locked = weak.lock();
            if (!locked) {
                return;
            }
            locked->busy = false;
            std::expected<void, std::string> result;
            if (save) {
                result = written;
                if (result) {
                    locked->controller->accept_save(path, revision);
                }
            } else if (!loaded) {
                result = std::unexpected{loaded.error()};
            } else if (locked->controller->revision() != revision) {
                result = std::unexpected{"project changed while opening file"};
            } else {
                result = locked->controller->adopt_project(std::move(*loaded), path);
                locked->selected_order = 0;
            }
            refresh_project(locked, !save);
            if (!result) {
                show_project_error(locked, result.error());
            } else {
                locked->tracker->grab_focus();
                if (after) {
                    after();
                }
            }
        });
    });
}

void choose_project_path(const std::shared_ptr<UiContext>& ctx, bool save,
                         std::function<void()> after = {})
{
    auto dialog = nk::Dialog::create(save ? "Save project as" : "Open project",
                                     "Enter the full .gridphonic file path");
    dialog->set_minimum_panel_width(520.0F);
    auto field = nk::TextField::create(
        ctx->controller->project_path().empty()
            ? (std::filesystem::current_path() / "Untitled.gridphonic").string()
            : ctx->controller->project_path().string());
    field->ensure_accessible().set_name("Project file path");
    dialog->set_content(field);
    dialog->add_button("Cancel", nk::DialogResponse::Cancel);
    dialog->add_button(save ? "Save" : "Open", nk::DialogResponse::Accept);
    const std::weak_ptr<UiContext> weak = ctx;
    (void)dialog->on_response().connect(
        [weak, field, save, after = std::move(after)](nk::DialogResponse response) {
            if (response != nk::DialogResponse::Accept) {
                return;
            }
            const auto locked = weak.lock();
            if (!locked) {
                return;
            }
            const std::filesystem::path path{std::string{field->text()}};
            if (path.empty()) {
                show_project_error(locked, "Enter a project file path");
                return;
            }
            std::error_code error;
            if (save && std::filesystem::exists(path, error)) {
                auto confirm = nk::Dialog::create("Replace project?", path.string());
                confirm->add_button("Cancel", nk::DialogResponse::Cancel);
                confirm->add_button("Replace", nk::DialogResponse::Accept);
                (void)confirm->on_response().connect(
                    [weak, path = std::filesystem::path{path}, after](nk::DialogResponse answer) {
                        if (answer == nk::DialogResponse::Accept) {
                            if (auto owner = weak.lock()) {
                                run_project_file(owner, path, true, after);
                            }
                        }
                    });
                confirm->present(*locked->window);
            } else {
                run_project_file(locked, path, save, after);
            }
        });
    dialog->present(*ctx->window);
    field->grab_focus();
    field->select_all();
}

void with_saved_project(const std::shared_ptr<UiContext>& ctx, std::function<void()> action)
{
    if (ctx->busy) {
        return;
    }
    if (!ctx->controller->dirty()) {
        action();
        return;
    }
    auto dialog = nk::Dialog::create("Unsaved changes", "Save your project before continuing?");
    dialog->add_button("Cancel", nk::DialogResponse::Cancel);
    dialog->add_button("Discard", nk::DialogResponse::Custom);
    dialog->add_button("Save", nk::DialogResponse::Accept);
    const std::weak_ptr<UiContext> weak = ctx;
    (void)dialog->on_response().connect(
        [weak, action = std::move(action)](nk::DialogResponse response) {
            if (auto locked = weak.lock()) {
                if (response == nk::DialogResponse::Custom) {
                    action();
                } else if (response == nk::DialogResponse::Accept) {
                    if (locked->controller->project_path().empty()) {
                        choose_project_path(locked, true, action);
                    } else {
                        run_project_file(locked, locked->controller->project_path(), true, action);
                    }
                }
            }
        });
    dialog->present(*ctx->window);
}

void project_command(const std::shared_ptr<UiContext>& ctx, std::string_view command)
{
    if (ctx->busy) {
        return;
    }
    if (command == "new") {
        with_saved_project(ctx, [ctx] {
            auto result = ctx->controller->new_project("Untitled");
            if (!result) {
                show_project_error(ctx, result.error());
            }
            ctx->selected_order = 0;
            refresh_project(ctx, true);
        });
    } else if (command == "open") {
        with_saved_project(ctx, [ctx] { choose_project_path(ctx, false); });
    } else if (command == "save_as" ||
               (command == "save" && ctx->controller->project_path().empty())) {
        choose_project_path(ctx, true);
    } else if (command == "save") {
        run_project_file(ctx, ctx->controller->project_path(), true);
    } else if (command == "undo" || command == "redo") {
        if (command == "undo") {
            (void)ctx->controller->undo();
        } else {
            (void)ctx->controller->redo();
        }
        refresh_project(ctx, true);
        ctx->tracker->grab_focus();
    } else if (command == "pattern") {
        auto result = ctx->controller->create_pattern(
            "Pattern " + std::to_string(ctx->controller->project().patterns().size() + 1));
        if (!result) {
            show_project_error(ctx, result.error());
            return;
        }
        ctx->selected_order = ctx->controller->project().order().size() - 1;
        refresh_project(ctx, true);
        ctx->tracker->grab_focus();
    } else if (command == "repeat" || command == "remove" || command == "up" || command == "down") {
        auto order = ctx->controller->project().order();
        if (ctx->selected_order >= order.size()) {
            return;
        }
        if (command == "repeat") {
            order.insert(order.begin() + static_cast<std::ptrdiff_t>(ctx->selected_order),
                         order[ctx->selected_order]);
        } else if (command == "remove") {
            order.erase(order.begin() + static_cast<std::ptrdiff_t>(ctx->selected_order));
        } else if (command == "up" && ctx->selected_order > 0) {
            std::swap(order[ctx->selected_order], order[ctx->selected_order - 1]);
            --ctx->selected_order;
        } else if (command == "down" && ctx->selected_order + 1 < order.size()) {
            std::swap(order[ctx->selected_order], order[ctx->selected_order + 1]);
            ++ctx->selected_order;
        }
        auto result = ctx->controller->set_order(std::move(order));
        if (!result) {
            show_project_error(ctx, result.error());
        }
        refresh_project(ctx, true);
    }
}

class WorkstationRoot final : public Box
{
  public:
    explicit WorkstationRoot(std::weak_ptr<UiContext> context) : context_(std::move(context))
    {
        auto layout = std::make_unique<nk::BoxLayout>(nk::Orientation::Vertical);
        layout->set_spacing(0.0F);
        set_layout_manager(std::move(layout));
    }
    bool handle_key_event(const nk::KeyEvent& event) override
    {
        if (event.type != nk::KeyEvent::Type::Press) {
            return false;
        }
        auto ctx = context_.lock();
        if (!ctx) {
            return false;
        }
        // Space is play/stop. A dialog's text field consumes the spaces typed into it, so this
        // only sees a Space that reached the main window.
        if (event.key == nk::KeyCode::Space &&
            (event.modifiers & (nk::Modifiers::Ctrl | nk::Modifiers::Super | nk::Modifiers::Alt |
                                nk::Modifiers::Shift)) == nk::Modifiers::None) {
            toggle_transport(ctx);
            return true;
        }
        const bool shift = (event.modifiers & nk::Modifiers::Shift) != nk::Modifiers::None;
        if ((event.modifiers & (nk::Modifiers::Ctrl | nk::Modifiers::Super)) !=
            nk::Modifiers::None) {
            switch (event.key) {
            case nk::KeyCode::N:
                project_command(ctx, "new");
                return true;
            case nk::KeyCode::O:
                project_command(ctx, "open");
                return true;
            case nk::KeyCode::S:
                project_command(ctx, shift ? "save_as" : "save");
                return true;
            case nk::KeyCode::Z:
                project_command(ctx, shift ? "redo" : "undo");
                return true;
            case nk::KeyCode::Y:
                project_command(ctx, "redo");
                return true;
            default:
                return false;
            }
        }
        return false;
    }

  private:
    std::weak_ptr<UiContext> context_;
};

// --- Titlebar ---------------------------------------------------------------

[[nodiscard]] std::shared_ptr<nk::Widget> build_titlebar(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto bar = Box::horizontal(8.0F);
    bar->background(p.bg_titlebar).bottom_hairline(p.border_hairline).fixed_height(kTitlebar);
    bar->set_padding(nk::Insets::symmetric(0.0F, 12.0F));
    bar->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    bar->ensure_accessible().set_role(nk::AccessibleRole::Window);
    bar->ensure_accessible().set_name("Gridphonic");

    bar->append(GlyphBox::create(p, 15.0F));
    auto title = StripWidget::create(p, kTitlebar, nk::Color{0, 0, 0, 0});
    title->pad(2.0F).left({"Gridphonic", sans(11.5F, nk::FontWeight::SemiBold), p.text_primary});
    title->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    bar->append(title);

    auto prefs = PushButton::create(p, "Preferences", PushButton::Style::Ghost);
    prefs->set_fixed_height(22.0F);
    (void)prefs->on_clicked().connect([ctx] { open_preferences(ctx); });
    bar->append(prefs);
    return bar;
}

// --- Toolbar / transport ----------------------------------------------------

[[nodiscard]] std::shared_ptr<nk::Widget> build_toolbar(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto bar = Box::horizontal(8.0F);
    bar->background(p.bg_toolbar).bottom_hairline(p.border_hairline).fixed_height(kToolbar);
    bar->set_padding(nk::Insets::symmetric(0.0F, 12.0F));
    bar->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    bar->ensure_accessible().set_role(nk::AccessibleRole::Toolbar);
    bar->ensure_accessible().set_name("Transport");

    auto add = [&](std::shared_ptr<nk::Widget> w) { bar->append(std::move(w)); };

    auto new_btn = PushButton::create(p, "New");
    auto open_btn = PushButton::create(p, "Open");
    auto save_btn = PushButton::create(p, "Save");
    (void)new_btn->on_clicked().connect([ctx] { project_command(ctx, "new"); });
    (void)open_btn->on_clicked().connect([ctx] { project_command(ctx, "open"); });
    (void)save_btn->on_clicked().connect([ctx] { project_command(ctx, "save"); });
    add(new_btn);
    add(open_btn);
    add(save_btn);
    for (const auto& [label, command] : std::array<std::pair<const char*, const char*>, 3>{
             {{"Save As", "save_as"}, {"Undo", "undo"}, {"Redo", "redo"}}}) {
        auto button = PushButton::create(p, label);
        const std::weak_ptr<UiContext> weak_context = ctx;
        (void)button->on_clicked().connect([weak_context, command] {
            if (auto owner = weak_context.lock()) {
                project_command(owner, command);
            }
        });
        if (std::string_view{command} == "undo") {
            ctx->undo_button = button;
        }
        if (std::string_view{command} == "redo") {
            ctx->redo_button = button;
        }
        add(button);
    }
    add(Hairline::create(nk::Orientation::Vertical, p.border_hairline));

    auto play = PushButton::create(p, "\xE2\x96\xB6", PushButton::Style::AccentOutline, true);
    auto stop = PushButton::create(p, "\xE2\x96\xA0", PushButton::Style::Raised, true);
    auto loop = PushButton::create(p, "\xE2\x86\xBB", PushButton::Style::Toggle, true);
    loop->set_active(true);
    play->ensure_accessible().set_name("Play");
    stop->ensure_accessible().set_name("Stop");
    loop->ensure_accessible().set_name("Loop");
    ctx->play_button = play;

    // A slot lives inside its widget, so it must not hold a strong reference to that widget or
    // to anything that owns it; otherwise the widget could never be destroyed.
    const std::weak_ptr<UiContext> transport_context = ctx;
    (void)play->on_clicked().connect([transport_context] {
        if (auto locked = transport_context.lock()) {
            toggle_transport(locked);
        }
    });
    (void)stop->on_clicked().connect([transport_context] {
        if (auto locked = transport_context.lock()) {
            locked->controller->stop_transport();
            refresh_transport(locked);
            log_action(*locked->logger, "transport.stop");
        }
    });
    const std::weak_ptr<PushButton> loop_button = loop;
    (void)loop->on_clicked().connect([transport_context, loop_button] {
        const auto locked = transport_context.lock();
        const auto button = loop_button.lock();
        if (locked != nullptr && button != nullptr) {
            button->set_active(!button->active());
            log_action(*locked->logger, "transport.loop");
        }
    });
    add(play);
    add(stop);
    add(loop);
    add(Hairline::create(nk::Orientation::Vertical, p.border_hairline));

    auto bpm_label = StripWidget::create(p, kToolbar, nk::Color{0, 0, 0, 0});
    bpm_label->pad(2.0F).left({"BPM", sans(10.5F, nk::FontWeight::SemiBold), p.text_tertiary});
    bpm_label->fixed_width(34.0F);
    add(bpm_label);
    ctx->tempo = nk::SpinButton::create();
    ctx->tempo->set_range(1.0, 1000.0);
    ctx->tempo->set_precision(1);
    ctx->tempo->set_value(ctx->controller->project().tempo_map().tempo_changes().front().bpm.value);
    ctx->tempo->ensure_accessible().set_name("Tempo BPM");
    const std::weak_ptr<UiContext> weak = ctx;
    (void)ctx->tempo->on_value_changed().connect([weak](double value) {
        if (auto locked = weak.lock(); locked && !locked->busy) {
            auto result = locked->controller->set_tempo(gridphonic::core::TempoBpm{value});
            if (!result) {
                show_project_error(locked, result.error());
            }
            refresh_project(locked, false);
        }
    });
    add(ctx->tempo);

    auto spacer = Box::horizontal();
    spacer->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    add(spacer);

    auto render = PushButton::create(p, "Render WAV", PushButton::Style::AccentOutline);
    (void)render->on_clicked().connect([ctx] {
        log_action(*ctx->logger, "render.wav");
        open_export(ctx);
    });
    add(render);
    return bar;
}

// --- Project strip ----------------------------------------------------------

[[nodiscard]] std::shared_ptr<nk::Widget> build_project_strip(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto strip = StripWidget::create(p, kProjectStrip, p.bg_panel);
    strip->pad(12.0F).bottom_hairline(p.border_hairline);
    ctx->project_strip = strip;
    strip->ensure_accessible().set_role(nk::AccessibleRole::Status);
    strip->ensure_accessible().set_name("Project status");
    return strip;
}

// --- Left sidebar: song order + instruments ---------------------------------

/// Wire mutual-exclusive selection across a set of ListRows that share one parent.
void wire_selection(const std::shared_ptr<std::vector<std::shared_ptr<ListRow>>>& rows)
{
    for (const auto& row : *rows) {
        // The slot is stored inside the row, so it holds only a weak reference to it and finds
        // its siblings through the parent instead of keeping them alive itself.
        const std::weak_ptr<ListRow> weak_row = row;
        (void)row->on_clicked().connect([weak_row] {
            const auto clicked = weak_row.lock();
            if (clicked == nullptr || clicked->parent() == nullptr) {
                return;
            }
            for (const auto& sibling : clicked->parent()->children()) {
                if (auto* list_row = dynamic_cast<ListRow*>(sibling.get())) {
                    list_row->set_selected(list_row == clicked.get());
                }
            }
        });
    }
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_left_sidebar(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto side = Box::vertical(0.0F);
    side->background(p.bg_panel).fixed_width(kLeftSidebar);
    side->set_vertical_size_policy(nk::SizePolicy::Expanding);
    side->ensure_accessible().set_role(nk::AccessibleRole::None);

    side->append(section_header(p, "SONG ORDER", ""));
    auto controls = Box::horizontal(4.0F);
    for (const auto& [label, command] : std::array<std::pair<const char*, const char*>, 2>{
             {{"+ Pattern", "pattern"}, {"Repeat", "repeat"}}}) {
        auto button = PushButton::create(p, label);
        const std::weak_ptr<UiContext> weak_context = ctx;
        (void)button->on_clicked().connect([weak_context, command] {
            if (auto owner = weak_context.lock()) {
                project_command(owner, command);
            }
        });
        controls->append(button);
    }
    side->append(controls);
    auto arrange = Box::horizontal(4.0F);
    for (const auto& [label, command] : std::array<std::pair<const char*, const char*>, 3>{
             {{"Up", "up"}, {"Down", "down"}, {"Remove", "remove"}}}) {
        auto button = PushButton::create(p, label);
        const std::weak_ptr<UiContext> weak_context = ctx;
        (void)button->on_clicked().connect([weak_context, command] {
            if (auto owner = weak_context.lock()) {
                project_command(owner, command);
            }
        });
        arrange->append(button);
    }
    side->append(arrange);
    ctx->order_box = Box::vertical(0.0F);
    ctx->order_box->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    ctx->order_box->ensure_accessible().set_role(nk::AccessibleRole::List);
    ctx->order_box->ensure_accessible().set_name("Song order");
    auto order_scroll = nk::ScrollArea::create();
    order_scroll->set_h_scroll_policy(nk::ScrollPolicy::Never);
    order_scroll->set_content(ctx->order_box);
    order_scroll->set_vertical_size_policy(nk::SizePolicy::Expanding);
    auto order_frame = Box::vertical(0.0F);
    order_frame->fixed_height(154.0F);
    order_frame->append(order_scroll);
    side->append(order_frame);

    side->append(Hairline::create(nk::Orientation::Horizontal, p.border_hairline));
    side->append(section_header(p, "INSTRUMENTS", "08"));
    auto insts = Box::vertical(0.0F);
    insts->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    insts->set_vertical_size_policy(nk::SizePolicy::Expanding);
    insts->ensure_accessible().set_role(nk::AccessibleRole::List);
    insts->ensure_accessible().set_name("Instruments");
    auto inst_rows = std::make_shared<std::vector<std::shared_ptr<ListRow>>>();
    struct Inst
    {
        const char* index;
        const char* name;
        const char* kind;
        bool syn;
    };
    const std::array<Inst, 8> inst_data{{{"01", "Kick 909", "SMP", false},
                                         {"02", "Snare Rim", "SMP", false},
                                         {"03", "Hat Closed", "SMP", false},
                                         {"04", "Sub Bass", "SYN", true},
                                         {"05", "Reese Bass", "SYN", true},
                                         {"06", "Chord Pad", "SYN", true},
                                         {"07", "Lead Saw", "SYN", true},
                                         {"08", "FX Riser", "SMP", false}}};
    for (const auto& e : inst_data) {
        ListRow::Spec spec;
        spec.index = e.index;
        spec.primary = e.name;
        spec.badge = e.kind;
        spec.badge_accent = e.syn;
        spec.height = kInstRow;
        auto row = ListRow::create(p, spec);
        inst_rows->push_back(row);
        insts->append(row);
    }
    (*inst_rows)[3]->set_selected(true);
    wire_selection(inst_rows);
    side->append(insts);

    auto footer = Box::horizontal(8.0F);
    footer->top_hairline(p.border_hairline).fixed_height(40.0F);
    footer->set_padding(nk::Insets::symmetric(7.0F, 10.0F));
    footer->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    footer->append(PushButton::create(p, "+ Add"));
    footer->append(PushButton::create(p, "Assign \xE2\x96\xB8"));
    side->append(footer);
    return side;
}

// --- Center: editors --------------------------------------------------------

[[nodiscard]] std::shared_ptr<nk::Widget> build_piano_pane(const Palette& p)
{
    auto pane = Box::vertical(0.0F);
    pane->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    pane->set_vertical_size_policy(nk::SizePolicy::Expanding);

    auto toolbar = StripWidget::create(p, 30.0F, p.bg_titlebar);
    toolbar->pad(12.0F).bottom_hairline(p.border_hairline);
    const auto f = mono(10.5F, nk::FontWeight::Regular);
    toolbar->left({"Snap 1/16", f, p.text_tertiary});
    toolbar->left(sep(p));
    toolbar->left({"Grid 4/4", f, p.text_tertiary});
    toolbar->left(sep(p));
    toolbar->left({"Len 1 bar", f, p.text_tertiary});
    toolbar->left(sep(p));
    toolbar->left({"Vel 100", f, p.text_tertiary});
    toolbar->right({"Zoom \xE2\x8A\x9F \xE2\x8A\x9E", f, p.text_dim});
    pane->append(toolbar);
    pane->append(PianoRoll::create(p));
    return pane;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_center(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto center = Box::vertical(0.0F);
    center->background(p.bg_window);
    center->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    center->set_vertical_size_policy(nk::SizePolicy::Expanding);

    // Tab bar row.
    auto tab_row = Box::horizontal(0.0F);
    tab_row->background(p.bg_titlebar).bottom_hairline(p.border_hairline).fixed_height(kTabBar);
    tab_row->set_padding(nk::Insets::symmetric(0.0F, 8.0F));
    tab_row->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto tabs = TabStrip::create(p, {"Tracker", "Piano Roll", "Automation"});
    tab_row->append(tabs);
    auto tab_status = StripWidget::create(p, kTabBar, nk::Color{0, 0, 0, 0});
    tab_status->pad(8.0F).lead_dot(p.accent);
    tab_status->fixed_width(220.0F);
    const auto sf = mono(10.5F, nk::FontWeight::Regular);
    tab_status->left({"Enter: edit", sf, p.text_dim});
    tab_status->left(sep(p));
    tab_status->left({"STEP 1", sf, p.text_dim});
    tab_status->left(sep(p));
    tab_status->left({"Z-M", sf, p.accent});
    tab_row->append(tab_status);
    center->append(tab_row);

    // Editor body (visibility-swapped panes).
    auto body = Box::vertical(0.0F);
    body->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    body->set_vertical_size_policy(nk::SizePolicy::Expanding);
    auto tracker = TrackerGrid::create(p, *ctx->controller);
    ctx->tracker = tracker;
    const std::weak_ptr<UiContext> weak = ctx;
    (void)tracker->on_edited().connect([weak] {
        if (auto locked = weak.lock()) {
            refresh_project(locked, false);
        }
    });
    auto piano = build_piano_pane(p);
    piano->set_visible(false);
    auto automation = StripWidget::create(p, 40.0F, p.bg_grid);
    automation->pad(16.0F).left(
        {"Automation lane \xE2\x80\x94 Volume \xC2\xB7 -3.0 dB \xE2\x86\x92 0.0 dB",
         mono(11.0F, nk::FontWeight::Regular), p.text_dim});
    automation->set_visible(false);
    automation->set_vertical_size_policy(nk::SizePolicy::Expanding);

    if (ctx->status_bar) {
        auto status = ctx->status_bar;
        auto pal = p;
        (void)tracker->on_selection_changed().connect([status, pal](const std::string& s) {
            status->set_right({{"Sel: " + s, mono(11.0F, nk::FontWeight::Regular), pal.text_dim}});
        });
    }

    (void)tabs->on_selection_changed().connect([tracker, piano, automation](int index) {
        tracker->set_visible(index == 0);
        piano->set_visible(index == 1);
        automation->set_visible(index == 2);
    });
    body->append(tracker);
    body->append(piano);
    body->append(automation);
    center->append(body);

    // Render strip.
    auto render = Box::horizontal(10.0F);
    render->background(p.bg_panel).top_hairline(p.border_hairline).fixed_height(kRenderStrip);
    render->set_padding(nk::Insets::symmetric(0.0F, 12.0F));
    render->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto export_btn = PushButton::create(p, "\xE2\x86\x93 Export", PushButton::Style::Primary);
    (void)export_btn->on_clicked().connect([ctx] { open_export(ctx); });
    render->append(export_btn);
    auto progress = ProgressBarW::create(p);
    progress->set_fraction(0.0F);
    progress->ensure_accessible().set_name("Render progress");
    render->append(progress);
    auto chips = StripWidget::create(p, kRenderStrip, nk::Color{0, 0, 0, 0});
    chips->fixed_width(230.0F);
    const auto cf = mono(10.0F, nk::FontWeight::SemiBold);
    chips->left({"Idle", sans(11.0F, nk::FontWeight::Medium), p.text_tertiary});
    chips->right({"TPDF off", cf, p.text_dim});
    chips->right(sep(p));
    chips->right({"Float 32-bit", cf, p.text_dim});
    render->append(chips);
    center->append(render);
    return center;
}

// --- Mixer ------------------------------------------------------------------

[[nodiscard]] std::shared_ptr<nk::Widget> build_mixer(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto panel = Box::vertical(0.0F);
    panel->background(p.bg_panel).fixed_width(kMixer);
    panel->set_vertical_size_policy(nk::SizePolicy::Expanding);
    panel->append(section_header(p, "MIXER", ""));

    auto strips = Box::horizontal(6.0F);
    strips->set_padding(nk::Insets::symmetric(10.0F, 10.0F));
    strips->set_horizontal_size_policy(nk::SizePolicy::Expanding);

    const std::array<MixerStrip::Config, 5> cfgs{{
        {"Drums", 0.82F, 0.0F, "-3.0", "C", false, false, false},
        {"Bass", 0.63F, 0.0F, "-6.0", "C", false, false, false},
        {"Chord", 0.0F, 0.0F, "-8.5", "L20", true, false, false},
        {"Lead", 0.72F, 0.0F, "-4.0", "R15", false, true, false},
        {"Master", 0.76F, 0.70F, "-2.0", "", false, false, true},
    }};
    for (const auto& cfg : cfgs) {
        strips->append(MixerStrip::create(p, cfg));
    }
    panel->append(strips);

    auto spacer = Box::vertical();
    spacer->set_vertical_size_policy(nk::SizePolicy::Expanding);
    panel->append(spacer);
    return panel;
}

// --- Status bar -------------------------------------------------------------

[[nodiscard]] std::shared_ptr<StripWidget> build_status_bar(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto bar = StripWidget::create(p, kStatusBar, p.bg_panel);
    bar->pad(12.0F).top_hairline(p.border_hairline).lead_dot(p.state_ok);
    bar->set_left(status_segments(*ctx));
    bar->right({"Sel: CH4 \xC2\xB7 Row 06 \xC2\xB7 C-5 06 48 A08",
                mono(11.0F, nk::FontWeight::Regular), p.text_dim});
    bar->ensure_accessible().set_role(nk::AccessibleRole::Status);
    bar->ensure_accessible().set_name("Application status");
    return bar;
}

// --- Root -------------------------------------------------------------------

[[nodiscard]] std::shared_ptr<nk::Widget> build_workstation(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    ctx->status_bar = build_status_bar(ctx);

    auto center_split = nk::SplitView::create(nk::Orientation::Horizontal);
    center_split->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    center_split->set_vertical_size_policy(nk::SizePolicy::Expanding);
    center_split->set_start_child(build_center(ctx));
    center_split->set_end_child(build_mixer(ctx));
    center_split->set_position(0.689F);
    center_split->set_min_start_size(360.0F);
    center_split->set_min_end_size(kMixer);

    auto workspace = nk::SplitView::create(nk::Orientation::Horizontal);
    workspace->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    workspace->set_vertical_size_policy(nk::SizePolicy::Expanding);
    workspace->set_start_child(build_left_sidebar(ctx));
    workspace->set_end_child(center_split);
    workspace->set_position(0.206F);
    workspace->set_min_start_size(kLeftSidebar);
    workspace->set_min_end_size(680.0F);

    auto root = std::make_shared<WorkstationRoot>(ctx);
    root->background(p.bg_window);
    root->set_debug_name("gridphonic.main_window");
    root->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    root->set_vertical_size_policy(nk::SizePolicy::Expanding);
    root->ensure_accessible().set_role(nk::AccessibleRole::Window);
    root->ensure_accessible().set_name("Gridphonic main window");
    root->append(build_titlebar(ctx));
    root->append(build_toolbar(ctx));
    root->append(build_project_strip(ctx));
    root->append(workspace);
    root->append(ctx->status_bar);
    refresh_project(ctx, true);
    return root;
}

// --- Dialogs ----------------------------------------------------------------

void open_export(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto dialog = nk::Dialog::create("Render to WAV", "Offline render \xC2\xB7 gridphonic-render");
    dialog->set_minimum_panel_width(440.0F);

    auto body = Box::vertical(14.0F);
    body->background(p.bg_surface);
    body->set_padding(nk::Insets::uniform(18.0F));
    body->set_horizontal_size_policy(nk::SizePolicy::Expanding);

    // Destination.
    auto dest_group = Box::vertical(6.0F);
    dest_group->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    dest_group->append(field_label(p, "Destination"));
    auto dest_row = Box::horizontal(8.0F);
    dest_row->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto path = StripWidget::create(p, 28.0F, p.bg_input);
    path->pad(10.0F).left(
        {"~/Music/demo.wav", mono(11.0F, nk::FontWeight::Regular), p.text_secondary});
    path->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    dest_row->append(path);
    dest_row->append(PushButton::create(p, "Browse\xE2\x80\xA6"));
    dest_group->append(dest_row);
    auto hint = StripWidget::create(p, 16.0F, nk::Color{0, 0, 0, 0});
    hint->pad(0.0F).left(
        {"\xE2\x9A\xA0 App-owned path entry \xE2\x80\x94 native save dialog not yet in toolkit",
         sans(10.0F, nk::FontWeight::Regular), p.text_dim});
    dest_group->append(hint);
    body->append(dest_group);

    // Format.
    auto fmt_group = Box::vertical(6.0F);
    fmt_group->append(field_label(p, "Format"));
    auto fmt = nk::SegmentedControl::create();
    fmt->set_segments({"Float 32", "Int 24", "Int 16"});
    fmt->set_selected_index(0);
    fmt->ensure_accessible().set_name("Sample format");
    fmt_group->append(fmt);
    body->append(fmt_group);

    // Sample rate + range columns.
    auto cols = Box::horizontal(14.0F);
    cols->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto rate_col = Box::vertical(6.0F);
    rate_col->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    rate_col->append(field_label(p, "Sample rate"));
    auto rate = nk::ComboBox::create();
    rate->set_items({"44.1 kHz", "48 kHz", "96 kHz"});
    rate->set_selected_index(1);
    rate->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    rate_col->append(rate);
    cols->append(rate_col);
    auto range_col = Box::vertical(6.0F);
    range_col->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    range_col->append(field_label(p, "Range"));
    auto range = nk::ComboBox::create();
    range->set_items({"Whole song", "Selection", "Loop"});
    range->set_selected_index(0);
    range->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    range_col->append(range);
    cols->append(range_col);
    body->append(cols);

    // TPDF dither.
    auto dither_row = Box::horizontal(8.0F);
    dither_row->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto dither_labels = Box::vertical(2.0F);
    dither_labels->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    dither_labels->append(field_label(p, "TPDF dither"));
    auto dsub = StripWidget::create(p, 14.0F, nk::Color{0, 0, 0, 0});
    dsub->pad(0.0F).left(
        {"Recommended for Int 16/24", sans(10.0F, nk::FontWeight::Regular), p.text_dim});
    dither_labels->append(dsub);
    dither_row->append(dither_labels);
    auto dither = nk::Switch::create();
    dither->set_active(false);
    dither->ensure_accessible().set_name("TPDF dither");
    dither_row->append(dither);
    body->append(dither_row);

    // Progress card.
    auto card = Box::vertical(8.0F);
    card->background(p.bg_input).border(p.border_hairline, 1.0F, 6.0F);
    card->set_padding(nk::Insets::uniform(12.0F));
    card->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    auto prog_label = StripWidget::create(p, 16.0F, nk::Color{0, 0, 0, 0});
    prog_label->pad(0.0F).left({"Rendering\xE2\x80\xA6 \xC2\xB7 63% \xC2\xB7 04:12 / 06:38",
                                mono(10.5F, nk::FontWeight::Regular), p.text_secondary});
    card->append(prog_label);
    auto card_prog = ProgressBarW::create(p, 8.0F);
    card_prog->set_fraction(0.63F);
    card_prog->ensure_accessible().set_name("Render progress");
    card->append(card_prog);
    body->append(card);

    dialog->set_content(body);
    dialog->add_button("Cancel", nk::DialogResponse::Cancel);
    dialog->add_button("Export", nk::DialogResponse::Accept);
    // The window owns a presented dialog until it closes, so nothing else has to keep it alive.
    (void)dialog->on_response().connect([ctx](nk::DialogResponse response) {
        log_action(*ctx->logger,
                   response == nk::DialogResponse::Accept ? "export.accept" : "export.cancel");
    });
    dialog->present(*ctx->window);
}

void open_preferences(const std::shared_ptr<UiContext>& ctx)
{
    const auto& p = ctx->palette;
    auto dialog = nk::Dialog::create("Preferences");
    dialog->set_minimum_panel_width(600.0F);

    auto body = Box::horizontal(0.0F);
    body->background(p.bg_surface);
    body->set_horizontal_size_policy(nk::SizePolicy::Expanding);

    // Left nav.
    auto nav = Box::vertical(0.0F);
    nav->background(p.bg_panel).fixed_width(150.0F);
    nav->set_padding(nk::Insets::symmetric(8.0F, 0.0F));
    auto nav_rows = std::make_shared<std::vector<std::shared_ptr<ListRow>>>();
    const std::array<const char*, 4> nav_items{"Audio", "MIDI", "Appearance", "Editor"};
    for (const char* item : nav_items) {
        ListRow::Spec spec;
        spec.primary = item;
        spec.height = 28.0F;
        auto row = ListRow::create(p, spec);
        nav_rows->push_back(row);
        nav->append(row);
    }
    (*nav_rows)[2]->set_selected(true);
    wire_selection(nav_rows);
    body->append(nav);

    // Right panel (Appearance).
    auto panel = Box::vertical(14.0F);
    panel->set_padding(nk::Insets::uniform(18.0F));
    panel->set_horizontal_size_policy(nk::SizePolicy::Expanding);

    auto scheme_group = Box::vertical(6.0F);
    scheme_group->append(field_label(p, "Color scheme"));
    auto scheme = nk::SegmentedControl::create();
    scheme->set_segments({"Dark", "Light", "System"});
    scheme->set_selected_index(static_cast<int>(ctx->scheme_mode));
    scheme->ensure_accessible().set_name("Color scheme");
    (void)scheme->on_selection_changed().connect(
        [ctx](int index) { ctx->set_scheme(static_cast<SchemeMode>(index)); });
    scheme_group->append(scheme);
    panel->append(scheme_group);

    auto density_group = Box::vertical(6.0F);
    density_group->append(field_label(p, "Density"));
    auto density = nk::SegmentedControl::create();
    density->set_segments({"Compact", "Standard", "Comfortable"});
    density->set_selected_index(0);
    density->ensure_accessible().set_name("Density");
    density_group->append(density);
    panel->append(density_group);

    auto accent_group = Box::vertical(6.0F);
    accent_group->append(field_label(p, "Accent"));
    auto swatches = Box::horizontal(8.0F);
    const std::array<nk::Color, 4> accents{p.accent, nk::Color::from_rgb(0x4a, 0xa8, 0xff),
                                           nk::Color::from_rgb(0xe0, 0xa5, 0x4a),
                                           nk::Color::from_rgb(0x4f, 0xd6, 0x7f)};
    for (const auto& c : accents) {
        auto well = nk::ColorWell::create(c);
        well->ensure_accessible().set_name("Accent color");
        swatches->append(well);
    }
    accent_group->append(swatches);
    panel->append(accent_group);

    auto motion_row = Box::horizontal(8.0F);
    motion_row->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    motion_row->append(field_label(p, "Reduced motion"));
    auto motion_spacer = Box::horizontal();
    motion_spacer->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    motion_row->append(motion_spacer);
    auto motion = nk::Switch::create();
    motion->set_active(false);
    motion->ensure_accessible().set_name("Reduced motion");
    motion_row->append(motion);
    panel->append(motion_row);

    auto contrast_row = Box::horizontal(8.0F);
    contrast_row->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    contrast_row->append(field_label(p, "High contrast"));
    auto contrast_spacer = Box::horizontal();
    contrast_spacer->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    contrast_row->append(contrast_spacer);
    auto contrast = nk::Switch::create();
    contrast->set_active(true);
    contrast->ensure_accessible().set_name("High contrast");
    contrast_row->append(contrast);
    panel->append(contrast_row);

    body->append(panel);
    dialog->set_content(body);
    dialog->add_button("Done", nk::DialogResponse::Accept);
    dialog->present(*ctx->window);
}

// --- Runtime ----------------------------------------------------------------

[[nodiscard]] bool has_argument(std::span<char*> args, std::string_view expected)
{
    for (char* arg : args) {
        if (arg != nullptr && std::string_view{arg} == expected) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::string_view argument_value(std::span<char*> args, std::string_view option)
{
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] != nullptr && std::string_view{args[i]} == option && args[i + 1] != nullptr) {
            return args[i + 1];
        }
    }
    return {};
}

int run_frontend(int argc, char** argv, gridphonic::app::AppController& controller,
                 gridphonic::app::IApplicationLogger& logger)
{
    const auto arguments = std::span<char*>{argv, static_cast<std::size_t>(argc)};
    const bool smoke = has_argument(arguments, "--smoke");
    const std::string_view screenshot_path = argument_value(arguments, "--screenshot");
    {
        const std::array fields{
            gridphonic::app::LogField{.key = "frontend", .value = "nodalkit"},
            gridphonic::app::LogField{.key = "smoke", .value = smoke ? "true" : "false"}};
        logger.info("app.lifecycle", "frontend starting", fields);
    }

    nk::Application application(argc, argv);
    nk::Window window({.title = "Gridphonic", .width = 1280, .height = 820});

    auto ctx = std::make_shared<UiContext>();
    // Scheme precedence: explicit --dark/--light flags, else follow the OS
    // appearance and keep following it live (system-preferences observation).
    ctx->scheme_mode = has_argument(arguments, "--dark")    ? SchemeMode::Dark
                       : has_argument(arguments, "--light") ? SchemeMode::Light
                                                            : SchemeMode::System;
    ctx->palette = scheme_resolves_dark(application, ctx->scheme_mode) ? make_dark_palette()
                                                                       : make_light_palette();
    ctx->window = &window;
    ctx->event_loop = &application.event_loop();
    ctx->controller = &controller;
    ctx->logger = &logger;
    ctx->set_scheme = [ctx, &window, &application](SchemeMode mode) {
        ctx->scheme_mode = mode;
        ctx->palette =
            scheme_resolves_dark(application, mode) ? make_dark_palette() : make_light_palette();
        nk::Theme::set_active(build_theme(ctx->palette));
        window.set_child(build_workstation(ctx));
    };

    nk::Theme::set_active(build_theme(ctx->palette));

    // Re-resolve on OS appearance changes while in System mode; explicit
    // Dark/Light selections stick until the user picks System again.
    application.set_system_preferences_observation_enabled(true);
    (void)application.on_system_preferences_changed().connect(
        [ctx](const nk::SystemPreferences& /*prefs*/) {
            if (ctx->scheme_mode == SchemeMode::System) {
                ctx->set_scheme(SchemeMode::System);
            }
        });

    {
        const std::array fields{
            gridphonic::app::LogField{.key = "mode", .value = to_string(ctx->scheme_mode)},
            gridphonic::app::LogField{.key = "dark",
                                      .value = ctx->palette.dark ? "true" : "false"}};
        logger.info("ui.scheme", "color scheme selected", fields);
    }

    auto close_connection = window.on_close_requested().connect(
        [ctx, &application] { with_saved_project(ctx, [&application] { application.quit(0); }); });
    static_cast<void>(close_connection);

    window.set_child(build_workstation(ctx));
    window.present();

    if (!screenshot_path.empty()) {
        const auto result = window.inspector().save_debug_screenshot_ppm_file(screenshot_path);
        if (result) {
            const std::array fields{
                gridphonic::app::LogField{.key = "path", .value = std::string{screenshot_path}}};
            logger.info("ui.diagnostics", "debug screenshot saved", fields);
        } else {
            const std::array fields{
                gridphonic::app::LogField{.key = "path", .value = std::string{screenshot_path}},
                gridphonic::app::LogField{.key = "error", .value = result.error()}};
            logger.error("ui.diagnostics", "debug screenshot failed", fields);
        }
    }

    if (smoke) {
        application.event_loop().post([&application] { application.quit(0); });
    }

    const int exit_code = application.run();
    if (ctx->file_worker.joinable()) {
        ctx->file_worker.join();
    }
    if (controller.transport_playing()) {
        controller.stop_transport();
    }
    ctx->set_scheme = {};
    logger.info("app.lifecycle", "frontend stopped", {});
    return exit_code;
}

/// Reports a failure that escaped every error path. It goes to the standard error stream and to
/// the log when the log exists, because a desktop launch has no console of its own.
void report_fatal(const std::optional<gridphonic::app::LogSpineRuntime>& log_runtime,
                  std::string_view message) noexcept
{
    try {
        std::fputs("gridphonic: fatal error: ", stderr);
        std::fwrite(message.data(), 1, message.size(), stderr);
        std::fputc('\n', stderr);
        std::fflush(stderr);
        if (log_runtime.has_value()) {
            const std::array fields{
                gridphonic::app::LogField{.key = "error", .value = std::string{message}}};
            log_runtime->application_logger->error("app.lifecycle", "unhandled exception, exiting",
                                                   fields);
            log_runtime->flush();
        }
    } catch (...) {
        std::fputs("gridphonic: fatal error could not be written to the log\n", stderr);
    }
}

} // namespace

int main(int argc, char** argv)
{
    // Declared outside the try block so that a failure is still reported when the log itself
    // could not be created.
    std::optional<gridphonic::app::LogSpineRuntime> log_runtime;
    try {
        log_runtime = gridphonic::app::create_logspine_runtime();
        auto injector = ctorwire::make_injector(
            ctorwire::instance<std::shared_ptr<gridphonic::app::IApplicationLogger>>(
                log_runtime->application_logger),
            ctorwire::instance<std::shared_ptr<gridphonic::app::IPlaybackService>>(
                gridphonic::platform::make_metronome_player()));

        auto controller = injector.create<gridphonic::app::AppController>();
        const int exit_code =
            run_frontend(argc, argv, controller, *log_runtime->application_logger);
        log_runtime->flush();
        return exit_code;
    } catch (const std::exception& error) {
        report_fatal(log_runtime, error.what());
        return 1;
    } catch (...) {
        report_fatal(log_runtime, "an exception of an unknown type");
        return 1;
    }
}
