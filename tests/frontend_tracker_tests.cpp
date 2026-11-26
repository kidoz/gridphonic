#include "app/application.hpp"
#include "frontend/ui_editors.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <nk/render/render_node.h>
#include <nk/render/snapshot_context.h>

namespace {

bool press(const std::shared_ptr<gridphonic::frontend::TrackerGrid>& grid, nk::KeyCode code,
           int times = 1)
{
    bool handled = true;
    for (int index = 0; index < times; ++index) {
        handled =
            grid->handle_key_event(nk::KeyEvent{.type = nk::KeyEvent::Type::Press, .key = code}) &&
            handled;
    }
    return handled;
}

// Row labels are hex(row): two hexadecimal digits for rows 0..255. No other text drawn in the
// tracker is a two-digit hexadecimal string, so this counts the rows on screen.
std::size_t count_row_labels(const nk::RenderNode& node)
{
    std::size_t count = 0;
    if (const auto* text_node = dynamic_cast<const nk::TextNode*>(&node)) {
        const std::string& text = text_node->text();
        if (text.size() == 2 && std::isxdigit(static_cast<unsigned char>(text.at(0))) != 0 &&
            std::isxdigit(static_cast<unsigned char>(text.at(1))) != 0) {
            ++count;
        }
    }
    for (const auto& child : node.children()) {
        count += count_row_labels(*child);
    }
    return count;
}

std::size_t painted_rows(const std::shared_ptr<gridphonic::frontend::TrackerGrid>& grid)
{
    nk::SnapshotContext context;
    grid->snapshot(context);
    return count_row_labels(*context.take_root());
}

} // namespace

TEST_CASE("Tracker viewport stays inside a pattern that shrinks under the same id")
{
    using namespace gridphonic;
    app::AppController controller;

    DYNAMIC_SECTION("columns: a seven-channel pattern gives way to a one-channel pattern")
    {
        core::Project wide;
        for (int index = 2; index <= 7; ++index) {
            REQUIRE(wide.add_track("Track " + std::to_string(index)));
        }
        REQUIRE(wide.create_pattern("Wide"));
        REQUIRE(controller.adopt_project(wide, "wide"));
        auto grid = frontend::TrackerGrid::create(frontend::make_dark_palette(), controller);
        grid->allocate(nk::Rect{0.0F, 0.0F, 700.0F, 400.0F});
        grid->set_pattern(controller.project().order().front());
        REQUIRE(
            press(grid, nk::KeyCode::Right, 6)); // the viewport is scrolled three channels right

        // Both projects number their first pattern "1", so the id does not change below.
        core::Project narrow;
        REQUIRE(narrow.create_pattern("Narrow"));
        REQUIRE(controller.adopt_project(narrow, "narrow"));
        grid->set_pattern(controller.project().order().front());
        // Before the fix this paint read channel_tracks out of bounds.
        nk::SnapshotContext context;
        grid->snapshot(context);
        SUCCEED("the narrower pattern paints inside its own storage");
    }

    DYNAMIC_SECTION("rows: a scrolled viewport shows the rows of a shorter pattern")
    {
        core::Project tall;
        REQUIRE(tall.create_pattern("Tall", 256));
        REQUIRE(controller.adopt_project(tall, "tall"));
        auto grid = frontend::TrackerGrid::create(frontend::make_light_palette(), controller);
        grid->allocate(nk::Rect{0.0F, 0.0F, 700.0F, 400.0F});
        grid->set_pattern(controller.project().order().front());
        CHECK(painted_rows(grid) == 18);
        REQUIRE(press(grid, nk::KeyCode::PageDown, 6));
        CHECK(painted_rows(grid) == 18);

        core::Project short_project;
        REQUIRE(short_project.create_pattern("Short")); // 16 rows
        REQUIRE(controller.adopt_project(short_project, "short"));
        grid->set_pattern(controller.project().order().front());
        CHECK(painted_rows(grid) == 16); // used to be 0: the viewport stayed below row 31
        REQUIRE(press(grid, nk::KeyCode::End));
        CHECK(painted_rows(grid) == 16); // the last row never scrolls out of view
    }
}

TEST_CASE("Tracker keyboard entry edits the project and stays valid across undo and new")
{
    using namespace gridphonic;
    app::AppController controller;
    auto pattern = controller.create_pattern("Keyboard");
    REQUIRE(pattern);
    auto grid = frontend::TrackerGrid::create(frontend::make_dark_palette(), controller);
    grid->allocate(nk::Rect{0, 0, 700, 200});
    grid->set_pattern(*pattern);
    auto key = [&grid](nk::KeyCode code, nk::Modifiers modifiers = nk::Modifiers::None) {
        return grid->handle_key_event(
            nk::KeyEvent{.type = nk::KeyEvent::Type::Press, .key = code, .modifiers = modifiers});
    };
    CHECK_FALSE(key(nk::KeyCode::Z));
    REQUIRE(key(nk::KeyCode::Return));
    REQUIRE(key(nk::KeyCode::Z));
    REQUIRE(key(nk::KeyCode::X));
    REQUIRE(key(nk::KeyCode::Num1));
    REQUIRE(key(nk::KeyCode::Num2));
    const auto* data = controller.project().find_pattern(*pattern);
    REQUIRE(data);
    CHECK(data->data.cell(0, 0).note == 60);
    CHECK(data->data.cell(1, 0).note == 62);
    CHECK(data->data.cell(2, 0).note_action == core::NoteAction::Off);
    CHECK(data->data.cell(3, 0).note_action == core::NoteAction::Cut);
    REQUIRE(key(nk::KeyCode::Up));
    REQUIRE(key(nk::KeyCode::Delete));
    CHECK(controller.project().find_pattern(*pattern)->data.cell(3, 0) == core::PatternCell{});
    REQUIRE(controller.undo());
    grid->set_pattern(*pattern);
    CHECK(controller.project().find_pattern(*pattern)->data.cell(3, 0).note_action ==
          core::NoteAction::Cut);
    const auto revision = controller.revision();
    CHECK_FALSE(key(nk::KeyCode::Z, nk::Modifiers::Super));
    grid->set_editing_enabled(false);
    CHECK_FALSE(key(nk::KeyCode::Z));
    CHECK(controller.revision() == revision);
    REQUIRE(controller.new_project("Empty"));
    grid->set_pattern({});
    CHECK_FALSE(key(nk::KeyCode::Z));
}

TEST_CASE("Tracker entry follows a selected pattern and clamps at its last row")
{
    using namespace gridphonic;
    app::AppController controller;
    auto first = controller.create_pattern("First", 2);
    auto second = controller.create_pattern("Second", 2);
    REQUIRE(first);
    REQUIRE(second);
    auto grid = frontend::TrackerGrid::create(frontend::make_light_palette(), controller);
    grid->allocate(nk::Rect{0, 0, 700, 200});
    grid->set_pattern(*second);
    for (auto code : {nk::KeyCode::Return, nk::KeyCode::End, nk::KeyCode::Z, nk::KeyCode::X}) {
        REQUIRE(
            grid->handle_key_event(nk::KeyEvent{.type = nk::KeyEvent::Type::Press, .key = code}));
    }
    CHECK_FALSE(controller.project().find_pattern(*first)->data.cell(1, 0).note);
    CHECK(controller.project().find_pattern(*second)->data.cell(1, 0).note == 62);
}
