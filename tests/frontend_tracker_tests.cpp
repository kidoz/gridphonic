#include "app/application.hpp"
#include "frontend/ui_editors.hpp"

#include <catch2/catch_test_macros.hpp>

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
