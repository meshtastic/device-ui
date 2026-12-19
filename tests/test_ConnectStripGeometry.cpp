// Regression test for the connecting strip in ConnectScreen::okCallback(): the "Connecting ..."
// label and the Cancel button must not overlap. The theme's default object padding shifts
// BOTTOM_MID-aligned children up (LVGL aligns inside the padded content box), which used to put
// the cancel button on top of the label; the strip therefore zeroes its padding and the geometry
// below mirrors the real widgets (styleSurface border 3, makeButton 70x22 with border 1).
#include <doctest/doctest.h>
#include <lvgl.h>

#include "fonts.h"

namespace
{
void ensureLvgl()
{
    if (!lv_is_initialized())
        lv_init();
    if (!lv_display_get_default())
        lv_display_create(320, 240);
}
} // namespace

TEST_CASE("connecting strip keeps label and cancel button apart")
{
    ensureLvgl();
    lv_obj_t *screen = lv_obj_create(nullptr);
    lv_obj_set_size(screen, 320, 240);

    lv_obj_t *panel = lv_obj_create(screen);
    lv_obj_set_size(panel, LV_PCT(95), LV_PCT(95));
    lv_obj_align(panel, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_pad_all(panel, 6, LV_PART_MAIN);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);

    // okCallback(): floating connecting strip
    lv_obj_t *strip = lv_obj_create(panel);
    lv_obj_set_size(strip, LV_PCT(100), 56);
    lv_obj_align(strip, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(strip, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_style_border_width(strip, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(strip, 12, LV_PART_MAIN);
    lv_obj_remove_flag(strip, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(strip, 0, LV_PART_MAIN);

    lv_obj_t *label = lv_label_create(strip);
    lv_label_set_text(label, "Connecting ...");
    lv_obj_set_style_text_font(label, &ui_font_montserrat_14, LV_PART_MAIN);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 4);

    lv_obj_t *cancel = lv_button_create(strip);
    lv_obj_set_size(cancel, 70, 22);
    lv_obj_set_style_border_width(cancel, 1, LV_PART_MAIN);
    lv_obj_t *cancelLabel = lv_label_create(cancel);
    lv_label_set_text(cancelLabel, "Cancel");
    lv_obj_set_style_text_font(cancelLabel, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_center(cancelLabel);
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_MID, 0, 0);

    lv_obj_update_layout(panel);

    const int labelTop = lv_obj_get_y(label);
    const int labelBottom = labelTop + lv_obj_get_height(label);
    const int cancelTop = lv_obj_get_y(cancel);
    const int cancelBottom = cancelTop + lv_obj_get_height(cancel);

    CHECK(labelTop >= 0);
    CHECK_MESSAGE(cancelBottom <= lv_obj_get_height(strip), "cancel button stays inside the strip");
    CHECK_MESSAGE(labelBottom <= cancelTop, "cancel button sits below the label");
    CHECK_MESSAGE(cancelTop - labelBottom >= 2, "visible gap between label and cancel button");

    lv_obj_delete(screen);
}