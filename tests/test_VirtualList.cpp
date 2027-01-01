/*
 * VirtualList (source/graphics/plugins/VirtualList.cpp) shows hundreds of nodes with a handful of rows.
 * Guards against building a row per item, rows showing the wrong item after scrolling, a focused row changing
 * its item when the order changes, and keypad/encoder navigation walking the rows out of item order.
 */
#include "graphics/plugin/VirtualList.h"

#include <doctest/doctest.h>

#include <map>
#include <numeric>
#include <vector>

namespace
{
constexpr int32_t rowHeight = 40, gap = 4;

struct Fixture {
    lv_obj_t *screen;
    lv_obj_t *panel;
    lv_group_t *group;
    VirtualList list;
    std::map<lv_obj_t *, uint32_t> shown;
    unsigned created = 0;

    Fixture()
    {
        if (!lv_is_initialized())
            lv_init();
        if (!lv_display_get_default())
            lv_display_create(320, 240);
        screen = lv_obj_create(nullptr);
        panel = lv_obj_create(screen);
        lv_obj_set_size(panel, 200, 200);
        lv_obj_set_style_pad_all(panel, 0, 0);
        lv_obj_set_style_border_width(panel, 0, 0);
        lv_obj_set_style_pad_row(panel, gap, 0);
        group = lv_group_create();
        list.attach(
            panel,
            [this](lv_obj_t *parent) {
                lv_obj_t *row = lv_button_create(parent);
                lv_group_add_obj(group, row);
                lv_obj_set_size(row, lv_pct(100), rowHeight);
                created++;
                return row;
            },
            [this](lv_obj_t *row, uint32_t key) { shown[row] = key; });
    }
    ~Fixture()
    {
        list.detach();
        lv_obj_delete(screen);
        lv_group_delete(group);
    }

    std::vector<uint32_t> keysInGroupOrder()
    {
        std::vector<uint32_t> keys;
        for (uint32_t i = 0; i < lv_group_get_obj_count(group); i++) {
            lv_obj_t *row = lv_group_get_obj_by_index(group, i);
            if (!lv_obj_is_hidden(row))
                keys.push_back(list.keyOf(row));
        }
        return keys;
    }
};

std::vector<uint32_t> range(uint32_t first, size_t count)
{
    std::vector<uint32_t> keys(count);
    std::iota(keys.begin(), keys.end(), first);
    return keys;
}
} // namespace

TEST_CASE("virtual list builds only the rows in view and binds them to their items")
{
    Fixture f;
    f.list.setItems(range(1, 200));
    CHECK(f.created < 12);
    REQUIRE(f.list.rowOf(1));
    CHECK(f.shown[f.list.rowOf(1)] == 1);
    CHECK_FALSE(f.list.rowOf(150));

    f.list.scrollTo(150);
    lv_obj_update_layout(f.screen);
    REQUIRE(f.list.rowOf(150));
    CHECK(f.shown[f.list.rowOf(150)] == 150);
    CHECK(lv_obj_get_y(f.list.rowOf(150)) == 149 * (rowHeight + gap));
    lv_area_t row, panel;
    lv_obj_get_coords(f.list.rowOf(150), &row);
    lv_obj_get_coords(f.panel, &panel);
    CHECK(row.y1 == panel.y1); // scrolled to the top of the view
    CHECK_FALSE(f.list.rowOf(1));
    CHECK(f.created < 12);
}

TEST_CASE("virtual list rows follow their item and the group follows the item order")
{
    Fixture f;
    f.list.setItems(range(1, 200));
    lv_obj_t *row = f.list.rowOf(3);
    REQUIRE(row);

    // item 5 moves to the top, everything else shifts down
    std::vector<uint32_t> items = range(1, 200);
    items.erase(items.begin() + 4);
    items.insert(items.begin(), 5);
    f.list.setItems(items);
    CHECK(f.list.rowOf(3) == row);

    f.list.scrollTo(100);
    std::vector<uint32_t> keys = f.keysInGroupOrder();
    REQUIRE(keys.size() > 2);
    CHECK(keys == range(keys.front(), keys.size()));
}

TEST_CASE("virtual list keeps up with fast keypad and encoder steps")
{
    Fixture f;
    f.list.setItems(range(1, 200));
    lv_group_focus_obj(f.list.rowOf(1));
    // no time passes between the steps, so nothing animated gets anywhere
    for (uint32_t key = 2; key <= 40; key++) {
        lv_group_focus_next(f.group);
        REQUIRE(f.list.keyOf(lv_group_get_focused(f.group)) == key);
    }
    for (uint32_t key = 39; key >= 1; key--) {
        lv_group_focus_prev(f.group);
        REQUIRE(f.list.keyOf(lv_group_get_focused(f.group)) == key);
    }
}

TEST_CASE("virtual list view stays where it is when the item at its top jumps away")
{
    Fixture f;
    f.list.setItems(range(1, 200));
    f.list.scrollTo(100);

    // the item at the top is heard again and moves to the front
    std::vector<uint32_t> items = range(1, 200);
    items.erase(items.begin() + 99);
    items.insert(items.begin(), 100);
    f.list.setItems(items);
    CHECK(lv_obj_get_scroll_y(f.panel) == 99 * (rowHeight + gap)); // not at the top
    CHECK(f.list.rowOf(101));
}

TEST_CASE("virtual list hides the rows it does not need")
{
    Fixture f;
    f.list.setItems(range(1, 200));
    f.list.setItems(range(7, 2));
    CHECK(f.keysInGroupOrder() == range(7, 2));
    f.list.setItems({});
    CHECK(f.keysInGroupOrder().empty());
}
