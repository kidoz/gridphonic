#pragma once

/// @file ui_editors.hpp
/// @brief Dense custom editor surfaces drawn via SnapshotContext: the tracker
/// pattern grid, the piano-roll MIDI editor, and mixer channel strips.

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

/// Tracker pattern editor — 4 channels x 16 rows of `note inst vel fx` cells.
class TrackerGrid final : public CanvasBase
{
  public:
    enum class CellKind : std::uint8_t
    {
        Empty,
        Note,
        NoteOff,
    };
    struct Cell
    {
        CellKind kind = CellKind::Empty;
        const char* note = "";
        const char* inst = "";
        const char* vel = "";
        const char* fx = "";
    };
    using Row = std::array<Cell, 4>;

    [[nodiscard]] static std::shared_ptr<TrackerGrid> create(Palette palette)
    {
        auto widget = std::shared_ptr<TrackerGrid>(new TrackerGrid(palette));
        widget->set_debug_name("gridphonic.tracker_grid");
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Expanding);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::Grid);
        a.set_name("Tracker pattern editor");
        widget->update_description();
        return widget;
    }

    nk::Signal<std::string>& on_selection_changed()
    {
        return selection_changed_;
    }

    /// Emit the current selection description (also drives the status bar).
    void announce_selection()
    {
        selection_changed_.emit(selection_text());
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& constraints) const override
    {
        const float natural_h = header_h_ + (row_h_ * rows_f_) + 26.0F;
        const auto n = constraints.constrain({820.0F, natural_h});
        return {520.0F, std::min(natural_h, n.height), n.width, n.height};
    }

    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        if (event.button != 1 || event.type != nk::MouseEvent::Type::Press ||
            !allocation().contains({event.x, event.y})) {
            return false;
        }
        grab_focus();
        const float ly = event.y - allocation().y;
        const float lx = event.x - allocation().x;
        if (ly < header_h_) {
            return true;
        }
        const auto row = static_cast<std::size_t>(
            std::clamp(std::floor((ly - header_h_) / row_h_), 0.0F, rows_f_ - 1.0F));
        const float cw = channel_width();
        std::size_t channel = selected_channel_;
        for (std::size_t i = 0; i < channel_count_; ++i) {
            const float start = gutter_w_ + (cw * static_cast<float>(i));
            if (lx >= start && lx < start + cw) {
                channel = i;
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
            set_selection(selected_row_ > 4 ? selected_row_ - 4 : 0, selected_channel_);
            return true;
        case nk::KeyCode::PageDown:
            set_selection(std::min(selected_row_ + 4, row_count_ - 1), selected_channel_);
            return true;
        case nk::KeyCode::Home:
            set_selection(0, selected_channel_);
            return true;
        case nk::KeyCode::End:
            set_selection(row_count_ - 1, selected_channel_);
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
        const auto b = allocation();
        ctx.add_color_rect(b, palette_.bg_grid);
        draw_rows(ctx, b);
        draw_header(ctx, b);
        draw_dividers(ctx, b);
        draw_end_marker(ctx, b);
        if (is_focused()) {
            ctx.add_border(b, with_alpha(palette_.accent, 0.7F), 1.5F, 0.0F);
        }
    }

  private:
    explicit TrackerGrid(Palette palette) : palette_(palette)
    {
        build_pattern();
    }

    [[nodiscard]] float channel_width() const
    {
        return (allocation().width - gutter_w_) / static_cast<float>(channel_count_);
    }

    void set_selection(std::size_t row, std::size_t channel)
    {
        selected_row_ = std::min(row, row_count_ - 1);
        selected_channel_ = std::min(channel, channel_count_ - 1);
        edit_armed_ = false;
        update_description();
        selection_changed_.emit(selection_text());
        queue_redraw();
    }

    [[nodiscard]] std::string selection_text() const
    {
        const auto& cell = rows_[selected_row_][selected_channel_];
        std::string content;
        if (cell.kind == CellKind::Note) {
            content = std::string{cell.note} + " " + cell.inst + " " + cell.vel;
            if (std::string_view{cell.fx}.size() > 0) {
                content += std::string{" "} + cell.fx;
            }
        } else if (cell.kind == CellKind::NoteOff) {
            content = "===";
        } else {
            content = "empty";
        }
        return "CH" + std::to_string(selected_channel_ + 1) + " \xC2\xB7 Row " +
               hex2(selected_row_) + " \xC2\xB7 " + content;
    }

    void update_description()
    {
        ensure_accessible().set_description("Pattern 00, " + selection_text());
    }

    void draw_header(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        ctx.add_color_rect({b.x, b.y, b.width, header_h_}, palette_.bg_grid);
        const float cw = channel_width();
        const auto num_font = mono(11.0F, nk::FontWeight::Regular);
        const auto name_font = sans(11.0F, nk::FontWeight::SemiBold);
        for (std::size_t ch = 0; ch < channel_count_; ++ch) {
            const float x = b.x + gutter_w_ + (cw * static_cast<float>(ch));
            const bool muted = ch == muted_channel_;
            const float dim = muted ? 0.55F : 1.0F;
            const auto num_col = with_alpha(palette_.text_dim, dim);
            const auto name_col = with_alpha(palette_.text_secondary, dim);
            draw_text_vcentered(ctx, {x + 10.0F, b.y}, header_h_, std::string{channel_numbers_[ch]},
                                num_col, num_font);
            draw_text_vcentered(ctx, {x + 30.0F, b.y}, header_h_, std::string{channel_names_[ch]},
                                name_col, name_font);
            if (muted) {
                const nk::Rect chip{x + cw - 24.0F, b.y + ((header_h_ - 13.0F) * 0.5F), 15.0F,
                                    13.0F};
                ctx.add_border(chip, palette_.state_warn, 1.0F, 3.0F);
                draw_text_centered(ctx, chip, "M", palette_.state_warn,
                                   mono(8.5F, nk::FontWeight::SemiBold));
            }
        }
        ctx.add_color_rect({b.x, b.y + header_h_ - 1.0F, b.width, 1.0F}, palette_.border_hairline);
    }

    void draw_rows(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        const float cw = channel_width();
        const auto num_font = mono(11.0F, nk::FontWeight::Regular);
        for (std::size_t row = 0; row < row_count_; ++row) {
            const float y = b.y + header_h_ + (row_h_ * static_cast<float>(row));
            const bool playing = row == playhead_row_;
            const bool phrase = row % 4 == 0;

            if (playing) {
                ctx.add_color_rect({b.x, y, b.width, row_h_}, palette_.accent_wash_grid());
            } else if (phrase) {
                ctx.add_color_rect({b.x, y, b.width, row_h_}, palette_.phrase_row());
            }

            auto num_col = palette_.text_dim;
            if (playing) {
                num_col = palette_.accent_hover;
            } else if (phrase) {
                num_col = mix(palette_.text_dim, palette_.text_secondary, 0.4F);
            }
            draw_text_vcentered(ctx, {b.x + 9.0F, y}, row_h_, hex2(row), num_col, num_font);

            for (std::size_t ch = 0; ch < channel_count_; ++ch) {
                draw_cell(ctx, b, row, ch, y, cw);
            }
        }
    }

    void draw_cell(nk::SnapshotContext& ctx, nk::Rect b, std::size_t row, std::size_t ch, float y,
                   float cw) const
    {
        const float x = b.x + gutter_w_ + (cw * static_cast<float>(ch));
        const bool muted = ch == muted_channel_;
        const bool selected = row == selected_row_ && ch == selected_channel_;
        const auto& cell = rows_[row][ch];

        if (muted && row == 0) {
            // column wash drawn once per column via row 0 pass over full height
            ctx.add_color_rect({x, b.y + header_h_, cw, row_h_ * rows_f_},
                               with_alpha(palette_.mute_wash(), 0.02F));
        }
        if (selected) {
            const nk::Rect r{x + 3.0F, y + 2.0F, cw - 6.0F, row_h_ - 4.0F};
            ctx.add_color_rect(r, edit_armed_ ? with_alpha(palette_.state_warn, 0.24F)
                                              : palette_.accent_cell());
            ctx.add_border(r, edit_armed_ ? palette_.state_warn : palette_.accent, 1.0F, 3.0F);
        }

        if (cell.kind == CellKind::NoteOff) {
            const auto f = mono(12.0F, nk::FontWeight::Medium);
            const float tw = text_width("===", f);
            draw_text_vcentered(ctx, {x + ((cw - tw) * 0.5F), y}, row_h_, "===", palette_.note_off,
                                f);
            return;
        }

        const auto note_font = mono(12.0F, nk::FontWeight::Medium);
        const auto meta_font = mono(12.0F, nk::FontWeight::Regular);
        const bool empty = cell.kind == CellKind::Empty;
        const std::string note = empty ? "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2" : cell.note;
        const std::string inst = empty ? "\xE2\x80\xA2\xE2\x80\xA2" : cell.inst;
        const std::string vel = empty ? "\xE2\x80\xA2\xE2\x80\xA2" : cell.vel;
        const bool has_fx = std::string_view{cell.fx}.size() > 0;
        const std::string fx = has_fx ? cell.fx : "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2";

        nk::Color note_col = palette_.text_primary;
        nk::Color meta_col = palette_.text_tertiary;
        nk::Color fx_col = has_fx ? palette_.accent : palette_.text_faint;
        if (empty) {
            note_col = meta_col = fx_col = palette_.text_faint;
        }
        if (muted) {
            const auto md = palette_.dark ? nk::Color::from_rgb(0x5a, 0x5a, 0x65)
                                          : nk::Color::from_rgb(0x9a, 0x9a, 0xa6);
            note_col = meta_col = fx_col = md;
        }

        const float gap = 7.0F;
        const float total = text_width(note, note_font) + gap + text_width(inst, meta_font) + gap +
                            text_width(vel, meta_font) + gap + text_width(fx, meta_font);
        float cx = x + ((cw - total) * 0.5F);
        draw_text_vcentered(ctx, {cx, y}, row_h_, note, note_col, note_font);
        cx += text_width(note, note_font) + gap;
        draw_text_vcentered(ctx, {cx, y}, row_h_, inst, meta_col, meta_font);
        cx += text_width(inst, meta_font) + gap;
        draw_text_vcentered(ctx, {cx, y}, row_h_, vel, meta_col, meta_font);
        cx += text_width(vel, meta_font) + gap;
        draw_text_vcentered(ctx, {cx, y}, row_h_, fx, fx_col, meta_font);
    }

    void draw_dividers(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        const float h = header_h_ + (row_h_ * rows_f_);
        ctx.add_color_rect({b.x + gutter_w_ - 1.0F, b.y, 1.0F, h}, palette_.border_hairline);
        const float cw = channel_width();
        for (std::size_t ch = 1; ch < channel_count_; ++ch) {
            const float x = b.x + gutter_w_ + (cw * static_cast<float>(ch));
            ctx.add_color_rect({x, b.y, 1.0F, h}, palette_.border_hairline);
        }
    }

    void draw_end_marker(nk::SnapshotContext& ctx, nk::Rect b) const
    {
        const float y = b.y + header_h_ + (row_h_ * rows_f_) + 4.0F;
        const auto f = mono(10.0F, nk::FontWeight::Regular);
        const std::string text = "\xE2\x80\x94 end of pattern 00 \xE2\x80\x94";
        draw_text_centered(ctx, {b.x, y, b.width, 18.0F}, text, palette_.text_faint, f);
    }

    void build_pattern()
    {
        auto N = [](const char* n, const char* i, const char* v, const char* fx = "") {
            return Cell{CellKind::Note, n, i, v, fx};
        };
        const Cell E{};
        const Cell X{CellKind::NoteOff};
        rows_ = {{
            Row{N("C-4", "01", "7F"), N("C-2", "04", "60"), N("C-4", "05", "50"), E},
            Row{E, E, E, N("G-5", "06", "55")},
            Row{N("E-4", "03", "6A"), E, E, E},
            Row{N("C-4", "01", "7F"), E, E, N("E-5", "06", "50")},
            Row{N("C-4", "01", "7F"), N("C-2", "04", "60"), N("E-4", "05", "50"), E},
            Row{E, E, E, E},
            Row{N("E-4", "03", "6A"), E, E, N("C-5", "06", "48", "A08")},
            Row{N("C-4", "01", "7F"), N("G-2", "04", "5C"), E, E},
            Row{N("C-4", "01", "7F"), N("C-2", "04", "60"), N("G-4", "05", "50"), E},
            Row{E, E, E, N("D-5", "06", "52")},
            Row{N("E-4", "03", "6A"), E, E, E},
            Row{N("C-4", "01", "7F"), N("A#1", "04", "5A"), E, N("F-5", "06", "4E")},
            Row{N("C-4", "01", "7F"), N("C-2", "04", "60"), N("A-4", "05", "4C"), E},
            Row{E, E, E, E},
            Row{N("E-4", "03", "6A"), N("G-2", "04", "5C"), E, N("G-5", "06", "55")},
            Row{N("C-4", "01", "7F"), X, X, X},
        }};
    }

    [[nodiscard]] static std::string hex2(std::size_t row)
    {
        constexpr std::string_view digits = "0123456789ABCDEF";
        std::string text(2, '0');
        text[0] = digits[(row >> 4U) & 0xFU];
        text[1] = digits[row & 0xFU];
        return text;
    }

    static constexpr std::size_t row_count_ = 16;
    static constexpr float rows_f_ = 16.0F;
    static constexpr std::size_t channel_count_ = 4;
    static constexpr std::size_t muted_channel_ = 2;
    static constexpr std::size_t playhead_row_ = 4;
    static constexpr float gutter_w_ = 34.0F;
    static constexpr float header_h_ = 26.0F;
    static constexpr float row_h_ = 19.0F;

    static constexpr std::array<const char*, 4> channel_numbers_{"01", "02", "03", "04"};
    static constexpr std::array<const char*, 4> channel_names_{"Drums", "Bass", "Chord", "Lead"};

    Palette palette_;
    std::array<Row, 16> rows_{};
    std::size_t selected_row_ = 6;
    std::size_t selected_channel_ = 3;
    bool edit_armed_ = false;
    nk::Signal<std::string> selection_changed_;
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
        const float w = cfg_.master ? 78.0F : 56.0F;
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
