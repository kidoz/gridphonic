#pragma once

/// @file ui_widgets.hpp
/// @brief Gridphonic frontend primitives and chrome widgets built on NodalKit.
/// All colors and fonts come from `Palette` (see theme.hpp) so both themes and
/// a live scheme switch stay pixel-faithful to the handoff.

#include "theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <nk/accessibility/accessible.h>
#include <nk/accessibility/role.h>
#include <nk/foundation/signal.h>
#include <nk/layout/box_layout.h>
#include <nk/platform/events.h>
#include <nk/platform/key_codes.h>
#include <nk/render/snapshot_context.h>
#include <nk/ui_core/state_flags.h>
#include <nk/ui_core/widget.h>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gridphonic::frontend {

/// Shared drawing helpers for leaf custom widgets (needs Widget::measure_text).
class CanvasBase : public nk::Widget
{
  protected:
    [[nodiscard]] float text_width(std::string_view text, const nk::FontDescriptor& font) const
    {
        return measure_text(text, font).width;
    }

    /// Draw text left-anchored, vertically centered within a band of `height`.
    void draw_text_vcentered(nk::SnapshotContext& ctx, nk::Point left, float height,
                             std::string text, nk::Color color,
                             const nk::FontDescriptor& font) const
    {
        const float th = measure_text(text, font).height;
        ctx.add_text({left.x, left.y + ((height - th) * 0.5F)}, std::move(text), color, font);
    }

    /// Draw text centered horizontally and vertically inside `rect`.
    void draw_text_centered(nk::SnapshotContext& ctx, nk::Rect rect, std::string text,
                            nk::Color color, const nk::FontDescriptor& font) const
    {
        const auto size = measure_text(text, font);
        ctx.add_text({rect.x + ((rect.width - size.width) * 0.5F),
                      rect.y + ((rect.height - size.height) * 0.5F)},
                     std::move(text), color, font);
    }

    [[nodiscard]] bool is_focused() const
    {
        return nk::has_flag(state_flags(), nk::StateFlags::Focused);
    }
};

/// A `BoxLayout` container that can paint a token background, border, and edge
/// hairlines behind its children (children are still rendered by the tree).
class Box : public nk::Widget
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

    void clear()
    {
        clear_children();
    }

    Box& background(nk::Color color)
    {
        background_ = color;
        return *this;
    }
    Box& border(nk::Color color, float thickness = 1.0F, float radius = 0.0F)
    {
        border_color_ = color;
        border_thickness_ = thickness;
        border_radius_ = radius;
        return *this;
    }
    Box& top_hairline(nk::Color color)
    {
        top_hairline_ = color;
        has_top_hairline_ = true;
        return *this;
    }
    Box& bottom_hairline(nk::Color color)
    {
        bottom_hairline_ = color;
        has_bottom_hairline_ = true;
        return *this;
    }
    Box& fixed_height(float height)
    {
        fixed_height_ = height;
        set_vertical_size_policy(nk::SizePolicy::Fixed);
        return *this;
    }
    Box& fixed_width(float width)
    {
        fixed_width_ = width;
        set_horizontal_size_policy(nk::SizePolicy::Fixed);
        return *this;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& constraints) const override
    {
        auto request = nk::Widget::measure(constraints);
        if (fixed_height_ > 0.0F) {
            request.minimum_height = fixed_height_;
            request.natural_height = fixed_height_;
        }
        if (fixed_width_ > 0.0F) {
            request.minimum_width = fixed_width_;
            request.natural_width = fixed_width_;
        }
        return request;
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto bounds = allocation();
        if (background_.a > 0.0F) {
            if (border_radius_ > 0.0F) {
                ctx.add_rounded_rect(bounds, background_, border_radius_);
            } else {
                ctx.add_color_rect(bounds, background_);
            }
        }
        if (border_thickness_ > 0.0F) {
            ctx.add_border(bounds, border_color_, border_thickness_, border_radius_);
        }
        if (has_top_hairline_) {
            ctx.add_color_rect({bounds.x, bounds.y, bounds.width, 1.0F}, top_hairline_);
        }
        if (has_bottom_hairline_) {
            ctx.add_color_rect({bounds.x, bounds.bottom() - 1.0F, bounds.width, 1.0F},
                               bottom_hairline_);
        }
        // Base snapshot renders visible children; run it after our background.
        nk::Widget::snapshot(ctx);
    }

  protected:
    Box() = default;

  private:
    [[nodiscard]] static std::shared_ptr<Box> create(nk::Orientation orientation, float spacing)
    {
        auto box = std::shared_ptr<Box>(new Box());
        auto layout = std::make_unique<nk::BoxLayout>(orientation);
        layout->set_spacing(spacing);
        box->set_layout_manager(std::move(layout));
        return box;
    }

    nk::Color background_{0.0F, 0.0F, 0.0F, 0.0F};
    nk::Color border_color_{0.0F, 0.0F, 0.0F, 0.0F};
    float border_thickness_ = 0.0F;
    float border_radius_ = 0.0F;
    nk::Color top_hairline_{};
    nk::Color bottom_hairline_{};
    bool has_top_hairline_ = false;
    bool has_bottom_hairline_ = false;
    float fixed_height_ = 0.0F;
    float fixed_width_ = 0.0F;
};

/// 1px separator; hidden from accessibility; color supplied by the palette.
class Hairline final : public nk::Widget
{
  public:
    [[nodiscard]] static std::shared_ptr<Hairline> create(nk::Orientation orientation,
                                                          nk::Color color)
    {
        auto widget = std::shared_ptr<Hairline>(new Hairline(orientation, color));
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

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        if (orientation_ == nk::Orientation::Horizontal) {
            return {1.0F, 1.0F, 1.0F, 1.0F};
        }
        return {1.0F, 12.0F, 1.0F, 12.0F};
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        ctx.add_color_rect(allocation(), color_);
    }

  private:
    Hairline(nk::Orientation orientation, nk::Color color)
        : orientation_(orientation), color_(color)
    {
    }

    nk::Orientation orientation_;
    nk::Color color_;
};

/// Padding wrapper around a single child.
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
        const float h = padding_.left + padding_.right;
        const float v = padding_.top + padding_.bottom;
        const nk::Constraints child_constraints{
            std::max(0.0F, constraints.min_width - h), std::max(0.0F, constraints.min_height - v),
            std::max(0.0F, constraints.max_width - h), std::max(0.0F, constraints.max_height - v)};
        const auto r = children.front()->measure_for_diagnostics(child_constraints);
        return {r.minimum_width + h, r.minimum_height + v, r.natural_width + h,
                r.natural_height + v};
    }

    void allocate(const nk::Rect& allocation) override
    {
        nk::Widget::allocate(allocation);
        const auto children = this->children();
        if (children.empty() || children.front() == nullptr) {
            return;
        }
        children.front()->allocate(
            {allocation.x + padding_.left, allocation.y + padding_.top,
             std::max(0.0F, allocation.width - padding_.left - padding_.right),
             std::max(0.0F, allocation.height - padding_.top - padding_.bottom)});
    }

  private:
    explicit Inset(nk::Insets padding) : padding_(padding) {}
    nk::Insets padding_;
};

/// App-glyph: rounded square with an accent→violet vertical gradient.
class GlyphBox final : public CanvasBase
{
  public:
    [[nodiscard]] static std::shared_ptr<GlyphBox> create(Palette palette, float size = 15.0F)
    {
        auto widget = std::shared_ptr<GlyphBox>(new GlyphBox(palette, size));
        widget->set_horizontal_size_policy(nk::SizePolicy::Fixed);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        widget->ensure_accessible().set_hidden(true);
        return widget;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        return {size_, size_, size_, size_};
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        const nk::Rect g{b.x, b.y + ((b.height - size_) * 0.5F), size_, size_};
        ctx.push_rounded_clip(g, 4.0F);
        ctx.add_linear_gradient(g, palette_.accent, palette_.glyph_end, nk::Orientation::Vertical);
        ctx.pop_container();
    }

  private:
    GlyphBox(Palette palette, float size) : palette_(palette), size_(size) {}
    Palette palette_;
    float size_;
};

/// Custom push button so transport/toolbar states match the handoff exactly.
class PushButton final : public CanvasBase
{
  public:
    enum class Style : std::uint8_t
    {
        Raised,        ///< Neutral raised button.
        Primary,       ///< Filled accent, accent-ink glyph, focus ring.
        AccentOutline, ///< Accent border + accent text (Render WAV).
        Ghost,         ///< Transparent, secondary text.
        Toggle,        ///< Raised; active = accent-15 fill + accent border/text.
    };

    [[nodiscard]] static std::shared_ptr<PushButton>
    create(Palette palette, std::string text, Style style = Style::Raised, bool glyph = false)
    {
        auto widget = std::shared_ptr<PushButton>(new PushButton(palette));
        widget->text_ = std::move(text);
        widget->style_ = style;
        widget->glyph_ = glyph;
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Fixed);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::Button);
        a.set_name(widget->text_);
        return widget;
    }

    nk::Signal<>& on_clicked()
    {
        return clicked_;
    }

    void set_text(std::string text)
    {
        text_ = std::move(text);
        ensure_accessible().set_name(text_);
        queue_redraw();
    }
    void set_style(Style style)
    {
        style_ = style;
        queue_redraw();
    }
    void set_active(bool active)
    {
        active_ = active;
        queue_redraw();
    }
    [[nodiscard]] bool active() const
    {
        return active_;
    }
    void set_expand(bool expand)
    {
        set_horizontal_size_policy(expand ? nk::SizePolicy::Expanding : nk::SizePolicy::Fixed);
    }
    void set_fixed_height(float height)
    {
        height_ = height;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& constraints) const override
    {
        const float pad = glyph_ ? 10.0F : 13.0F;
        const float w = text_width(text_, font()) + (pad * 2.0F);
        const float min_w = glyph_ ? height_ : w;
        const auto natural = constraints.constrain({std::max(w, min_w), height_});
        return {min_w, height_, natural.width, height_};
    }

    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        if (event.button != 1 || !allocation().contains({event.x, event.y})) {
            if (event.type == nk::MouseEvent::Type::Release && pressed_) {
                pressed_ = false;
                queue_redraw();
            }
            return false;
        }
        if (event.type == nk::MouseEvent::Type::Press) {
            pressed_ = true;
            grab_focus();
            queue_redraw();
            return true;
        }
        if (event.type == nk::MouseEvent::Type::Release && pressed_) {
            pressed_ = false;
            queue_redraw();
            clicked_.emit();
            return true;
        }
        return false;
    }

    bool handle_key_event(const nk::KeyEvent& event) override
    {
        if (event.type == nk::KeyEvent::Type::Press && event.key == nk::KeyCode::Return) {
            clicked_.emit();
            return true;
        }
        return false;
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        nk::Color bg{0, 0, 0, 0};
        nk::Color border{0, 0, 0, 0};
        nk::Color fg = palette_.text_secondary;
        float border_w = 1.0F;

        switch (style_) {
        case Style::Raised:
            bg = palette_.bg_raised;
            border = palette_.border_line;
            fg = palette_.text_secondary;
            break;
        case Style::Primary:
            bg = palette_.accent;
            fg = palette_.accent_ink;
            border_w = 0.0F;
            break;
        case Style::AccentOutline:
            bg = palette_.dark ? palette_.bg_raised : palette_.bg_surface;
            border = palette_.accent;
            fg = palette_.accent;
            break;
        case Style::Ghost:
            fg = active_ ? palette_.accent : palette_.text_tertiary;
            border_w = 0.0F;
            break;
        case Style::Toggle:
            if (active_) {
                bg = palette_.accent_fill_panel();
                border = palette_.accent;
                fg = palette_.accent;
            } else {
                bg = palette_.bg_raised;
                border = palette_.border_line;
                fg = palette_.text_secondary;
            }
            break;
        }

        if (pressed_) {
            bg = mix(bg,
                     palette_.dark ? nk::Color::from_rgb(0, 0, 0)
                                   : nk::Color::from_rgb(255, 255, 255),
                     0.12F);
        }
        if (bg.a > 0.0F) {
            ctx.add_rounded_rect(b, bg, 6.0F);
        }
        if (style_ == Style::Primary) {
            // Accent ring (accent @ 24%) around the primary action.
            ctx.add_border({b.x - 1.5F, b.y - 1.5F, b.width + 3.0F, b.height + 3.0F},
                           with_alpha(palette_.accent, 0.24F), 3.0F, 8.0F);
        }
        if (border_w > 0.0F) {
            ctx.add_border(b, border, border_w, 6.0F);
        }
        if (is_focused() && style_ != Style::Primary) {
            ctx.add_border({b.x - 1.0F, b.y - 1.0F, b.width + 2.0F, b.height + 2.0F},
                           with_alpha(palette_.accent, 0.55F), 1.5F, 7.0F);
        }
        draw_text_centered(ctx, b, text_, fg, font());
    }

  private:
    explicit PushButton(Palette palette) : palette_(palette) {}

    [[nodiscard]] nk::FontDescriptor font() const
    {
        return glyph_ ? mono(12.5F, nk::FontWeight::Medium) : sans(11.5F, nk::FontWeight::Medium);
    }

    Palette palette_;
    std::string text_;
    Style style_ = Style::Raised;
    bool glyph_ = false;
    bool active_ = false;
    bool pressed_ = false;
    float height_ = 26.0F;
    nk::Signal<> clicked_;
};

/// One styled text run for a StripWidget.
struct Segment
{
    std::string text;
    nk::FontDescriptor font;
    nk::Color color;
};

/// A single-row strip of styled text segments (project strip, status bar, tab
/// status, render chips, titlebar). Supports a leading status dot, a background,
/// and top/bottom hairlines. Right segments are right-aligned.
class StripWidget final : public CanvasBase
{
  public:
    [[nodiscard]] static std::shared_ptr<StripWidget> create(Palette palette, float height,
                                                             nk::Color background)
    {
        auto widget = std::shared_ptr<StripWidget>(new StripWidget(palette));
        widget->height_ = height;
        widget->background_ = background;
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        return widget;
    }

    StripWidget& pad(float left, float right = -1.0F)
    {
        pad_left_ = left;
        pad_right_ = right < 0.0F ? left : right;
        return *this;
    }
    StripWidget& top_hairline(nk::Color c)
    {
        top_hairline_ = c;
        has_top_ = true;
        return *this;
    }
    StripWidget& bottom_hairline(nk::Color c)
    {
        bottom_hairline_ = c;
        has_bottom_ = true;
        return *this;
    }
    StripWidget& lead_dot(nk::Color c)
    {
        dot_ = c;
        has_dot_ = true;
        return *this;
    }
    StripWidget& fixed_width(float width)
    {
        fixed_width_ = width;
        set_horizontal_size_policy(nk::SizePolicy::Fixed);
        return *this;
    }
    StripWidget& left(Segment s)
    {
        left_.push_back(std::move(s));
        return *this;
    }
    StripWidget& right(Segment s)
    {
        right_.push_back(std::move(s));
        return *this;
    }
    void set_left(std::vector<Segment> segments)
    {
        left_ = std::move(segments);
        queue_redraw();
    }
    void set_right(std::vector<Segment> segments)
    {
        right_ = std::move(segments);
        queue_redraw();
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        if (fixed_width_ > 0.0F) {
            return {fixed_width_, height_, fixed_width_, height_};
        }
        return {120.0F, height_, 6000.0F, height_};
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        if (background_.a > 0.0F) {
            ctx.add_color_rect(b, background_);
        }
        if (has_top_) {
            ctx.add_color_rect({b.x, b.y, b.width, 1.0F}, top_hairline_);
        }
        if (has_bottom_) {
            ctx.add_color_rect({b.x, b.bottom() - 1.0F, b.width, 1.0F}, bottom_hairline_);
        }

        float x = b.x + pad_left_;
        if (has_dot_) {
            const float d = 6.0F;
            ctx.add_rounded_rect({x, b.y + ((height_ - d) * 0.5F), d, d}, dot_, d * 0.5F);
            x += d + 7.0F;
        }
        for (const auto& seg : left_) {
            draw_text_vcentered(ctx, {x, b.y}, height_, seg.text, seg.color, seg.font);
            x += text_width(seg.text, seg.font) + 8.0F;
        }

        float rx = b.right() - pad_right_;
        for (auto it = right_.rbegin(); it != right_.rend(); ++it) {
            const float w = text_width(it->text, it->font);
            rx -= w;
            draw_text_vcentered(ctx, {rx, b.y}, height_, it->text, it->color, it->font);
            rx -= 8.0F;
        }
    }

  private:
    explicit StripWidget(Palette palette) : palette_(palette) {}

    Palette palette_;
    float height_ = 26.0F;
    float pad_left_ = 12.0F;
    float pad_right_ = 12.0F;
    nk::Color background_{};
    nk::Color top_hairline_{};
    nk::Color bottom_hairline_{};
    nk::Color dot_{};
    bool has_top_ = false;
    bool has_bottom_ = false;
    bool has_dot_ = false;
    float fixed_width_ = 0.0F;
    std::vector<Segment> left_;
    std::vector<Segment> right_;
};

/// A selectable list row: playback dot, index, primary label, optional badge,
/// accent selection fill + left border. Used for song order and instruments.
class ListRow final : public CanvasBase
{
  public:
    struct Spec
    {
        std::string index;
        std::string primary;
        std::string badge;
        bool badge_accent = false;
        bool has_dot = false;
        bool dot_active = false;
        bool mono_primary = false;
        float height = 22.0F;
    };

    [[nodiscard]] static std::shared_ptr<ListRow> create(Palette palette, Spec spec)
    {
        auto widget = std::shared_ptr<ListRow>(new ListRow(palette, std::move(spec)));
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::ListItem);
        a.set_name(widget->accessible_name());
        return widget;
    }

    nk::Signal<>& on_clicked()
    {
        return clicked_;
    }

    void set_selected(bool selected)
    {
        selected_ = selected;
        queue_redraw();
    }
    void set_dot_active(bool active)
    {
        spec_.dot_active = active;
        queue_redraw();
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        return {160.0F, spec_.height, 6000.0F, spec_.height};
    }

    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        if (event.button == 1 && event.type == nk::MouseEvent::Type::Press &&
            allocation().contains({event.x, event.y})) {
            grab_focus();
            clicked_.emit();
            return true;
        }
        return false;
    }

    /// A focused row can be chosen from the keyboard, like a button.
    bool handle_key_event(const nk::KeyEvent& event) override
    {
        if (event.type == nk::KeyEvent::Type::Press &&
            (event.key == nk::KeyCode::Return || event.key == nk::KeyCode::Space)) {
            clicked_.emit();
            return true;
        }
        return false;
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        if (selected_) {
            ctx.add_color_rect(b, palette_.accent_selected_row());
            ctx.add_color_rect({b.x, b.y, 2.0F, b.height}, palette_.accent);
        } else if (is_focused()) {
            ctx.add_color_rect(b, mix(palette_.bg_panel, palette_.accent, 0.06F));
        }

        float x = b.x + 10.0F;
        if (spec_.has_dot) {
            const float d = 5.0F;
            ctx.add_rounded_rect({x, b.y + ((b.height - d) * 0.5F), d, d},
                                 spec_.dot_active ? palette_.accent : palette_.text_faint,
                                 d * 0.5F);
            x += d + 8.0F;
        }
        if (!spec_.index.empty()) {
            const auto f = mono(11.0F, nk::FontWeight::Regular);
            draw_text_vcentered(ctx, {x, b.y}, b.height, spec_.index, palette_.text_dim, f);
            x += text_width(spec_.index, f) + 8.0F;
        }

        const auto pf = spec_.mono_primary ? mono(11.0F, nk::FontWeight::Medium)
                                           : sans(11.5F, nk::FontWeight::Medium);
        const auto pcol = selected_ ? palette_.text_primary : palette_.text_secondary;
        draw_text_vcentered(ctx, {x, b.y}, b.height, spec_.primary, pcol, pf);

        if (!spec_.badge.empty()) {
            const auto bf = mono(8.5F, nk::FontWeight::SemiBold);
            const float bw = text_width(spec_.badge, bf) + 10.0F;
            const float bh = 13.0F;
            const nk::Rect br{b.right() - 10.0F - bw, b.y + ((b.height - bh) * 0.5F), bw, bh};
            const auto bcol = spec_.badge_accent ? palette_.accent : palette_.text_dim;
            ctx.add_border(br, bcol, 1.0F, 3.0F);
            draw_text_centered(ctx, br, spec_.badge, bcol, bf);
        }
    }

  private:
    ListRow(Palette palette, Spec spec) : palette_(palette), spec_(std::move(spec)) {}

    [[nodiscard]] std::string accessible_name() const
    {
        std::string name = spec_.index.empty() ? spec_.primary : spec_.index + " " + spec_.primary;
        if (!spec_.badge.empty()) {
            name += " (" + spec_.badge + ")";
        }
        return name;
    }

    Palette palette_;
    Spec spec_;
    bool selected_ = false;
    nk::Signal<> clicked_;
};

/// Custom tab strip: accent underline on the active tab, no stock light chrome.
class TabStrip final : public CanvasBase
{
  public:
    [[nodiscard]] static std::shared_ptr<TabStrip> create(Palette palette,
                                                          std::vector<std::string> tabs)
    {
        auto widget = std::shared_ptr<TabStrip>(new TabStrip(palette, std::move(tabs)));
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::TabList);
        a.set_name("Editor tabs");
        return widget;
    }

    nk::Signal<int>& on_selection_changed()
    {
        return changed_;
    }
    [[nodiscard]] int selected_index() const
    {
        return selected_;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        return {200.0F, 34.0F, 6000.0F, 34.0F};
    }

    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        if (event.button != 1 || event.type != nk::MouseEvent::Type::Press ||
            !allocation().contains({event.x, event.y})) {
            return false;
        }
        grab_focus();
        const auto b = allocation();
        float x = b.x + 12.0F;
        for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
            const float w = tab_width(tabs_[static_cast<std::size_t>(i)]);
            if (event.x >= x && event.x < x + w) {
                if (i != selected_) {
                    selected_ = i;
                    changed_.emit(selected_);
                    queue_redraw();
                }
                return true;
            }
            x += w + 8.0F;
        }
        return true;
    }

    /// Arrow keys move between the tabs of a focused strip.
    bool handle_key_event(const nk::KeyEvent& event) override
    {
        const bool unmodified =
            (event.modifiers & (nk::Modifiers::Ctrl | nk::Modifiers::Super | nk::Modifiers::Alt |
                                nk::Modifiers::Shift)) == nk::Modifiers::None;
        const int last = static_cast<int>(tabs_.size()) - 1;
        if (event.type != nk::KeyEvent::Type::Press || !unmodified || last < 0) {
            return false;
        }
        int next = 0;
        switch (event.key) {
        case nk::KeyCode::Right:
            next = std::min(selected_ + 1, last);
            break;
        case nk::KeyCode::Left:
            next = std::max(selected_ - 1, 0);
            break;
        case nk::KeyCode::Home:
            break;
        case nk::KeyCode::End:
            next = last;
            break;
        default:
            return false;
        }
        if (next != selected_) {
            selected_ = next;
            changed_.emit(selected_);
            queue_redraw();
        }
        return true;
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        float x = b.x + 12.0F;
        for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
            const bool active = i == selected_;
            const auto& text = tabs_[static_cast<std::size_t>(i)];
            const float w = tab_width(text);
            const auto font =
                sans(12.0F, active ? nk::FontWeight::SemiBold : nk::FontWeight::Medium);
            const auto col = active ? palette_.text_primary : palette_.text_dim;
            draw_text_centered(ctx, {x, b.y, w, b.height}, text, col, font);
            if (active) {
                ctx.add_color_rect({x, b.bottom() - 2.0F, w, 2.0F}, palette_.accent);
            }
            x += w + 8.0F;
        }
    }

  private:
    TabStrip(Palette palette, std::vector<std::string> tabs)
        : palette_(palette), tabs_(std::move(tabs))
    {
    }

    [[nodiscard]] float tab_width(const std::string& text) const
    {
        return text_width(text, sans(12.0F, nk::FontWeight::SemiBold)) + 24.0F;
    }

    Palette palette_;
    std::vector<std::string> tabs_;
    int selected_ = 0;
    nk::Signal<int> changed_;
};

/// Flat progress bar (trough + accent fill) that honors the palette in dark.
class ProgressBarW final : public CanvasBase
{
  public:
    [[nodiscard]] static std::shared_ptr<ProgressBarW> create(Palette palette,
                                                              float bar_height = 6.0F)
    {
        auto widget = std::shared_ptr<ProgressBarW>(new ProgressBarW(palette));
        widget->bar_height_ = bar_height;
        widget->set_horizontal_size_policy(nk::SizePolicy::Expanding);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::ProgressBar);
        a.set_name("Progress");
        return widget;
    }

    void set_fraction(float fraction)
    {
        fraction_ = std::clamp(fraction, 0.0F, 1.0F);
        queue_redraw();
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        return {80.0F, bar_height_, 6000.0F, bar_height_};
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto b = allocation();
        const nk::Rect track{b.x, b.y + ((b.height - bar_height_) * 0.5F), b.width, bar_height_};
        ctx.add_rounded_rect(track, palette_.bg_grid, bar_height_ * 0.5F);
        ctx.add_border(track, palette_.border_hairline, 1.0F, bar_height_ * 0.5F);
        if (fraction_ > 0.0F) {
            ctx.add_rounded_rect({track.x, track.y, track.width * fraction_, track.height},
                                 palette_.accent, bar_height_ * 0.5F);
        }
    }

  private:
    explicit ProgressBarW(Palette palette) : palette_(palette) {}
    Palette palette_;
    float fraction_ = 0.0F;
    float bar_height_ = 6.0F;
};

/// Compact BPM stepper: raised -/+ buttons flanking a bg-input value field.
class Stepper final : public CanvasBase
{
  public:
    [[nodiscard]] static std::shared_ptr<Stepper> create(Palette palette, double value, double min,
                                                         double max, double step)
    {
        auto widget = std::shared_ptr<Stepper>(new Stepper(palette));
        widget->value_ = value;
        widget->min_ = min;
        widget->max_ = max;
        widget->step_ = step;
        widget->set_focusable(true);
        widget->set_horizontal_size_policy(nk::SizePolicy::Fixed);
        widget->set_vertical_size_policy(nk::SizePolicy::Fixed);
        auto& a = widget->ensure_accessible();
        a.set_role(nk::AccessibleRole::SpinButton);
        a.set_name("Tempo BPM");
        a.set_value(widget->value_text());
        return widget;
    }

    [[nodiscard]] nk::SizeRequest measure(const nk::Constraints& /*c*/) const override
    {
        return {96.0F, 26.0F, 96.0F, 26.0F};
    }

    bool handle_mouse_event(const nk::MouseEvent& event) override
    {
        if (event.button != 1 || event.type != nk::MouseEvent::Type::Press) {
            return false;
        }
        const nk::Point p{event.x, event.y};
        const auto [minus, field, plus] = layout();
        if (minus.contains(p)) {
            adjust(-step_);
            return true;
        }
        if (plus.contains(p)) {
            adjust(step_);
            return true;
        }
        return field.contains(p);
    }

    bool handle_key_event(const nk::KeyEvent& event) override
    {
        if (event.type != nk::KeyEvent::Type::Press) {
            return false;
        }
        if (event.key == nk::KeyCode::Up) {
            adjust(step_);
            return true;
        }
        if (event.key == nk::KeyCode::Down) {
            adjust(-step_);
            return true;
        }
        return false;
    }

    void snapshot(nk::SnapshotContext& ctx) const override
    {
        const auto [minus, field, plus] = layout();
        draw_button(ctx, minus, "\xE2\x88\x92");
        draw_button(ctx, plus, "+");
        ctx.add_rounded_rect(field, palette_.bg_input, 6.0F);
        ctx.add_border(field, palette_.border_line, 1.0F, 6.0F);
        draw_text_centered(ctx, field, value_text(), palette_.text_primary,
                           mono(12.0F, nk::FontWeight::Medium));
        if (is_focused()) {
            ctx.add_border(field, with_alpha(palette_.accent, 0.55F), 1.5F, 6.0F);
        }
    }

  private:
    explicit Stepper(Palette palette) : palette_(palette) {}

    struct Layout
    {
        nk::Rect minus;
        nk::Rect field;
        nk::Rect plus;
    };

    [[nodiscard]] Layout layout() const
    {
        const auto b = allocation();
        const float bw = 24.0F;
        return {{b.x, b.y, bw, b.height},
                {b.x + bw + 1.0F, b.y, b.width - (bw * 2.0F) - 2.0F, b.height},
                {b.right() - bw, b.y, bw, b.height}};
    }

    void draw_button(nk::SnapshotContext& ctx, nk::Rect r, const char* glyph) const
    {
        ctx.add_rounded_rect(r, palette_.bg_raised, 6.0F);
        ctx.add_border(r, palette_.border_line, 1.0F, 6.0F);
        draw_text_centered(ctx, r, glyph, palette_.text_secondary,
                           sans(13.0F, nk::FontWeight::Medium));
    }

    [[nodiscard]] std::string value_text() const
    {
        return std::to_string(std::lround(value_));
    }

    void adjust(double delta)
    {
        value_ = std::clamp(value_ + delta, min_, max_);
        ensure_accessible().set_value(value_text());
        grab_focus();
        queue_redraw();
    }

    Palette palette_;
    double value_ = 140.0;
    double min_ = 20.0;
    double max_ = 300.0;
    double step_ = 1.0;
};

/// Uppercase section header (e.g. "SONG ORDER") with a right-aligned count.
[[nodiscard]] inline std::shared_ptr<StripWidget>
section_header(const Palette& palette, std::string title, std::string count)
{
    auto header = StripWidget::create(palette, 28.0F, palette.bg_panel);
    header->pad(12.0F).bottom_hairline(palette.border_hairline);
    header->left({std::move(title), sans(10.0F, nk::FontWeight::SemiBold), palette.text_tertiary});
    if (!count.empty()) {
        header->right({std::move(count), mono(10.0F, nk::FontWeight::SemiBold), palette.text_dim});
    }
    header->ensure_accessible().set_role(nk::AccessibleRole::Label);
    return header;
}

} // namespace gridphonic::frontend
