#include "app/application.hpp"
#include "app/logspine_logger.hpp"
#include "app/services.hpp"
#include "platform/metronome_player.hpp"
#include "ui_editors.hpp"
#include "ui_widgets.hpp"

#include <array>
#include <cstddef>
#include <ctorwire/ctorwire.hpp>
#include <exception>
#include <functional>
#include <memory>
#include <nk/accessibility/accessible.h>
#include <nk/accessibility/role.h>
#include <nk/platform/application.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/style/theme.h>
#include <nk/widgets/color_well.h>
#include <nk/widgets/combo_box.h>
#include <nk/widgets/dialog.h>
#include <nk/widgets/segmented_control.h>
#include <nk/widgets/split_view.h>
#include <nk/widgets/switch_widget.h>
#include <span>
#include <string>
#include <string_view>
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
    (void)new_btn->on_clicked().connect([ctx] { log_action(*ctx->logger, "project.new"); });
    (void)open_btn->on_clicked().connect([ctx] { log_action(*ctx->logger, "project.open"); });
    (void)save_btn->on_clicked().connect([ctx] { log_action(*ctx->logger, "project.save"); });
    add(new_btn);
    add(open_btn);
    add(save_btn);
    add(Hairline::create(nk::Orientation::Vertical, p.border_hairline));

    auto play = PushButton::create(p, "\xE2\x96\xB6", PushButton::Style::AccentOutline, true);
    auto stop = PushButton::create(p, "\xE2\x96\xA0", PushButton::Style::Raised, true);
    auto loop = PushButton::create(p, "\xE2\x86\xBB", PushButton::Style::Toggle, true);
    loop->set_active(true);
    play->ensure_accessible().set_name("Play");
    stop->ensure_accessible().set_name("Stop");
    loop->ensure_accessible().set_name("Loop");

    (void)play->on_clicked().connect([ctx, play] {
        const bool now_playing = !play->active();
        play->set_active(now_playing);
        if (now_playing) {
            play->set_style(PushButton::Style::Primary);
            play->set_text("II");
            const auto play_result = ctx->controller->play_transport();
            if (!play_result) {
                const std::array fields{
                    gridphonic::app::LogField{.key = "error", .value = play_result.error()}};
                ctx->logger->error("ui.transport", "transport.play failed", fields);
            }
            if (ctx->status_bar) {
                ctx->status_bar->set_left({{"Playing", sans(11.0F, nk::FontWeight::Medium),
                                            ctx->palette.text_secondary}});
            }
        } else {
            play->set_style(PushButton::Style::AccentOutline);
            play->set_text("\xE2\x96\xB6");
            ctx->controller->stop_transport();
        }
        log_action(*ctx->logger, now_playing ? "transport.play" : "transport.pause");
    });
    (void)stop->on_clicked().connect([ctx, play] {
        play->set_active(false);
        play->set_style(PushButton::Style::AccentOutline);
        play->set_text("\xE2\x96\xB6");
        ctx->controller->stop_transport();
        log_action(*ctx->logger, "transport.stop");
    });
    (void)loop->on_clicked().connect([ctx, loop] {
        loop->set_active(!loop->active());
        log_action(*ctx->logger, "transport.loop");
    });
    add(play);
    add(stop);
    add(loop);
    add(Hairline::create(nk::Orientation::Vertical, p.border_hairline));

    auto bpm_label = StripWidget::create(p, kToolbar, nk::Color{0, 0, 0, 0});
    bpm_label->pad(2.0F).left({"BPM", sans(10.5F, nk::FontWeight::SemiBold), p.text_tertiary});
    bpm_label->fixed_width(34.0F);
    add(bpm_label);
    add(Stepper::create(p, 140.0, 20.0, 300.0, 1.0));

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
    const auto meta = mono(11.0F, nk::FontWeight::Regular);
    const auto meta_b = mono(11.0F, nk::FontWeight::SemiBold);
    strip->left(
        {ctx->controller->project().metadata().title + ".gridphonic", meta_b, p.text_secondary});
    strip->left(sep(p));
    strip->left({"Pattern", meta, p.text_dim});
    strip->left({"00", meta_b, p.accent});
    strip->left(sep(p));
    strip->left({"4/4", meta, p.text_tertiary});
    strip->left(sep(p));
    strip->left({"140 BPM", meta, p.text_tertiary});
    strip->left(sep(p));
    strip->left({"48 kHz", meta, p.text_tertiary});
    strip->right({"Bar 002 \xC2\xB7 Row 04", meta, p.text_dim});
    strip->right({"\xE2\x96\xB6 00:00:04.20", meta, p.text_secondary});
    strip->ensure_accessible().set_role(nk::AccessibleRole::Status);
    strip->ensure_accessible().set_name("Project status");
    return strip;
}

// --- Left sidebar: song order + instruments ---------------------------------

/// Wire mutual-exclusive selection across a set of ListRows.
void wire_selection(const std::shared_ptr<std::vector<std::shared_ptr<ListRow>>>& rows)
{
    for (std::size_t i = 0; i < rows->size(); ++i) {
        auto row = (*rows)[i];
        (void)row->on_clicked().connect([rows, row] {
            for (const auto& other : *rows) {
                other->set_selected(other == row);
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

    side->append(section_header(p, "SONG ORDER", "07"));
    auto order = Box::vertical(0.0F);
    order->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    order->ensure_accessible().set_role(nk::AccessibleRole::List);
    order->ensure_accessible().set_name("Song order");
    auto order_rows = std::make_shared<std::vector<std::shared_ptr<ListRow>>>();
    struct OrderEntry
    {
        const char* index;
        const char* pat;
        bool playing;
    };
    const std::array<OrderEntry, 7> order_data{{{"00", "Pattern 00", true},
                                                {"01", "Pattern 01", false},
                                                {"02", "Pattern 00", false},
                                                {"03", "Pattern 02", false},
                                                {"04", "Pattern 00", false},
                                                {"05", "Pattern 03", false},
                                                {"06", "Pattern 01", false}}};
    for (const auto& e : order_data) {
        ListRow::Spec spec;
        spec.index = e.index;
        spec.primary = e.pat;
        spec.has_dot = true;
        spec.dot_active = e.playing;
        spec.mono_primary = true;
        spec.height = kOrderRow;
        auto row = ListRow::create(p, spec);
        order_rows->push_back(row);
        order->append(row);
    }
    (*order_rows)[0]->set_selected(true);
    wire_selection(order_rows);
    side->append(order);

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
    tab_status->fixed_width(170.0F);
    const auto sf = mono(10.5F, nk::FontWeight::Regular);
    tab_status->left({"OCT 4", sf, p.text_dim});
    tab_status->left(sep(p));
    tab_status->left({"STEP 1", sf, p.text_dim});
    tab_status->left(sep(p));
    tab_status->left({"REC", sf, p.accent});
    tab_row->append(tab_status);
    center->append(tab_row);

    // Editor body (visibility-swapped panes).
    auto body = Box::vertical(0.0F);
    body->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    body->set_vertical_size_policy(nk::SizePolicy::Expanding);
    auto tracker = TrackerGrid::create(p);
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
    const auto f = mono(11.0F, nk::FontWeight::Regular);
    bar->left({"Ready", sans(11.0F, nk::FontWeight::Medium), p.text_secondary});
    bar->left(sep(p));
    bar->left({std::string{ctx->controller->playback_backend_name()}, f, p.text_tertiary});
    bar->left(sep(p));
    bar->left({"48 kHz \xC2\xB7 256", f, p.text_tertiary});
    bar->left(sep(p));
    bar->left({"0 xruns", f, p.text_tertiary});
    bar->right({"Sel: CH4 \xC2\xB7 Row 06 \xC2\xB7 C-5 06 48 A08", f, p.text_dim});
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

    auto root = Box::vertical(0.0F);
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
    const std::shared_ptr<nk::Dialog>& keep = dialog;
    (void)dialog->on_response().connect([ctx, keep](nk::DialogResponse r) {
        log_action(*ctx->logger,
                   r == nk::DialogResponse::Accept ? "export.accept" : "export.cancel");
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
    const std::shared_ptr<nk::Dialog>& keep = dialog;
    (void)dialog->on_response().connect([keep](nk::DialogResponse) {});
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

    auto close_connection =
        window.on_close_requested().connect([&application] { application.quit(0); });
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
    logger.info("app.lifecycle", "frontend stopped", {});
    return exit_code;
}

} // namespace

int main(int argc, char** argv)
try {
    auto log_runtime = gridphonic::app::create_logspine_runtime();
    auto injector = ctorwire::make_injector(
        ctorwire::instance<std::shared_ptr<gridphonic::app::IApplicationLogger>>(
            log_runtime.application_logger),
        ctorwire::instance<std::shared_ptr<gridphonic::app::IPlaybackService>>(
            gridphonic::platform::make_metronome_player()));

    auto controller = injector.create<gridphonic::app::AppController>();
    const int exit_code = run_frontend(argc, argv, controller, *log_runtime.application_logger);
    log_runtime.flush();
    return exit_code;
} catch (const std::exception&) {
    return 1;
}
