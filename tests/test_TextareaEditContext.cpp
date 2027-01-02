#include "graphics/view/TFT/TextareaEditContext.h"
#include "input/policy/DefaultInputPolicyFactory.h"
#include "input/policy/InputContextState.h"
#include "input/policy/InputPipeline.h"
#include "input/policy/InputSourceRegistry.h"
#include "input/policy/UICommandDispatcher.h"
#include <doctest/doctest.h>

namespace
{
struct TextareaFixture {
    lv_obj_t *screen;
    lv_obj_t *textarea;
    input_policy::InputContextSnapshot previousContext;
    std::shared_ptr<input_policy::InputPipeline> pipeline;

    TextareaFixture()
    {
        if (!lv_is_initialized())
            lv_init();
        if (!lv_display_get_default())
            lv_display_create(320, 240);
        screen = lv_obj_create(nullptr);
        textarea = lv_textarea_create(screen);
        previousContext = input_policy::InputContextState::instance().getSnapshot();

        auto context = std::shared_ptr<input_policy::IInputContextProvider>(&input_policy::InputContextState::instance(),
                                                                            [](input_policy::IInputContextProvider *) {});
        auto dispatcher = std::shared_ptr<input_policy::IUICommandDispatcher>(&input_policy::UICommandDispatcher::instance(),
                                                                              [](input_policy::IUICommandDispatcher *) {});
        input_policy::InputSourceRegistry registry;
        input_policy::DefaultInputPolicyFactory factory;
        auto result = factory.build(registry, context, dispatcher);
        pipeline = std::make_shared<input_policy::InputPipeline>(result.bindingResolver, context, dispatcher);
        pipeline->setPolicyChain(std::move(result.chain));
    }

    ~TextareaFixture()
    {
        TextareaEditContext::release(textarea);
        input_policy::InputContextState::instance().setSnapshot(previousContext);
        lv_obj_delete(screen);
    }

    uint32_t processedKey(uint32_t key)
    {
        input_policy::InputEvent event{};
        event.sourceId = "textarea-test";
        event.rawKeyCode = event.resolvedKeyCode = key;
        std::vector<input_policy::InputEvent> output;
        CHECK(pipeline->process(event, input_policy::InputCapabilities{}, output));
        REQUIRE(output.size() == 1);
        return output.front().resolvedKeyCode;
    }
};
} // namespace

TEST_CASE("multi-line textarea focus keeps vertical arrows for cursor movement")
{
    TextareaFixture f;
    lv_textarea_set_text(f.textarea, "first line\nsecond line");
    lv_obj_set_size(f.textarea, 240, 80);
    lv_obj_update_layout(f.textarea);
    lv_textarea_set_cursor_pos(f.textarea, LV_TEXTAREA_CURSOR_LAST);
    const uint32_t originalPosition = lv_textarea_get_cursor_pos(f.textarea);
    TextareaEditContext::focus(f.textarea);
    const auto context = input_policy::InputContextState::instance().getSnapshot();
    CHECK(context.focusSemantic == input_policy::FocusSemantic::TextAreaMultiLine);
    CHECK(context.isEditMode);
    CHECK(context.canLeaveEditMode);

    uint32_t key = f.processedKey(LV_KEY_UP);
    CHECK(key == LV_KEY_UP);
    lv_obj_send_event(f.textarea, LV_EVENT_KEY, &key);
    CHECK(lv_textarea_get_cursor_pos(f.textarea) < originalPosition);
    CHECK(f.processedKey(LV_KEY_DOWN) == LV_KEY_DOWN);
}

TEST_CASE("one-line textarea focus keeps vertical focus navigation")
{
    TextareaFixture f;
    lv_textarea_set_one_line(f.textarea, true);
    TextareaEditContext::focus(f.textarea);
    const auto context = input_policy::InputContextState::instance().getSnapshot();
    CHECK(context.focusSemantic == input_policy::FocusSemantic::TextEdit);
    CHECK(context.isEditMode);
    CHECK(context.canLeaveEditMode);
    CHECK(f.processedKey(LV_KEY_UP) == LV_KEY_PREV);
    CHECK(f.processedKey(LV_KEY_DOWN) == LV_KEY_NEXT);

    lv_textarea_set_one_line(f.textarea, false);
    TextareaEditContext::focus(f.textarea);
    CHECK(f.processedKey(LV_KEY_UP) == LV_KEY_UP);
}

TEST_CASE("textarea exit events clear edit context on every panel")
{
    TextareaFixture f;
    lv_obj_add_event_cb(f.textarea, TextareaEditContext::handleEvent, LV_EVENT_ALL, nullptr);
    auto &context = input_policy::InputContextState::instance();
    for (uint32_t panelId : {1u, 2u, 3u, 4u}) {
        // Messages, settings, nodes and setup follow the same lifecycle without panel-specific exceptions.
        context.setActivePanelId(panelId);
        for (auto event : {LV_EVENT_DEFOCUSED, LV_EVENT_LEAVE, LV_EVENT_READY, LV_EVENT_CANCEL}) {
            CAPTURE(panelId);
            CAPTURE(event);
            lv_obj_send_event(f.textarea, LV_EVENT_FOCUSED, nullptr);
            lv_obj_send_event(f.textarea, event, nullptr);
            const auto snapshot = context.getSnapshot();
            CHECK(snapshot.focusSemantic == input_policy::FocusSemantic::Unknown);
            CHECK_FALSE(snapshot.isEditMode);
            CHECK_FALSE(snapshot.canLeaveEditMode);
        }
    }
}

TEST_CASE("delayed textarea exits preserve a new panel or focused widget context")
{
    TextareaFixture f;
    lv_obj_t *newTextarea = lv_textarea_create(f.screen);
    lv_obj_add_event_cb(f.textarea, TextareaEditContext::handleEvent, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(newTextarea, TextareaEditContext::handleEvent, LV_EVENT_ALL, nullptr);
    auto &context = input_policy::InputContextState::instance();
    context.setActivePanelId(1);
    lv_obj_send_event(f.textarea, LV_EVENT_FOCUSED, nullptr);

    SUBCASE("panel transition")
    {
        context.setActivePanelId(2);
        context.setFocusSemantic(input_policy::FocusSemantic::Map);
        context.setEditMode(false);
        context.setCanLeaveEditMode(false);
        lv_obj_send_event(f.textarea, LV_EVENT_DEFOCUSED, nullptr);
        CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::Map);
        CHECK(context.getSnapshot().activePanelId == 2);
    }
    SUBCASE("panel changes before its focus semantic")
    {
        context.setActivePanelId(2);
        lv_obj_send_event(f.textarea, LV_EVENT_DEFOCUSED, nullptr);
        CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::TextAreaMultiLine);
        CHECK(context.getSnapshot().isEditMode);
        CHECK(context.getSnapshot().canLeaveEditMode);
    }
    SUBCASE("new editor in the same panel")
    {
        // Both editors use the same semantic; ownership, rather than the semantic alone, distinguishes them.
        lv_obj_send_event(newTextarea, LV_EVENT_FOCUSED, nullptr);
        lv_obj_send_event(f.textarea, LV_EVENT_DEFOCUSED, nullptr);
        CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::TextAreaMultiLine);
        CHECK(context.getSnapshot().isEditMode);
        CHECK(context.getSnapshot().canLeaveEditMode);
        lv_obj_send_event(newTextarea, LV_EVENT_DEFOCUSED, nullptr);
        CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::Unknown);
    }
    SUBCASE("virtual keyboard in the same panel")
    {
        context.setFocusSemantic(input_policy::FocusSemantic::Keyboard);
        lv_obj_send_event(f.textarea, LV_EVENT_DEFOCUSED, nullptr);
        CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::Keyboard);
    }
    SUBCASE("escape already left editing")
    {
        context.setFocusSemantic(input_policy::FocusSemantic::Unknown);
        context.setEditMode(false);
        context.setCanLeaveEditMode(false);
        lv_obj_send_event(f.textarea, LV_EVENT_CANCEL, nullptr);
        CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::Unknown);
        CHECK_FALSE(context.getSnapshot().isEditMode);
        CHECK_FALSE(context.getSnapshot().canLeaveEditMode);
    }
    TextareaEditContext::release(newTextarea);
}

TEST_CASE("screen blank and wake restoration re-establishes textarea edit context")
{
    TextareaFixture f;
    lv_group_t *group = lv_group_create();
    lv_textarea_set_one_line(f.textarea, true);
    auto &context = input_policy::InputContextState::instance();
    context.setActivePanelId(1);
    lv_obj_add_event_cb(f.textarea, TextareaEditContext::handleEvent, LV_EVENT_ALL, nullptr);
    lv_group_add_obj(group, f.textarea);
    lv_group_focus_obj(f.textarea);

    CHECK(lv_group_get_focused(group) == f.textarea);
    CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::TextEdit);
    CHECK(context.getSnapshot().isEditMode);

    // Simulate screen unload during blankScreen(true) / screenSaving(true):
    // LVGL clears focus state on the unloaded screen's widgets and sends LV_EVENT_DEFOCUSED
    // while leaving the group's focused object pointer intact.
    lv_obj_remove_state(f.textarea, static_cast<lv_state_t>(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY | LV_STATE_EDITED));
    lv_obj_send_event(f.textarea, LV_EVENT_DEFOCUSED, nullptr);
    CHECK(lv_group_get_focused(group) == f.textarea);
    CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::Unknown);
    CHECK_FALSE(context.getSnapshot().isEditMode);

    // LVGL 9.6 keeps the group's focused object but does not restore its state or send FOCUSED
    // when asked to focus that same object again.
    context.setFocusSemantic(input_policy::FocusSemantic::Unknown);
    lv_obj_t *restored = lv_group_get_focused(group);
    lv_group_focus_obj(restored);
    CHECK_FALSE(lv_obj_has_state(f.textarea, LV_STATE_FOCUSED));
    CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::Unknown);

    // Wake restoration must re-send FOCUSED when the retained object is still the group's selection.
    if (lv_group_get_focused(group) == restored && !lv_obj_has_state(restored, LV_STATE_FOCUSED))
        lv_obj_send_event(restored, LV_EVENT_FOCUSED, nullptr);

    CHECK(lv_obj_has_state(f.textarea, LV_STATE_FOCUSED));
    CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::TextEdit);
    CHECK(context.getSnapshot().isEditMode);
    CHECK(context.getSnapshot().canLeaveEditMode);
    CHECK(f.processedKey(LV_KEY_UP) == LV_KEY_PREV);

    lv_group_delete(group);
}

TEST_CASE("screen wake restores textarea edit context when encoder focus state is retained")
{
    TextareaFixture f;
    lv_group_t *group = lv_group_create();
    lv_textarea_set_one_line(f.textarea, true);
    auto &context = input_policy::InputContextState::instance();
    context.setActivePanelId(1);
    lv_obj_add_event_cb(f.textarea, TextareaEditContext::handleEvent, LV_EVENT_ALL, nullptr);
    lv_group_add_obj(group, f.textarea);
    lv_group_focus_obj(f.textarea);

    context.setFocusSemantic(input_policy::FocusSemantic::Unknown);
    context.setEditMode(false);
    context.setCanLeaveEditMode(false);
    CHECK(lv_obj_has_state(f.textarea, LV_STATE_FOCUSED));
    CHECK_FALSE(context.getSnapshot().isEditMode);

    lv_group_focus_obj(f.textarea);
    CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::Unknown);

    lv_obj_send_event(f.textarea, LV_EVENT_FOCUSED, nullptr);
    CHECK(context.getSnapshot().focusSemantic == input_policy::FocusSemantic::TextEdit);
    CHECK(context.getSnapshot().isEditMode);
    CHECK(context.getSnapshot().canLeaveEditMode);
    CHECK(f.processedKey(LV_KEY_UP) == LV_KEY_PREV);

    lv_group_delete(group);
}

namespace
{
// the cursor may sit in the text area's right padding, but not outside the widget
bool cursorIsOnScreen(lv_obj_t *textarea)
{
    lv_obj_t *label = lv_textarea_get_label(textarea);
    lv_point_t letter;
    lv_label_get_letter_pos(label, lv_textarea_get_cursor_pos(textarea), &letter);
    lv_area_t text, box;
    lv_obj_get_coords(label, &text);
    lv_obj_get_coords(textarea, &box);
    const int32_t x = text.x1 + letter.x;
    const int32_t y = text.y1 + letter.y;
    return x >= box.x1 && x <= box.x2 && y >= box.y1 && y <= box.y2;
}

void attachScrollHandler(lv_obj_t *textarea)
{
    for (auto code : {LV_EVENT_SCROLL_BEGIN, LV_EVENT_SCROLL, LV_EVENT_SCROLL_END})
        lv_obj_add_event_cb(textarea, TextareaEditContext::handleScrollEvent, code, nullptr);
}

const char *const longText = "the quick brown fox jumps over the lazy dog and keeps running until it is far away";
} // namespace

TEST_CASE("one-line textarea scrolls to keep the cursor visible")
{
    TextareaFixture f;
    lv_textarea_set_one_line(f.textarea, true);
    lv_textarea_set_max_length(f.textarea, 220);
    lv_obj_set_width(f.textarea, 200);
    lv_obj_update_layout(f.textarea);
    attachScrollHandler(f.textarea);

    SUBCASE("physical keyboard")
    {
        for (const char *c = longText; *c; c++) {
            uint32_t key = *c;
            lv_obj_send_event(f.textarea, LV_EVENT_KEY, &key);
        }
    }
    SUBCASE("on-screen keyboard")
    {
        for (const char *c = longText; *c; c++) {
            const char letter[] = {*c, 0};
            lv_textarea_add_text(f.textarea, letter);
        }
    }

    // no timer has run: the scroll must be immediate, not animated
    CHECK(lv_obj_get_scroll_x(f.textarea) > 0);
    CHECK(cursorIsOnScreen(f.textarea));
    lv_textarea_set_cursor_pos(f.textarea, 0);
    CHECK(lv_obj_get_scroll_x(f.textarea) == 0);
    CHECK(cursorIsOnScreen(f.textarea));
    lv_textarea_set_cursor_pos(f.textarea, LV_TEXTAREA_CURSOR_LAST);
    CHECK(cursorIsOnScreen(f.textarea));
}

TEST_CASE("multi-line textarea scrolls to keep the cursor visible")
{
    TextareaFixture f;
    lv_obj_set_size(f.textarea, 100, 50);
    lv_obj_update_layout(f.textarea);
    attachScrollHandler(f.textarea);

    lv_textarea_add_text(f.textarea, longText);
    CHECK(lv_obj_get_scroll_y(f.textarea) > 0);
    CHECK(cursorIsOnScreen(f.textarea));
    lv_textarea_set_cursor_pos(f.textarea, 0);
    CHECK(lv_obj_get_scroll_y(f.textarea) == 0);
    CHECK(cursorIsOnScreen(f.textarea));
}

TEST_CASE("textarea scroll events do not bubble to the parent")
{
    TextareaFixture f;
    lv_textarea_set_one_line(f.textarea, true);
    lv_obj_add_flag(f.textarea, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_width(f.textarea, 100);
    lv_obj_update_layout(f.textarea);
    attachScrollHandler(f.textarea);
    uint32_t bubbled = 0;
    for (auto code : {LV_EVENT_SCROLL_BEGIN, LV_EVENT_SCROLL, LV_EVENT_SCROLL_END})
        lv_obj_add_event_cb(
            f.screen, [](lv_event_t *e) { ++*static_cast<uint32_t *>(lv_event_get_user_data(e)); }, code, &bubbled);

    lv_textarea_add_text(f.textarea, longText);
    lv_textarea_set_cursor_pos(f.textarea, 0);
    CHECK(bubbled == 0);
}
