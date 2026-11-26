#pragma once

/// @file ui_editors.hpp
/// @brief Dense custom editor surfaces drawn via SnapshotContext: the tracker
/// pattern grid, the piano-roll MIDI editor, and mixer channel strips.

#include "app/application.hpp"
#include "ui_widgets.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace gridphonic::frontend {

/// Interpolate the 3-stop meter gradient (t: 0 = bottom/green, 1 = top/clip).
[[nodiscard]] inline nk::Color meter_color(const Palette& p, float t)
{
    if (t < 0.76F) {
        return mix(p.state_ok, p.meter_mid, t / 0.76F);
    }
    return mix(p.meter_mid, p.state_clip, (t - 0.76F) / 0.24F);
}

/// Project-backed tracker. Rendering and cursor state stay on the UI thread.
class TrackerGrid final : public CanvasBase
{
  public:
    [[nodiscard]] static std::shared_ptr<TrackerGrid> create(Palette palette,
                                                             app::AppController& controller)
    {
        auto widget = std::shared_ptr<TrackerGrid>(new TrackerGrid(palette, controller));
        widget->set_debug_name("gridphonic.tracker_grid");
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Expanding);
        widget->ensure_accessible().set_role(nk::AccessibleRole::Grid);
        widget->ensure_accessible().set_name("Tracker pattern editor");
        return widget;
    }
    nk::Signal<std::string>& on_selection_changed()
    {
        return selection_changed_;
    }
    nk::Signal<>& on_edited()
    {
        return edited_;
    }
    void set_editing_enabled(bool enabled)
    {
        editing_enabled_ = enabled;
    }
    void set_pattern(core::EntityId id)
    {
        if (id != pattern_id_) {
            selected_row_ = 0;
            selected_channel_ = 0;
            first_row_ = 0;
            first_channel_ = 0;
        }
        pattern_id_ = id;
        announce_selection();
        // The same id can now denote a pattern of another, smaller project.
        keep_cursor_visible();
        queue_redraw();
    }
    void announce_selection()
    {
        const auto* pattern = controller_.project().find_pattern(pattern_id_);
        std::string text = "No pattern. Use + Pattern to begin.";
        if (pattern) {
            selected_row_ =
                std::min(selected_row_, static_cast<std::size_t>(pattern->data.rows() - 1));
            selected_channel_ =
                std::min(selected_channel_, static_cast<std::size_t>(pattern->data.channels() - 1));
            text = pattern->name + " Row " + hex(selected_row_) + " CH" +
                   std::to_string(selected_channel_ + 1) + " " +
                   note_text(pattern->data.cell(static_cast<std::uint16_t>(selected_row_),
                                                static_cast<std::uint16_t>(selected_channel_)));
        }
        ensure_accessible().set_description(text);
        selection_changed_.emit(text);
    }
    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& constraints) const override
    {
        const auto size = constraints.constrain({820.0F, 370.0F});
        return {360.0F, 120.0F, size.width, size.height};
    }
    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        const auto* pattern = controller_.project().find_pattern(pattern_id_);
        if (event.type == nk::MouseEvent::Type::Scroll) {
            return scroll(event, pattern);
        }
        if (!pattern || event.button != 1 || event.type != nk::MouseEvent::Type::Press ||
            !allocation().contains({event.x, event.y})) {
            return false;
        }
        grab_focus();
        const float y = event.y - allocation().y - header_height_;
        const float x = event.x - allocation().x - gutter_width_;
        if (y < 0 || x < 0) {
            return true;
        }
        selected_row_ = std::min(first_row_ + static_cast<std::size_t>(y / row_height_),
                                 static_cast<std::size_t>(pattern->data.rows() - 1));
        selected_channel_ = std::min(first_channel_ + static_cast<std::size_t>(x / channel_width()),
                                     static_cast<std::size_t>(pattern->data.channels() - 1));
        announce_selection();
        queue_redraw();
        return true;
    }
    bool handle_key_event(const nk::KeyEvent& event) override
    {
        if (event.type != nk::KeyEvent::Type::Press ||
            (event.modifiers & (nk::Modifiers::Ctrl | nk::Modifiers::Super | nk::Modifiers::Alt)) !=
                nk::Modifiers::None) {
            return false;
        }
        const auto* pattern = controller_.project().find_pattern(pattern_id_);
        if (!pattern) {
            return false;
        }
        switch (event.key) {
        case nk::KeyCode::Left:
            if (selected_channel_ > 0) {
                --selected_channel_;
            }
            break;
        case nk::KeyCode::Right:
            selected_channel_ = std::min(selected_channel_ + 1,
                                         static_cast<std::size_t>(pattern->data.channels() - 1));
            break;
        case nk::KeyCode::Up:
            if (selected_row_ > 0) {
                --selected_row_;
            }
            break;
        case nk::KeyCode::Down:
            selected_row_ =
                std::min(selected_row_ + 1, static_cast<std::size_t>(pattern->data.rows() - 1));
            break;
        case nk::KeyCode::PageUp:
            selected_row_ = selected_row_ > 8 ? selected_row_ - 8 : 0;
            break;
        case nk::KeyCode::PageDown:
            selected_row_ =
                std::min(selected_row_ + 8, static_cast<std::size_t>(pattern->data.rows() - 1));
            break;
        case nk::KeyCode::Home:
            selected_row_ = 0;
            break;
        case nk::KeyCode::End:
            selected_row_ = pattern->data.rows() - 1;
            break;
        case nk::KeyCode::Return:
            edit_armed_ = !edit_armed_;
            break;
        case nk::KeyCode::Escape:
            edit_armed_ = false;
            break;
        case nk::KeyCode::LeftBracket:
            octave_ = std::max(0, octave_ - 1);
            break;
        case nk::KeyCode::RightBracket:
            octave_ = std::min(8, octave_ + 1);
            break;
        default:
            return enter_note(event.key);
        }
        keep_cursor_visible();
        announce_selection();
        queue_redraw();
        return true;
    }
    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        ctx.add_color_rect(b, palette_.bg_grid);
        const auto font = mono(12.0F, nk::FontWeight::Regular);
        const auto* pattern = controller_.project().find_pattern(pattern_id_);
        if (!pattern) {
            draw_text_centered(ctx, b, "Use + Pattern to start composing", palette_.text_secondary,
                               font);
            return;
        }
        const float width = channel_width();
        const std::size_t first_column =
            std::min(first_channel_, static_cast<std::size_t>(pattern->data.channels() - 1));
        const auto visible_channels = std::min<std::size_t>(
            static_cast<std::size_t>(pattern->data.channels()) - first_column, channel_columns);
        for (std::size_t column = 0; column < visible_channels; ++column) {
            const auto channel = first_column + column;
            const auto track = controller_.project().find_track(pattern->channel_tracks[channel]);
            const float x = b.x + gutter_width_ + static_cast<float>(column) * width;
            draw_text_vcentered(ctx, {x + 8.0F, b.y}, header_height_, track ? track->name : "Track",
                                palette_.text_secondary, font);
            for (std::size_t row = first_row_;
                 row < pattern->data.rows() && row - first_row_ < visible_rows(); ++row) {
                const float y =
                    b.y + header_height_ + static_cast<float>(row - first_row_) * row_height_;
                if (column == 0) {
                    if (row % 4 == 0) {
                        ctx.add_color_rect({b.x, y, b.width, row_height_}, palette_.phrase_row());
                    }
                    draw_text_vcentered(ctx, {b.x + 5.0F, y}, row_height_, hex(row),
                                        palette_.text_dim, font);
                }
                if (row == selected_row_ && channel == selected_channel_) {
                    const nk::Rect cell{x + 2.0F, y + 1.0F, width - 4.0F, row_height_ - 2.0F};
                    ctx.add_color_rect(cell, palette_.accent_cell());
                    ctx.add_border(cell, edit_armed_ ? palette_.state_warn : palette_.accent, 1.0F,
                                   2.0F);
                }
                const auto& cell = pattern->data.cell(static_cast<std::uint16_t>(row),
                                                      static_cast<std::uint16_t>(channel));
                const std::string text = note_text(cell) + "  " +
                                         (cell.instrument ? hex(*cell.instrument) : "..") + " " +
                                         (cell.volume ? hex(*cell.volume) : "..");
                draw_text_vcentered(ctx, {x + 8.0F, y}, row_height_, text,
                                    cell.note ? palette_.text_primary : palette_.text_dim, font);
            }
        }
        draw_text_vcentered(ctx, {b.x + 8.0F, b.bottom() - 24.0F}, 24.0F,
                            "Enter: " + std::string{edit_armed_ ? "editing" : "navigation"} +
                                " | Z-M: notes | [ ] octave " + std::to_string(octave_) +
                                " | 1: off  2: cut  Del: clear",
                            palette_.text_tertiary, mono(10.0F, nk::FontWeight::Regular));
    }

  private:
    TrackerGrid(Palette palette, app::AppController& controller)
        : palette_(palette), controller_(controller)
    {
    }
    [[nodiscard]] static std::string hex(std::size_t value)
    {
        constexpr std::string_view digits = "0123456789ABCDEF";
        std::string text;
        do {
            text.insert(text.begin(), digits[value % 16]);
            value /= 16;
        } while (value != 0);
        if (text.size() < 2) {
            text.insert(text.begin(), '0');
        }
        return text;
    }
    [[nodiscard]] static std::string note_text(const core::PatternCell& cell)
    {
        if (cell.note_action == core::NoteAction::Off) {
            return "OFF";
        }
        if (cell.note_action == core::NoteAction::Cut) {
            return "CUT";
        }
        if (!cell.note) {
            return "...";
        }
        constexpr std::array<std::string_view, 12> names{"C-", "C#", "D-", "D#", "E-", "F-",
                                                         "F#", "G-", "G#", "A-", "A#", "B-"};
        return std::string{names[*cell.note % 12]} +
               std::to_string(static_cast<int>(*cell.note) / 12 - 1);
    }
    [[nodiscard]] float channel_width() const
    {
        const auto* pattern = controller_.project().find_pattern(pattern_id_);
        const auto count = pattern != nullptr
                               ? std::min<std::size_t>(pattern->data.channels(), channel_columns)
                               : 1;
        return std::max(1.0F, (allocation().width - gutter_width_) / static_cast<float>(count));
    }
    [[nodiscard]] std::size_t visible_rows() const
    {
        return static_cast<std::size_t>(std::max(
            1.0F, std::floor((allocation().height - header_height_ - 24.0F) / row_height_)));
    }
    /// Highest row that can be the top of the viewport without looking past the last row.
    [[nodiscard]] std::size_t last_first_row(const core::SongPattern& pattern) const
    {
        const auto rows = static_cast<std::size_t>(pattern.data.rows());
        const std::size_t visible = visible_rows();
        return rows > visible ? rows - visible : 0;
    }
    /// Highest channel that can be the leftmost one without leaving empty columns.
    [[nodiscard]] static std::size_t last_first_channel(const core::SongPattern& pattern)
    {
        const auto channels = static_cast<std::size_t>(pattern.data.channels());
        return channels > channel_columns ? channels - channel_columns : 0;
    }
    /// Scrolls the viewport without moving the cursor.
    bool scroll(const nk::MouseEvent& event, const core::SongPattern* pattern)
    {
        if (pattern == nullptr || !allocation().contains({event.x, event.y})) {
            return false;
        }
        // As in NodalKit's ScrollArea: pixel deltas for precise devices, 40 px per step otherwise.
        const float step = event.precise_scrolling ? 1.0F : 40.0F;
        scroll_carry_ += event.scroll_dy * step / row_height_;
        const double rows = std::trunc(scroll_carry_);
        scroll_carry_ -= static_cast<float>(rows);
        first_row_ =
            clamped_offset(static_cast<double>(first_row_) - rows, last_first_row(*pattern));
        first_channel_ = clamped_offset(static_cast<double>(first_channel_) -
                                            event.scroll_dx * step / channel_width(),
                                        last_first_channel(*pattern));
        queue_redraw();
        return true;
    }
    [[nodiscard]] static std::size_t clamped_offset(double offset, std::size_t limit)
    {
        if (!(offset > 0.0)) {
            return 0; // also covers NaN
        }
        return offset >= static_cast<double>(limit) ? limit : static_cast<std::size_t>(offset);
    }
    void keep_cursor_visible()
    {
        const auto* pattern = controller_.project().find_pattern(pattern_id_);
        if (pattern == nullptr) {
            return;
        }
        const std::size_t visible = visible_rows();
        if (selected_row_ < first_row_) {
            first_row_ = selected_row_;
        }
        if (selected_row_ >= first_row_ + visible) {
            first_row_ = selected_row_ - visible + 1;
        }
        // The viewport never looks past the end of the pattern.
        first_row_ = std::min(first_row_, last_first_row(*pattern));
        if (selected_channel_ < first_channel_) {
            first_channel_ = selected_channel_;
        }
        if (selected_channel_ >= first_channel_ + channel_columns) {
            first_channel_ = selected_channel_ - (channel_columns - 1);
        }
        first_channel_ = std::min(first_channel_, last_first_channel(*pattern));
    }
    bool enter_note(nk::KeyCode key)
    {
        if (!edit_armed_ || !editing_enabled_) {
            return false;
        }
        const auto* pattern = controller_.project().find_pattern(pattern_id_);
        if (!pattern) {
            return false;
        }
        auto cell = pattern->data.cell(static_cast<std::uint16_t>(selected_row_),
                                       static_cast<std::uint16_t>(selected_channel_));
        constexpr std::array keys{nk::KeyCode::Z, nk::KeyCode::S, nk::KeyCode::X, nk::KeyCode::D,
                                  nk::KeyCode::C, nk::KeyCode::V, nk::KeyCode::G, nk::KeyCode::B,
                                  nk::KeyCode::H, nk::KeyCode::N, nk::KeyCode::J, nk::KeyCode::M};
        const auto key_it = std::ranges::find(keys, key);
        if (key_it != keys.end()) {
            cell.note = static_cast<std::uint8_t>(static_cast<std::ptrdiff_t>(octave_ + 1) * 12 +
                                                  std::distance(keys.begin(), key_it));
            cell.note_action = core::NoteAction::None;
        } else if (key == nk::KeyCode::Num1 || key == nk::KeyCode::Num2) {
            cell.note.reset();
            cell.note_action =
                key == nk::KeyCode::Num1 ? core::NoteAction::Off : core::NoteAction::Cut;
        } else if (key == nk::KeyCode::Delete || key == nk::KeyCode::Backspace) {
            cell = {};
        } else {
            return false;
        }
        const auto result =
            controller_.edit_cell(pattern_id_, static_cast<std::uint16_t>(selected_row_),
                                  static_cast<std::uint16_t>(selected_channel_), cell);
        if (!result) {
            selection_changed_.emit(result.error());
            return true;
        }
        // A command replaces the project; do not retain a pointer into its old storage.
        const auto* updated = controller_.project().find_pattern(pattern_id_);
        if (updated) {
            selected_row_ =
                std::min(selected_row_ + 1, static_cast<std::size_t>(updated->data.rows() - 1));
        }
        keep_cursor_visible();
        edited_.emit();
        announce_selection();
        queue_redraw();
        return true;
    }
    static constexpr float gutter_width_ = 34.0F;
    static constexpr float header_height_ = 26.0F;
    static constexpr float row_height_ = 19.0F;
    static constexpr std::size_t channel_columns = 4;
    Palette palette_;
    app::AppController& controller_;
    core::EntityId pattern_id_{};
    std::size_t selected_row_{};
    std::size_t selected_channel_{};
    std::size_t first_row_{};
    std::size_t first_channel_{};
    int octave_ = 4;
    bool edit_armed_ = false;
    bool editing_enabled_ = true;
    float scroll_carry_ = 0.0F; // rows not yet consumed by whole-row scrolling
    nk::Signal<std::string> selection_changed_;
    nk::Signal<> edited_;
};

/// Piano-roll MIDI editor with a pinned key column and beat ruler.
class PianoRoll final : public CanvasBase
{
  public:
    [[nodiscard]] static std::shared_ptr<PianoRoll> create(Palette palette)
    {
        auto widget = std::shared_ptr<PianoRoll>(new PianoRoll(palette));
        widget->set_debug_name("gridphonic.piano_roll");
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Expanding);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::Grid);
        a.set_name("Piano roll editor");
        a.set_description("Lead track, 1 bar, C4 to C5, note C5 selected");
        return widget;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& constraints) const override
    {
        const float natural_h = ruler_h_ + (row_h_ * key_count_) + 4.0F;
        const float natural_w = key_col_ + (col_w_ * cols_) + 4.0F;
        const auto n = constraints.constrain({natural_w, natural_h});
        return {key_col_ + (col_w_ * 8.0F), std::min(natural_h, n.height), n.width, n.height};
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        ctx.add_color_rect(b, palette_.bg_grid);
        draw_lanes(ctx, b);
        draw_grid_lines(ctx, b);
        draw_ruler(ctx, b);
        draw_keys(ctx, b);
        draw_notes(ctx, b);
        draw_playhead(ctx, b);
        if (is_focused()) {
            ctx.add_border(b, with_alpha(palette_.accent, 0.7F), 1.5F, 0.0F);
        }
    }

  private:
    struct Key
    {
        const char* label;
        bool black;
    };
    struct Note
    {
        int row;
        int col;
        int len;
        bool selected;
    };

    explicit PianoRoll(Palette palette) : palette_(palette) {}

    void draw_lanes(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        for (int r = 0; r < static_cast<int>(key_count_); ++r) {
            if (keys_[static_cast<std::size_t>(r)].black) {
                const float y = b.y + ruler_h_ + (row_h_ * static_cast<float>(r));
                ctx.add_color_rect({b.x + key_col_, y, b.width - key_col_, row_h_},
                                   with_alpha(palette_.mute_wash(), 0.03F));
            }
        }
    }

    void draw_grid_lines(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        const float lane_h = row_h_ * key_count_;
        for (int c = 0; c <= static_cast<int>(cols_); ++c) {
            const float x = b.x + key_col_ + (col_w_ * static_cast<float>(c));
            const bool beat = c % 4 == 0;
            ctx.add_color_rect({x, b.y + ruler_h_, 1.0F, lane_h},
                               with_alpha(palette_.mute_wash(), beat ? 0.10F : 0.045F));
        }
        for (int r = 0; r <= static_cast<int>(key_count_); ++r) {
            const float y = b.y + ruler_h_ + (row_h_ * static_cast<float>(r));
            ctx.add_color_rect({b.x + key_col_, y, b.width - key_col_, 1.0F},
                               with_alpha(palette_.mute_wash(), 0.026F));
        }
    }

    void draw_ruler(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        ctx.add_color_rect({b.x + key_col_, b.y, b.width - key_col_, ruler_h_}, palette_.bg_grid);
        const auto f = mono(9.0F, nk::FontWeight::Regular);
        const std::array<const char*, 4> beats{"1.1", "1.2", "1.3", "1.4"};
        for (int beat = 0; beat < 4; ++beat) {
            const float x = b.x + key_col_ + (col_w_ * static_cast<float>(beat * 4)) + 3.0F;
            draw_text_vcentered(ctx, {x, b.y}, ruler_h_, beats[static_cast<std::size_t>(beat)],
                                palette_.text_dim, f);
        }
        ctx.add_color_rect({b.x, b.y + ruler_h_ - 1.0F, b.width, 1.0F}, palette_.border_hairline);
    }

    void draw_keys(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        const auto f = mono(9.0F, nk::FontWeight::Regular);
        for (int r = 0; r < static_cast<int>(key_count_); ++r) {
            const auto& key = keys_[static_cast<std::size_t>(r)];
            const float y = b.y + ruler_h_ + (row_h_ * static_cast<float>(r));
            const auto bg = key.black ? (palette_.dark ? nk::Color::from_rgb(0x0d, 0x0d, 0x11)
                                                       : nk::Color::from_rgb(0xe9, 0xea, 0xee))
                                      : (palette_.dark ? nk::Color::from_rgb(0x1c, 0x1c, 0x23)
                                                       : nk::Color::from_rgb(0xff, 0xff, 0xff));
            ctx.add_color_rect({b.x, y, key_col_, row_h_}, bg);
            const auto tcol = key.black ? palette_.text_dim : palette_.text_tertiary;
            const float tw = text_width(key.label, f);
            draw_text_vcentered(ctx, {b.x + key_col_ - 8.0F - tw, y}, row_h_, key.label, tcol, f);
            ctx.add_color_rect({b.x, y, key_col_, 1.0F}, palette_.dark
                                                             ? nk::Color::from_rgb(0x06, 0x06, 0x08)
                                                             : palette_.border_hairline);
        }
        ctx.add_color_rect({b.x + key_col_ - 1.0F, b.y, 1.0F, b.height}, palette_.border_hairline);
    }

    void draw_notes(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        for (const auto& note : notes_) {
            const float x = b.x + key_col_ + (col_w_ * static_cast<float>(note.col)) + 1.0F;
            const float y = b.y + ruler_h_ + (row_h_ * static_cast<float>(note.row)) + 1.0F;
            const float w = (col_w_ * static_cast<float>(note.len)) - 2.0F;
            const nk::Rect r{x, y, w, row_h_ - 2.0F};
            ctx.add_rounded_rect(r, note.selected ? palette_.accent_hover : palette_.accent, 2.0F);
            ctx.add_border(r,
                           with_alpha(palette_.dark ? nk::Color::from_rgb(0, 0, 0)
                                                    : nk::Color::from_rgb(255, 255, 255),
                                      0.35F),
                           1.0F, 2.0F);
        }
    }

    void draw_playhead(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        const float x = b.x + key_col_ + (col_w_ * 6.0F);
        const float top = b.y + ruler_h_;
        const float h = row_h_ * key_count_;
        ctx.add_shadow({x - 1.0F, top, 2.0F, h}, with_alpha(palette_.accent, 0.6F), 0.0F, 0.0F,
                       8.0F, 0.0F, 0.0F);
        ctx.add_color_rect({x - 1.0F, top, 2.0F, h}, palette_.accent);
    }

    Palette palette_;
    static constexpr float ruler_h_ = 20.0F;
    static constexpr float row_h_ = 15.0F;
    static constexpr float key_col_ = 56.0F;
    static constexpr float col_w_ = 34.0F;
    static constexpr float cols_ = 16.0F;
    static constexpr std::size_t key_count_ = 18;

    // Keys top -> bottom: C5 .. G3.
    static constexpr std::array<Key, 18> keys_{{
        {"C5", false},
        {"B4", false},
        {"A#4", true},
        {"A4", false},
        {"G#4", true},
        {"G4", false},
        {"F#4", true},
        {"F4", false},
        {"E4", false},
        {"D#4", true},
        {"D4", false},
        {"C#4", true},
        {"C4", false},
        {"B3", false},
        {"A#3", true},
        {"A3", false},
        {"G#3", true},
        {"G3", false},
    }};
    // Rows for C4 = index 12, E4 = 8, G4 = 5, C5 = 0, D4 = 10.
    static constexpr std::array<Note, 8> notes_{{
        {12, 0, 2, false},
        {8, 2, 2, false},
        {5, 4, 2, false},
        {0, 6, 2, true},
        {5, 8, 1, false},
        {8, 9, 1, false},
        {10, 10, 2, false},
        {12, 12, 4, false},
    }};
};

/// Mixer channel strip: dB chip, meter, fader, pan chip, mute/solo.
class MixerStrip final : public CanvasBase
{
  public:
    struct Config
    {
        std::string name;
        float level = 0.5F;
        float level_r = 0.5F; ///< right channel (master only)
        std::string db;
        std::string pan;
        bool muted = false;
        bool soloed = false;
        bool master = false;
    };

    [[nodiscard]] static std::shared_ptr<MixerStrip> create(Palette palette, Config cfg)
    {
        auto widget = std::shared_ptr<MixerStrip>(new MixerStrip(palette, std::move(cfg)));
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::None);
        a.set_name(widget->cfg_.name + " channel strip");
        return widget;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        // Minimum widths keep four track strips plus the wider Master strip
        // inside the fixed 316 px mixer (design handoff §1d: ~50 px tracks,
        // 66 px Master). 0.7.x honors minimum widths and container padding,
        // so oversized minimums overflowed the panel and clipped Master.
        const float w = cfg_.master ? 66.0F : 50.0F;
        return {w, height_, w + 40.0F, height_};
    }

    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        if (event.type != nk::MouseEvent::Type::Press || event.button != 1) {
            return false;
        }
        const nk::Point p{event.x, event.y};
        Layout l = layout();
        if (l.mute.contains(p)) {
            cfg_.muted = !cfg_.muted;
            grab_focus();
            queue_redraw();
            return true;
        }
        if (l.solo.contains(p)) {
            cfg_.soloed = !cfg_.soloed;
            grab_focus();
            queue_redraw();
            return true;
        }
        if (l.fader.contains(p)) {
            grab_focus();
            cfg_.level = std::clamp(1.0F - ((p.y - l.fader.y) / l.fader.height), 0.0F, 1.0F);
            queue_redraw();
            return true;
        }
        return false;
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        Layout l = layout();

        // Strip card.
        ctx.add_rounded_rect(b, palette_.bg_mixer_strip, 8.0F);
        if (cfg_.master) {
            ctx.add_border(b, with_alpha(palette_.accent, 0.5F), 1.0F, 8.0F);
        } else {
            ctx.add_border(b, palette_.border_hairline, 1.0F, 8.0F);
        }

        // Name + dB readout.
        const auto name_col = cfg_.master ? palette_.accent : palette_.text_secondary;
        draw_text_centered(ctx, {b.x, l.name_y, b.width, 14.0F}, cfg_.master ? "MASTER" : cfg_.name,
                           name_col, sans(10.5F, nk::FontWeight::SemiBold));
        ctx.add_rounded_rect(l.db_chip, palette_.bg_input, 4.0F);
        draw_text_centered(ctx, l.db_chip, cfg_.db, palette_.accent,
                           mono(9.0F, nk::FontWeight::SemiBold));

        // Meter(s) + fader.
        if (cfg_.master) {
            draw_meter(ctx, l.meter, cfg_.level);
            draw_meter(ctx, l.meter2, cfg_.level_r);
        } else {
            draw_meter(ctx, l.meter, cfg_.level);
        }
        draw_fader(ctx, l.fader);

        // Pan chip.
        ctx.add_rounded_rect(l.pan_chip, palette_.bg_input, 4.0F);
        draw_text_centered(ctx, l.pan_chip, cfg_.master ? "L / R" : cfg_.pan,
                           palette_.text_secondary, mono(9.0F, nk::FontWeight::Regular));

        // Mute / Solo.
        draw_toggle(ctx, l.mute, "M", cfg_.muted, palette_.state_warn, palette_.state_warn_text);
        draw_toggle(ctx, l.solo, "S", cfg_.soloed, palette_.accent, palette_.accent);

        if (is_focused()) {
            ctx.add_border(b, with_alpha(palette_.accent, 0.55F), 1.5F, 8.0F);
        }
    }

  private:
    struct Layout
    {
        float name_y;
        nk::Rect db_chip;
        nk::Rect meter;
        nk::Rect meter2;
        nk::Rect fader;
        nk::Rect pan_chip;
        nk::Rect mute;
        nk::Rect solo;
    };

    MixerStrip(Palette palette, Config cfg) : palette_(palette), cfg_(std::move(cfg)) {}

    [[nodiscard]] Layout layout() const
    {
        const auto b = allocation();
        const float pad = 7.0F;
        const float ix = b.x + pad;
        const float iw = b.width - (pad * 2.0F);
        Layout l{};
        l.name_y = b.y + 7.0F;
        l.db_chip = {ix, b.y + 24.0F, iw, 15.0F};
        const float meter_top = b.y + 46.0F;
        const float meter_h = 120.0F;
        const float meter_w = 9.0F;
        if (cfg_.master) {
            l.meter = {ix, meter_top, meter_w, meter_h};
            l.meter2 = {ix + meter_w + 2.0F, meter_top, meter_w, meter_h};
            l.fader = {ix + (meter_w * 2.0F) + 8.0F, meter_top, iw - (meter_w * 2.0F) - 8.0F,
                       meter_h};
        } else {
            l.meter = {ix, meter_top, meter_w, meter_h};
            l.fader = {ix + meter_w + 8.0F, meter_top, iw - meter_w - 8.0F, meter_h};
        }
        const float pan_y = meter_top + meter_h + 8.0F;
        l.pan_chip = {ix, pan_y, iw, 16.0F};
        const float ms_y = pan_y + 22.0F;
        const float ms_w = (iw - 4.0F) * 0.5F;
        l.mute = {ix, ms_y, ms_w, 19.0F};
        l.solo = {ix + ms_w + 4.0F, ms_y, ms_w, 19.0F};
        return l;
    }

    void draw_meter(nk::SnapshotContext& ctx, nk::Rect r, float level) const
    {
        ctx.add_rounded_rect(r, palette_.meter_trough, 2.0F);
        const float fill_h = r.height * std::clamp(level, 0.0F, 1.0F);
        const float band = 2.0F;
        const int bands = static_cast<int>(fill_h / band);
        for (int i = 0; i < bands; ++i) {
            const float yy = static_cast<float>(i) * band;
            const float t = yy / r.height; // position from bottom of the meter
            const nk::Rect seg{r.x, r.bottom() - yy - band, r.width, band};
            ctx.add_color_rect(seg, meter_color(palette_, std::clamp(t, 0.0F, 1.0F)));
        }
    }

    void draw_fader(nk::SnapshotContext& ctx, nk::Rect r) const
    {
        const float track_w = 6.0F;
        const float tx = r.x + ((r.width - track_w) * 0.5F);
        ctx.add_rounded_rect({tx, r.y, track_w, r.height},
                             palette_.dark ? nk::Color::from_rgb(0x26, 0x26, 0x2f)
                                           : nk::Color::from_rgb(0xc9, 0xcc, 0xd3),
                             3.0F);
        const float thumb_h = 18.0F;
        const float thumb_w = 17.0F;
        const float ty = r.y + ((1.0F - std::clamp(cfg_.level, 0.0F, 1.0F)) * (r.height - thumb_h));
        const nk::Rect thumb{r.x + ((r.width - thumb_w) * 0.5F), ty, thumb_w, thumb_h};
        ctx.add_shadow(thumb, with_alpha(nk::Color::from_rgb(0, 0, 0), 0.5F), 0.0F, 1.0F, 3.0F,
                       0.0F, 3.0F);
        ctx.add_rounded_rect(thumb,
                             cfg_.master ? palette_.accent
                                         : (palette_.dark ? nk::Color::from_rgb(0x3a, 0x3a, 0x46)
                                                          : nk::Color::from_rgb(0xf4, 0xf5, 0xf7)),
                             3.0F);
        ctx.add_border(thumb,
                       cfg_.master ? palette_.accent
                                   : (palette_.dark ? nk::Color::from_rgb(0x50, 0x50, 0x5c)
                                                    : nk::Color::from_rgb(0xc0, 0xc3, 0xca)),
                       1.0F, 3.0F);
    }

    /// Active toggles wash/border in `accent` (indicator role) but draw the
    /// glyph in `text_color` (text role — pass the `*_text` variant for state
    /// colors per COLOR_TOKEN_SPEC.md §5).
    void draw_toggle(nk::SnapshotContext& ctx, nk::Rect r, const char* text, bool active,
                     nk::Color accent, nk::Color text_color) const
    {
        if (active) {
            ctx.add_rounded_rect(r, with_alpha(accent, 0.22F), 4.0F);
            ctx.add_border(r, accent, 1.0F, 4.0F);
            draw_text_centered(ctx, r, text, text_color, mono(10.0F, nk::FontWeight::SemiBold));
        } else {
            ctx.add_rounded_rect(r, palette_.bg_input, 4.0F);
            ctx.add_border(r, palette_.border_line, 1.0F, 4.0F);
            draw_text_centered(ctx, r, text, palette_.text_dim,
                               mono(10.0F, nk::FontWeight::SemiBold));
        }
    }

    Palette palette_;
    Config cfg_;
    static constexpr float height_ = 214.0F;
};

} // namespace gridphonic::frontend
