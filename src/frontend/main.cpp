#include "app/application.hpp"
#include "app/logspine_logger.hpp"
#include "app/services.hpp"
#include "platform/metronome_player.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctorwire/ctorwire.hpp>
#include <exception>
#include <memory>
#include <nk/accessibility/accessible.h>
#include <nk/accessibility/role.h>
#include <nk/layout/box_layout.h>
#include <nk/platform/application.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/platform/window.h>
#include <nk/platform/window_inspector.h>
#include <nk/render/snapshot_context.h>
#include <nk/text/font.h>
#include <nk/ui_core/state_flags.h>
#include <nk/ui_core/widget.h>
#include <nk/widgets/button.h>
#include <nk/widgets/check_box.h>
#include <nk/widgets/label.h>
#include <nk/widgets/progress_bar.h>
#include <nk/widgets/slider.h>
#include <nk/widgets/spin_button.h>
#include <nk/widgets/split_view.h>
#include <nk/widgets/status_bar.h>
#include <nk/widgets/tab_bar.h>
#include <nk/widgets/toolbar.h>
#include <span>
#include <string>
#include <string_view>
#include <vector>

template <> struct ctorwire::dependencies<gridphonic::app::AppController>
{
    using type = ctorwire::types<std::shared_ptr<gridphonic::app::IApplicationLogger>,
                                 std::shared_ptr<gridphonic::app::IPlaybackService>>;
};

namespace {

class Box final : public nk::Widget
{
  public:
    [[nodiscard]] static std::shared_ptr<Box> horizontal(float spacing = 8.0F)
    {
        return create(nk::Orientation::Horizontal, spacing);
    }

    [[nodiscard]] static std::shared_ptr<Box> vertical(float spacing = 8.0F)
    {
        return create(nk::Orientation::Vertical, spacing);
    }

    void append(std::shared_ptr<nk::Widget> child)
    {
        append_child(std::move(child));
    }

  private:
    Box() = default;

    [[nodiscard]] static std::shared_ptr<Box> create(nk::Orientation orientation, float spacing)
    {
        auto box = std::shared_ptr<Box>(new Box());
        auto layout = std::make_unique<nk::BoxLayout>(orientation);
        layout->set_spacing(spacing);
        box->set_layout_manager(std::move(layout));
        return box;
    }
};

class Hairline final : public nk::Widget
{
  public:
    [[nodiscard]] static std::shared_ptr<Hairline> create(nk::Orientation orientation)
    {
        auto widget = std::shared_ptr<Hairline>(new Hairline(orientation));
        widget->set_debug_name(orientation == nk::Orientation::Horizontal
                                   ? "gridphonic.separator.horizontal"
                                   : "gridphonic.separator.vertical");
        if (orientation == nk::Orientation::Horizontal) {
            widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
            widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        } else {
            widget->set_horizontal_size_policy(nk::SizePolicy::Fixed);
            widget->set_vertical_size_policy(nk::SizePolicy::Expanding);
        }
        auto& accessible = widget->ensure_accessible();
        accessible.set_role(nk::AccessibleRole::Separator);
        accessible.set_hidden(true);
        return widget;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*constraints*/) const override
    {
        if (orientation_ == nk::Orientation::Horizontal) {
            return {1.0F, 1.0F, 1.0F, 1.0F};
        }
        return {1.0F, 20.0F, 1.0F, 20.0F};
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        ctx.add_color_rect(allocation(),
                           theme_color("color", nk::Color{0.85F, 0.86F, 0.88F, 1.0F}));
    }

  private:
    explicit Hairline(nk::Orientation orientation) : orientation_(orientation) {}

    nk::Orientation orientation_;
};

class Inset final : public nk::Widget
{
  public:
    [[nodiscard]] static std::shared_ptr<Inset> create(std::shared_ptr<nk::Widget> child,
                                                       nk::Insets padding)
    {
        auto widget = std::shared_ptr<Inset>(new Inset(padding));
        widget->append_child(std::move(child));
        return widget;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& constraints) const override
    {
        const auto children = this->children();
        if (children.empty() || children.front() == nullptr) {
            return {};
        }

        const float horizontal = padding_.left + padding_.right;
        const float vertical = padding_.top + padding_.bottom;
        const nk::Constraints child_constraints{
            std::max(0.0F, constraints.min_width - horizontal),
            std::max(0.0F, constraints.min_height - vertical),
            std::max(0.0F, constraints.max_width - horizontal),
            std::max(0.0F, constraints.max_height - vertical),
        };
        const auto request = children.front()->measure_for_diagnostics(child_constraints);
        return {
            request.minimum_width + horizontal,
            request.minimum_height + vertical,
            request.natural_width + horizontal,
            request.natural_height + vertical,
        };
    }

    void allocate(const nk::Rect& allocation) override
    {
        nk::Widget::allocate(allocation);
        const auto children = this->children();
        if (children.empty() || children.front() == nullptr) {
            return;
        }

        children.front()->allocate({
            allocation.x + padding_.left,
            allocation.y + padding_.top,
            std::max(0.0F, allocation.width - padding_.left - padding_.right),
            std::max(0.0F, allocation.height - padding_.top - padding_.bottom),
        });
    }

  private:
    explicit Inset(nk::Insets padding) : padding_(padding) {}

    nk::Insets padding_;
};

class TrackerGrid final : public nk::Widget
{
  public:
    [[nodiscard]] static std::shared_ptr<TrackerGrid> create()
    {
        auto widget = std::shared_ptr<TrackerGrid>(new TrackerGrid());
        widget->set_debug_name("gridphonic.tracker_grid");
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Expanding);
        auto& accessible = widget->ensure_accessible();
        accessible.set_role(nk::AccessibleRole::Grid);
        accessible.set_name("Tracker pattern editor");
        accessible.set_description("Pattern 00, 16 rows, 4 channels, selected row 0 channel 1");
        return widget;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& constraints) const override
    {
        const nk::Size natural{780.0F, header_height_ + (row_height_ * row_count_) + 2.0F};
        const nk::Size minimum{520.0F, header_height_ + (row_height_ * 8.0F) + 2.0F};
        const auto constrained_natural = constraints.constrain(natural);
        return {
            std::min(minimum.width, constrained_natural.width),
            std::min(minimum.height, constrained_natural.height),
            constrained_natural.width,
            constrained_natural.height,
        };
    }

    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        if (event.button != 1 || event.type != nk::MouseEvent::Type::Press ||
            !allocation().contains({event.x, event.y})) {
            return false;
        }

        grab_focus();
        const float local_x = event.x - allocation().x;
        const float local_y = event.y - allocation().y;
        if (local_y < header_height_) {
            return true;
        }

        const auto row = static_cast<std::size_t>(std::clamp(
            std::floor((local_y - header_height_) / row_height_), 0.0F, row_count_ - 1.0F));
        std::size_t channel = 0;
        for (std::size_t index = 0; index < channel_count_; ++index) {
            const float start = row_number_width_ + (channel_width_ * static_cast<float>(index));
            if (local_x >= start && local_x < start + channel_width_) {
                channel = index;
                break;
            }
        }
        set_selection(row, channel);
        return true;
    }

    bool handle_key_event(const nk::KeyEvent& event) override
    {
        if (event.type != nk::KeyEvent::Type::Press) {
            return false;
        }

        switch (event.key) {
        case nk::KeyCode::Left:
            set_selection(selected_row_, selected_channel_ == 0 ? 0 : selected_channel_ - 1);
            return true;
        case nk::KeyCode::Right:
            set_selection(selected_row_, std::min(selected_channel_ + 1, channel_count_ - 1));
            return true;
        case nk::KeyCode::Up:
            set_selection(selected_row_ == 0 ? 0 : selected_row_ - 1, selected_channel_);
            return true;
        case nk::KeyCode::Down:
            set_selection(std::min(selected_row_ + 1, row_count_ - 1), selected_channel_);
            return true;
        case nk::KeyCode::PageUp:
            set_selection(selected_row_ > 8 ? selected_row_ - 8 : 0, selected_channel_);
            return true;
        case nk::KeyCode::PageDown:
            set_selection(std::min(selected_row_ + 8, row_count_ - 1), selected_channel_);
            return true;
        case nk::KeyCode::Home:
            set_selection(0, 0);
            return true;
        case nk::KeyCode::End:
            set_selection(row_count_ - 1, channel_count_ - 1);
            return true;
        case nk::KeyCode::Return:
            edit_armed_ = !edit_armed_;
            queue_redraw();
            return true;
        case nk::KeyCode::Escape:
            edit_armed_ = false;
            queue_redraw();
            return true;
        default:
            return false;
        }
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto bounds = allocation();
        const auto grid_width = std::max(0.0F, bounds.width);
        const float visible_height =
            std::min(bounds.height, header_height_ + (row_height_ * row_count_) + 1.0F);

        ctx.add_color_rect(bounds, nk::Color::from_rgb(250, 251, 253));
        ctx.add_color_rect({bounds.x, bounds.y, grid_width, header_height_},
                           nk::Color::from_rgb(238, 241, 247));
        ctx.add_color_rect({bounds.x, bounds.y + header_height_ - 1.0F, grid_width, 1.0F},
                           nk::Color::from_rgb(203, 210, 222));

        draw_headers(ctx, bounds);
        draw_rows(ctx, bounds);
        draw_grid_lines(ctx, bounds, visible_height);

        if (nk::has_flag(state_flags(), nk::StateFlags::Focused)) {
            ctx.add_border(bounds, nk::Color{0.18F, 0.45F, 0.9F, 1.0F}, 2.0F, 4.0F);
        }
    }

  private:
    struct Cell
    {
        std::string_view note = "---";
        std::string_view instrument = "--";
        std::string_view velocity = "---";
        std::string_view effect = "---";
    };

    using Row = std::array<Cell, 4>;

    TrackerGrid()
    {
        rows_ = {{
            Row{Cell{"C-4", "01", "v80", "---"}, Cell{}, Cell{}, Cell{}},
            Row{Cell{}, Cell{"G-4", "02", "v70", "---"}, Cell{}, Cell{}},
            Row{Cell{"E-4", "01", "v76", "---"}, Cell{}, Cell{"B-3", "02", "v64", "---"}, Cell{}},
            Row{Cell{}, Cell{}, Cell{}, Cell{"D-4", "02", "v72", "---"}},
            Row{Cell{"G-4", "01", "v78", "---"}, Cell{"C-4", "02", "v68", "---"}, Cell{}, Cell{}},
            Row{Cell{}, Cell{}, Cell{}, Cell{}},
            Row{Cell{"C-5", "01", "v82", "---"}, Cell{}, Cell{"E-4", "02", "v65", "---"}, Cell{}},
            Row{Cell{}, Cell{}, Cell{}, Cell{}},
            Row{Cell{}, Cell{"A-4", "02", "v70", "D04"}, Cell{}, Cell{}},
            Row{Cell{"F-4", "01", "v74", "---"}, Cell{}, Cell{}, Cell{"C-4", "02", "v66", "---"}},
            Row{Cell{}, Cell{}, Cell{}, Cell{}},
            Row{Cell{"C-4", "01", "v82", "---"}, Cell{"G-3", "02", "v69", "---"}, Cell{}, Cell{}},
            Row{Cell{}, Cell{}, Cell{"F-4", "02", "v68", "A02"}, Cell{}},
            Row{Cell{}, Cell{}, Cell{}, Cell{}},
            Row{Cell{"D-4", "01", "v76", "---"}, Cell{}, Cell{}, Cell{"A-3", "02", "v62", "---"}},
            Row{Cell{}, Cell{}, Cell{}, Cell{}},
        }};
    }

    [[nodiscard]] static nk::FontDescriptor tracker_font()
    {
        return nk::FontDescriptor{
            .family = "Menlo",
            .size = 13.0F,
            .weight = nk::FontWeight::Regular,
        };
    }

    [[nodiscard]] static nk::FontDescriptor header_font()
    {
        return nk::FontDescriptor{
            .family = {},
            .size = 12.5F,
            .weight = nk::FontWeight::Medium,
        };
    }

    void set_selection(std::size_t row, std::size_t channel)
    {
        selected_row_ = std::min(row, row_count_ - 1);
        selected_channel_ = std::min(channel, channel_count_ - 1);
        edit_armed_ = false;
        ensure_accessible().set_description("Pattern 00, selected row " +
                                            std::to_string(selected_row_) + " channel " +
                                            std::to_string(selected_channel_ + 1));
        queue_redraw();
    }

    void draw_headers(nk::SnapshotContext& ctx, nk::Rect bounds) const
    {
        ctx.add_text({bounds.x + 12.0F, bounds.y + 9.0F}, "Row", nk::Color::from_rgb(81, 88, 103),
                     header_font());

        for (std::size_t channel = 0; channel < channel_count_; ++channel) {
            const float x =
                bounds.x + row_number_width_ + (channel_width_ * static_cast<float>(channel));
            const auto text_color = channel == muted_channel_ ? nk::Color::from_rgb(135, 143, 158)
                                                              : nk::Color::from_rgb(64, 72, 88);
            ctx.add_text({x + 12.0F, bounds.y + 9.0F}, "Ch" + std::to_string(channel + 1),
                         text_color, header_font());
        }
    }

    void draw_rows(nk::SnapshotContext& ctx, nk::Rect bounds) const
    {
        const auto font = tracker_font();
        for (std::size_t row = 0; row < row_count_; ++row) {
            const float y = bounds.y + header_height_ + (row_height_ * static_cast<float>(row));
            const bool is_playhead = row == playhead_row_;
            const bool is_selected_row = row == selected_row_;
            const bool phrase_boundary = row % 4 == 0;

            if (phrase_boundary) {
                ctx.add_color_rect({bounds.x, y, bounds.width, row_height_},
                                   nk::Color::from_rgb(246, 248, 252));
            }
            if (is_playhead) {
                ctx.add_color_rect({bounds.x, y, bounds.width, row_height_},
                                   nk::Color{0.15F, 0.47F, 0.9F, 0.10F});
                ctx.add_color_rect({bounds.x, y, 3.0F, row_height_},
                                   nk::Color{0.15F, 0.47F, 0.9F, 1.0F});
            }
            if (is_selected_row) {
                ctx.add_color_rect({bounds.x, y, bounds.width, row_height_},
                                   nk::Color{0.11F, 0.35F, 0.72F, 0.08F});
            }

            const std::string row_label = format_row(row);
            ctx.add_text({bounds.x + 12.0F, y + 5.0F}, row_label,
                         row == playhead_row_ ? nk::Color::from_rgb(22, 84, 160)
                                              : nk::Color::from_rgb(89, 96, 111),
                         font);

            for (std::size_t channel = 0; channel < channel_count_; ++channel) {
                draw_cell(ctx, bounds, row, channel, y);
            }
        }
    }

    void draw_cell(nk::SnapshotContext& ctx, nk::Rect bounds, std::size_t row, std::size_t channel,
                   float row_y) const
    {
        const float x =
            bounds.x + row_number_width_ + (channel_width_ * static_cast<float>(channel));
        const bool selected = row == selected_row_ && channel == selected_channel_;
        const bool muted = channel == muted_channel_;
        if (muted) {
            ctx.add_color_rect({x, row_y, channel_width_, row_height_},
                               nk::Color{0.64F, 0.69F, 0.76F, 0.10F});
        }
        if (selected) {
            ctx.add_rounded_rect(
                {x + 4.0F, row_y + 3.0F, channel_width_ - 8.0F, row_height_ - 6.0F},
                edit_armed_ ? nk::Color{0.99F, 0.82F, 0.35F, 0.28F}
                            : nk::Color{0.18F, 0.45F, 0.9F, 0.18F},
                4.0F);
            ctx.add_border({x + 4.0F, row_y + 3.0F, channel_width_ - 8.0F, row_height_ - 6.0F},
                           edit_armed_ ? nk::Color::from_rgb(206, 135, 17)
                                       : nk::Color::from_rgb(47, 116, 224),
                           1.0F, 4.0F);
        }

        const auto& cell = rows_[row][channel];
        const std::string text = std::string{cell.note} + " " + std::string{cell.instrument} + " " +
                                 std::string{cell.velocity} + " " + std::string{cell.effect};
        const auto color = muted                ? nk::Color::from_rgb(130, 138, 150)
                           : cell.note == "---" ? nk::Color::from_rgb(109, 118, 132)
                                                : nk::Color::from_rgb(20, 25, 32);
        ctx.add_text({x + 12.0F, row_y + 5.0F}, text, color, tracker_font());
    }

    void draw_grid_lines(nk::SnapshotContext& ctx, nk::Rect bounds, float visible_height) const
    {
        const float bottom = bounds.y + visible_height;
        ctx.add_color_rect({bounds.x, bounds.y, bounds.width, 1.0F},
                           nk::Color::from_rgb(210, 216, 226));
        ctx.add_color_rect({bounds.x, bottom - 1.0F, bounds.width, 1.0F},
                           nk::Color::from_rgb(210, 216, 226));

        for (std::size_t row = 0; row <= row_count_; ++row) {
            const float y = bounds.y + header_height_ + (row_height_ * static_cast<float>(row));
            const auto color = row % 4 == 0 ? nk::Color::from_rgb(212, 219, 230)
                                            : nk::Color::from_rgb(232, 236, 243);
            ctx.add_color_rect({bounds.x, y, bounds.width, 1.0F}, color);
        }

        ctx.add_color_rect({bounds.x + row_number_width_, bounds.y, 1.0F, visible_height},
                           nk::Color::from_rgb(205, 212, 224));
        for (std::size_t channel = 1; channel < channel_count_; ++channel) {
            const float x =
                bounds.x + row_number_width_ + (channel_width_ * static_cast<float>(channel));
            ctx.add_color_rect({x, bounds.y, 1.0F, visible_height},
                               nk::Color::from_rgb(221, 226, 235));
        }
    }

    [[nodiscard]] static std::string format_row(std::size_t row)
    {
        const auto value = static_cast<unsigned int>(row);
        constexpr std::string_view digits = "0123456789ABCDEF";
        std::string text(3, '0');
        text[1] = digits[(value >> 4U) & 0xFU];
        text[2] = digits[value & 0xFU];
        return text;
    }

    static constexpr std::size_t row_count_ = 16;
    static constexpr std::size_t channel_count_ = 4;
    static constexpr float row_number_width_ = 56.0F;
    static constexpr float channel_width_ = 158.0F;
    static constexpr float header_height_ = 36.0F;
    static constexpr float row_height_ = 27.0F;
    static constexpr std::size_t playhead_row_ = 2;
    static constexpr std::size_t muted_channel_ = 2;

    std::array<Row, row_count_> rows_{};
    std::size_t selected_row_ = 0;
    std::size_t selected_channel_ = 0;
    bool edit_armed_ = false;
};

[[nodiscard]] std::shared_ptr<nk::Label> label(std::string text, std::string_view debug_name,
                                               nk::AccessibleRole role = nk::AccessibleRole::Label)
{
    auto widget = nk::Label::create(std::move(text));
    widget->set_debug_name(debug_name);
    auto& accessible = widget->ensure_accessible();
    accessible.set_role(role);
    accessible.set_name(std::string{widget->text()});
    return widget;
}

[[nodiscard]] std::shared_ptr<nk::Button> button(std::string text, std::string_view debug_name)
{
    auto widget = nk::Button::create(std::move(text));
    widget->set_debug_name(debug_name);
    auto& accessible = widget->ensure_accessible();
    accessible.set_role(nk::AccessibleRole::Button);
    accessible.set_name(std::string{widget->label()});
    return widget;
}

[[nodiscard]] std::shared_ptr<nk::CheckBox> checkbox(std::string text, std::string_view debug_name,
                                                     bool checked)
{
    auto widget = nk::CheckBox::create(std::move(text));
    widget->set_checked(checked);
    widget->set_debug_name(debug_name);
    auto& accessible = widget->ensure_accessible();
    accessible.set_role(nk::AccessibleRole::CheckBox);
    accessible.set_name(std::string{widget->label()});
    return widget;
}

[[nodiscard]] std::shared_ptr<nk::Widget> separator(nk::Orientation orientation)
{
    return Hairline::create(orientation);
}

[[nodiscard]] std::shared_ptr<nk::Widget> inset(std::shared_ptr<nk::Widget> child,
                                                nk::Insets padding)
{
    return Inset::create(std::move(child), padding);
}

void append_heading(std::shared_ptr<Box>& box, std::string text, std::string_view debug_name)
{
    auto heading = label(std::move(text), debug_name);
    heading->add_style_class("heading");
    box->append(heading);
}

[[nodiscard]] bool has_argument(std::span<char*> arguments, std::string_view expected)
{
    for (char* argument : arguments) {
        if (argument != nullptr && std::string_view{argument} == expected) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::string_view argument_value(std::span<char*> arguments, std::string_view option)
{
    for (std::size_t index = 0; index + 1 < arguments.size(); ++index) {
        if (arguments[index] != nullptr && std::string_view{arguments[index]} == option &&
            arguments[index + 1] != nullptr) {
            return arguments[index + 1];
        }
    }
    return {};
}

void log_frontend_start(gridphonic::app::IApplicationLogger& logger, bool smoke)
{
    const std::array fields{
        gridphonic::app::LogField{.key = "frontend", .value = "nodalkit"},
        gridphonic::app::LogField{.key = "smoke", .value = smoke ? "true" : "false"},
    };
    logger.info("app.lifecycle", "frontend starting", fields);
}

[[nodiscard]] std::shared_ptr<nk::Toolbar> build_transport_bar(
    gridphonic::app::AppController& controller, const std::shared_ptr<nk::Label>& project_label,
    const std::shared_ptr<nk::Label>& transport_label,
    const std::shared_ptr<nk::StatusBar>& status_bar, gridphonic::app::IApplicationLogger& logger)
{
    auto toolbar = nk::Toolbar::create();
    toolbar->set_debug_name("gridphonic.transport_bar");
    toolbar->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    toolbar->set_vertical_size_policy(nk::SizePolicy::Fixed);
    toolbar->ensure_accessible().set_role(nk::AccessibleRole::Toolbar);

    auto handle_action = [&controller, project_label, transport_label, status_bar,
                          &logger](std::string_view action) {
        const std::array fields{
            gridphonic::app::LogField{.key = "action", .value = std::string{action}}};
        logger.info("ui.action", "frontend action", fields);

        if (action == "project.new") {
            auto result = controller.new_project("Untitled");
            if (result) {
                project_label->set_text("Untitled.gridphonic");
                project_label->ensure_accessible().set_name("Project Untitled.gridphonic");
                status_bar->set_segment(0, "New project");
            } else {
                status_bar->set_segment(0, "Project error");
            }
            return;
        }
        if (action == "transport.play") {
            auto result = controller.play_transport();
            if (result) {
                transport_label->set_text("Playing 001:00");
                status_bar->set_segment(0, "Playing click");
            } else {
                status_bar->set_segment(0, "Playback unavailable");
            }
            return;
        }
        if (action == "transport.stop") {
            controller.stop_transport();
            transport_label->set_text("Stopped 001:00");
            status_bar->set_segment(0, "Stopped");
            return;
        }
        if (action == "render.wav") {
            status_bar->set_segment(0, "Render queued");
        }
    };

    auto new_project = button("New", "gridphonic.action.new_project");
    auto open_project = button("Open", "gridphonic.action.open_project");
    auto save_project = button("Save", "gridphonic.action.save_project");
    auto play = button("Play", "gridphonic.transport.play");
    auto stop = button("Stop", "gridphonic.transport.stop");
    auto render = button("Render WAV", "gridphonic.action.render_wav");

    auto loop = checkbox("Loop", "gridphonic.transport.loop", true);
    auto tempo = nk::SpinButton::create();
    tempo->set_debug_name("gridphonic.transport.tempo");
    tempo->set_range(20.0, 300.0);
    tempo->set_step(0.1);
    tempo->set_precision(1);
    tempo->set_value(120.0);
    tempo->ensure_accessible().set_role(nk::AccessibleRole::SpinButton);
    tempo->ensure_accessible().set_name("Tempo BPM");

    (void)new_project->on_clicked().connect([handle_action] { handle_action("project.new"); });
    (void)open_project->on_clicked().connect([handle_action] { handle_action("project.open"); });
    (void)save_project->on_clicked().connect([handle_action] { handle_action("project.save"); });
    (void)play->on_clicked().connect([handle_action] { handle_action("transport.play"); });
    (void)stop->on_clicked().connect([handle_action] { handle_action("transport.stop"); });
    (void)render->on_clicked().connect([handle_action] { handle_action("render.wav"); });

    toolbar->add_item(new_project);
    toolbar->add_item(open_project);
    toolbar->add_item(save_project);
    toolbar->add_item(separator(nk::Orientation::Vertical));
    toolbar->add_item(play);
    toolbar->add_item(stop);
    toolbar->add_item(loop);
    toolbar->add_item(separator(nk::Orientation::Vertical));
    toolbar->add_item(label("BPM", "gridphonic.transport.tempo_label"));
    toolbar->add_item(tempo);
    toolbar->add_item(separator(nk::Orientation::Vertical));
    toolbar->add_item(render);

    return toolbar;
}

[[nodiscard]] std::shared_ptr<nk::Widget>
build_project_strip(const gridphonic::app::AppController& controller,
                    std::shared_ptr<nk::Label>& project_label,
                    std::shared_ptr<nk::Label>& transport_label)
{
    auto strip = Box::horizontal(12.0F);
    strip->set_debug_name("gridphonic.project_strip");
    strip->set_padding(nk::Insets::symmetric(6.0F, 8.0F));
    strip->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    strip->set_vertical_size_policy(nk::SizePolicy::Fixed);

    project_label =
        label(controller.project().metadata().title + ".gridphonic", "gridphonic.project.name");
    transport_label =
        label("Stopped 001:00", "gridphonic.transport.position", nk::AccessibleRole::Status);

    strip->append(label("Gridphonic", "gridphonic.product"));
    strip->append(separator(nk::Orientation::Vertical));
    strip->append(project_label);
    strip->append(label("Pattern 00", "gridphonic.current_pattern"));
    strip->append(label("4/4", "gridphonic.time_signature"));
    strip->append(label("48 kHz", "gridphonic.sample_rate"));
    strip->append(transport_label);
    auto padded = inset(strip, nk::Insets::symmetric(0.0F, 8.0F));
    padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    padded->set_vertical_size_policy(nk::SizePolicy::Fixed);
    return padded;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_order_list()
{
    auto pane = Box::vertical(6.0F);
    pane->set_debug_name("gridphonic.order_list");
    pane->set_padding(nk::Insets::uniform(8.0F));
    pane->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    pane->set_vertical_size_policy(nk::SizePolicy::Preferred);
    append_heading(pane, "Order", "gridphonic.order.heading");

    const std::array rows{"00  Pattern 00", "01  Pattern 01", "02  Pattern 00", "03  Pattern 02"};
    for (std::string_view row : rows) {
        auto item = label(std::string{row}, "gridphonic.order.row", nk::AccessibleRole::ListItem);
        item->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        pane->append(item);
    }
    auto padded = inset(pane, nk::Insets::symmetric(8.0F, 10.0F));
    padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    padded->set_vertical_size_policy(nk::SizePolicy::Preferred);
    return padded;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_instrument_browser()
{
    auto pane = Box::vertical(6.0F);
    pane->set_debug_name("gridphonic.instrument_browser");
    pane->set_padding(nk::Insets::uniform(8.0F));
    pane->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    append_heading(pane, "Instruments", "gridphonic.instruments.heading");

    const std::array instruments{"01  Init Sampler", "02  Basic Synth", "03  Kick",
                                 "04  Closed Hat"};
    for (std::string_view instrument : instruments) {
        pane->append(label(std::string{instrument}, "gridphonic.instrument.item",
                           nk::AccessibleRole::ListItem));
    }

    pane->append(separator(nk::Orientation::Horizontal));
    pane->append(button("Add", "gridphonic.instrument.add"));
    pane->append(button("Assign", "gridphonic.instrument.assign"));
    auto padded = inset(pane, nk::Insets::symmetric(8.0F, 10.0F));
    padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    padded->set_vertical_size_policy(nk::SizePolicy::Preferred);
    return padded;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_tracker_editor()
{
    auto tracker = TrackerGrid::create();
    auto padded = inset(tracker, nk::Insets::symmetric(10.0F, 12.0F));
    padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    padded->set_vertical_size_policy(nk::SizePolicy::Expanding);
    return padded;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_piano_roll()
{
    auto roll = Box::vertical(5.0F);
    roll->set_debug_name("gridphonic.piano_roll");
    roll->set_padding(nk::Insets::uniform(8.0F));
    roll->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    roll->set_vertical_size_policy(nk::SizePolicy::Expanding);
    roll->ensure_accessible().set_role(nk::AccessibleRole::Grid);
    roll->ensure_accessible().set_name("Piano roll editor");

    roll->append(
        label("Bar 1        Bar 2        Bar 3        Bar 4", "gridphonic.piano.timeline"));
    roll->append(label("C5 |          [====]                  [==]", "gridphonic.piano.row.c5"));
    roll->append(label("G4 | [====]             [====]", "gridphonic.piano.row.g4"));
    roll->append(label("E4 |       [==]               [====]", "gridphonic.piano.row.e4"));
    roll->append(label("C4 | [========]     [========]", "gridphonic.piano.row.c4"));
    roll->append(label("Vel| 80     76       70       82", "gridphonic.piano.velocity"));
    auto padded = inset(roll, nk::Insets::symmetric(10.0F, 12.0F));
    padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    padded->set_vertical_size_policy(nk::SizePolicy::Expanding);
    return padded;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_editor_area()
{
    auto stack = Box::vertical(6.0F);
    stack->set_debug_name("gridphonic.editor_area");
    stack->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    stack->set_vertical_size_policy(nk::SizePolicy::Expanding);

    auto tabs = nk::TabBar::create();
    tabs->set_debug_name("gridphonic.editor_tabs");
    tabs->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    tabs->set_vertical_size_policy(nk::SizePolicy::Fixed);
    tabs->append_tab("Tracker");
    tabs->append_tab("Piano Roll");
    tabs->append_tab("Automation");
    tabs->set_selected_index(0);
    tabs->ensure_accessible().set_role(nk::AccessibleRole::TabList);

    auto editor_body = Box::vertical(6.0F);
    editor_body->set_debug_name("gridphonic.editor_body");
    editor_body->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    editor_body->set_vertical_size_policy(nk::SizePolicy::Expanding);
    auto tracker = build_tracker_editor();
    auto piano_roll = build_piano_roll();
    piano_roll->set_visible(false);
    auto automation =
        inset(label("Volume  | -3.0 dB ---- -1.5 dB ---- 0.0 dB", "gridphonic.automation_preview"),
              nk::Insets::symmetric(10.0F, 12.0F));
    automation->set_visible(false);

    (void)tabs->on_selection_changed().connect([tracker, piano_roll, automation](int index) {
        tracker->set_visible(index == 0);
        piano_roll->set_visible(index == 1);
        automation->set_visible(index == 2);
    });

    editor_body->append(tracker);
    editor_body->append(piano_roll);
    editor_body->append(automation);
    stack->append(tabs);
    stack->append(editor_body);
    return stack;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_mixer()
{
    auto mixer = Box::vertical(8.0F);
    mixer->set_debug_name("gridphonic.mixer");
    mixer->set_padding(nk::Insets::uniform(8.0F));
    mixer->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    mixer->set_vertical_size_policy(nk::SizePolicy::Expanding);
    append_heading(mixer, "Mixer", "gridphonic.mixer.heading");

    const std::array tracks{"Track 1", "Track 2", "Track 3", "Master"};
    for (std::string_view track : tracks) {
        auto strip = Box::vertical(4.0F);
        strip->set_debug_name("gridphonic.mixer.strip");
        strip->append(label(std::string{track}, "gridphonic.mixer.track"));
        auto gain = nk::Slider::create(nk::Orientation::Horizontal);
        gain->set_range(-24.0, 6.0);
        gain->set_value(track == std::string_view{"Master"} ? -3.0 : -6.0);
        gain->set_step(0.5);
        gain->set_debug_name("gridphonic.mixer.gain");
        gain->ensure_accessible().set_role(nk::AccessibleRole::Slider);
        gain->ensure_accessible().set_name(std::string{track} + " gain");
        strip->append(gain);

        auto toggles = Box::horizontal(4.0F);
        toggles->append(checkbox("Mute", "gridphonic.mixer.mute", false));
        toggles->append(checkbox("Solo", "gridphonic.mixer.solo", false));
        strip->append(toggles);
        mixer->append(strip);
        mixer->append(separator(nk::Orientation::Horizontal));
    }
    auto padded = inset(mixer, nk::Insets::symmetric(8.0F, 10.0F));
    padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    padded->set_vertical_size_policy(nk::SizePolicy::Expanding);
    return padded;
}

[[nodiscard]] std::shared_ptr<nk::Widget> build_render_strip()
{
    auto strip = Box::horizontal(8.0F);
    strip->set_debug_name("gridphonic.render_strip");
    strip->set_padding(nk::Insets::symmetric(6.0F, 8.0F));
    strip->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    strip->set_vertical_size_policy(nk::SizePolicy::Fixed);

    auto progress = nk::ProgressBar::create();
    progress->set_fraction(0.0F);
    progress->set_debug_name("gridphonic.render_progress");
    progress->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    progress->set_vertical_size_policy(nk::SizePolicy::Fixed);
    progress->ensure_accessible().set_role(nk::AccessibleRole::ProgressBar);
    progress->ensure_accessible().set_name("Render progress");

    strip->append(label("Export", "gridphonic.render.label"));
    strip->append(progress);
    strip->append(label("Float WAV 32-bit", "gridphonic.render.format"));
    strip->append(label("TPDF off", "gridphonic.render.dither"));
    auto padded = inset(strip, nk::Insets::symmetric(4.0F, 8.0F));
    padded->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    padded->set_vertical_size_policy(nk::SizePolicy::Fixed);
    return padded;
}

[[nodiscard]] std::shared_ptr<nk::Widget>
build_workstation(gridphonic::app::AppController& controller,
                  gridphonic::app::IApplicationLogger& logger)
{
    auto status_bar = nk::StatusBar::create();
    status_bar->set_debug_name("gridphonic.status_bar");
    status_bar->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    status_bar->set_vertical_size_policy(nk::SizePolicy::Fixed);
    status_bar->set_segments(
        {"Ready", std::string{controller.playback_backend_name()}, "48 kHz", "0 xruns"});
    status_bar->ensure_accessible().set_role(nk::AccessibleRole::Status);
    status_bar->ensure_accessible().set_name("Application status");

    std::shared_ptr<nk::Label> project_label;
    std::shared_ptr<nk::Label> transport_label;
    auto project_strip = build_project_strip(controller, project_label, transport_label);
    auto toolbar =
        build_transport_bar(controller, project_label, transport_label, status_bar, logger);

    auto left_sidebar = Box::vertical(8.0F);
    left_sidebar->set_debug_name("gridphonic.left_sidebar");
    left_sidebar->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    left_sidebar->set_vertical_size_policy(nk::SizePolicy::Expanding);
    left_sidebar->append(build_order_list());
    left_sidebar->append(separator(nk::Orientation::Horizontal));
    left_sidebar->append(build_instrument_browser());

    auto main_center = Box::vertical(8.0F);
    main_center->set_debug_name("gridphonic.center");
    main_center->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    main_center->set_vertical_size_policy(nk::SizePolicy::Expanding);
    auto editor_area = build_editor_area();
    main_center->append(editor_area);
    main_center->append(build_render_strip());

    auto right_sidebar = build_mixer();

    auto center_split = nk::SplitView::create(nk::Orientation::Horizontal);
    center_split->set_debug_name("gridphonic.center_right_split");
    center_split->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    center_split->set_vertical_size_policy(nk::SizePolicy::Expanding);
    center_split->set_start_child(main_center);
    center_split->set_end_child(right_sidebar);
    center_split->set_position(0.76F);
    center_split->set_min_start_size(520.0F);
    center_split->set_min_end_size(220.0F);

    auto workspace = nk::SplitView::create(nk::Orientation::Horizontal);
    workspace->set_debug_name("gridphonic.workspace_split");
    workspace->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    workspace->set_vertical_size_policy(nk::SizePolicy::Expanding);
    workspace->set_start_child(left_sidebar);
    workspace->set_end_child(center_split);
    workspace->set_position(0.22F);
    workspace->set_min_start_size(220.0F);
    workspace->set_min_end_size(720.0F);

    auto root = Box::vertical(0.0F);
    root->set_debug_name("gridphonic.main_window");
    root->set_horizontal_size_policy(nk::SizePolicy::Expanding);
    root->set_vertical_size_policy(nk::SizePolicy::Expanding);
    root->ensure_accessible().set_role(nk::AccessibleRole::Window);
    root->ensure_accessible().set_name("Gridphonic main window");
    root->append(toolbar);
    root->append(project_strip);
    root->append(separator(nk::Orientation::Horizontal));
    root->append(workspace);
    root->append(status_bar);
    return root;
}

int run_frontend(int argc, char** argv, gridphonic::app::AppController& controller,
                 gridphonic::app::IApplicationLogger& logger)
{
    const auto arguments = std::span<char*>{argv, static_cast<std::size_t>(argc)};
    const bool smoke = has_argument(arguments, "--smoke");
    const std::string_view screenshot_path = argument_value(arguments, "--screenshot");
    log_frontend_start(logger, smoke);

    nk::Application application(argc, argv);
    nk::Window window({
        .title = "Gridphonic",
        .width = 1280,
        .height = 820,
    });

    auto close_connection =
        window.on_close_requested().connect([&application] { application.quit(0); });
    static_cast<void>(close_connection);

    window.set_child(build_workstation(controller, logger));
    window.present();

    if (!screenshot_path.empty()) {
        const auto result = window.inspector().save_debug_screenshot_ppm_file(screenshot_path);
        if (result) {
            const std::array fields{
                gridphonic::app::LogField{.key = "path", .value = std::string{screenshot_path}},
            };
            logger.info("ui.diagnostics", "debug screenshot saved", fields);
        } else {
            const std::array fields{
                gridphonic::app::LogField{.key = "path", .value = std::string{screenshot_path}},
                gridphonic::app::LogField{.key = "error", .value = result.error()},
            };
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
