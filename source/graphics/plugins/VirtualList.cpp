#include "graphics/plugin/VirtualList.h"
#include "core/lv_group_private.h"
#include <algorithm>
#include <stdint.h>
#include <stdlib.h>

void VirtualList::attach(lv_obj_t *obj, Create c, Bind b)
{
    detach();
    if (!obj)
        return;
    panel = obj;
    create = std::move(c);
    bind = std::move(b);
    gap = lv_obj_get_style_pad_row(panel, LV_PART_MAIN);
    lv_obj_set_style_layout(panel, LV_LAYOUT_NONE, LV_PART_MAIN);
    lv_obj_set_scroll_dir(panel, LV_DIR_VER);
    spacer = lv_obj_create(panel);
    lv_obj_remove_style_all(spacer);
    lv_obj_set_size(spacer, 1, 1);
    lv_obj_set_clickable(spacer, false);
    lv_obj_add_event_cb(panel, panelEvent, LV_EVENT_SCROLL, this);
    lv_obj_add_event_cb(panel, panelEvent, LV_EVENT_SIZE_CHANGED, this);
}

void VirtualList::detach(void)
{
    if (panel)
        lv_obj_remove_event_cb_with_user_data(panel, panelEvent, this);
    panel = spacer = nullptr;
    rows.clear();
    items.clear();
    rowHeight = 0;
}

void VirtualList::panelEvent(lv_event_t *e)
{
    static_cast<VirtualList *>(lv_event_get_user_data(e))->update();
}

void VirtualList::setItems(std::vector<uint32_t> keys)
{
    if (!panel)
        return;
    // of the items in view, the one that moved least stays in place; one jumping away must not drag the view along
    int32_t pitch = rowHeight + gap;
    int32_t scrollY = lv_obj_get_scroll_y(panel);
    ptrdiff_t moved = PTRDIFF_MAX;
    if (scrollY > 0 && pitch > 0) {
        size_t top = scrollY / pitch;
        size_t end = std::min<size_t>(items.size(), top + lv_obj_get_content_height(panel) / pitch + 1);
        for (size_t i = top; i < end; i++) {
            auto it = std::find(keys.begin(), keys.end(), items[i]);
            ptrdiff_t delta = (it - keys.begin()) - (ptrdiff_t)i;
            if (it != keys.end() && std::abs(delta) < std::abs(moved))
                moved = delta;
        }
    }
    items = std::move(keys);
    update();

    lv_obj_update_layout(panel);
    if (moved != PTRDIFF_MAX && moved != 0)
        lv_obj_scroll_to_y(panel, std::max<int32_t>(0, scrollY + (int32_t)moved * pitch), LV_ANIM_OFF);
    // the content may have shrunk below the scroll position
    lv_obj_readjust_scroll(panel, LV_ANIM_OFF);
    update();
}

bool VirtualList::addRow(void)
{
    lv_obj_t *row = create ? create(panel) : nullptr;
    if (!row)
        return false;
    lv_obj_set_scroll_on_focus(row, false);
    lv_obj_add_event_cb(row, rowFocused, LV_EVENT_FOCUSED, nullptr);
    rows.push_back({row, 0});
    return true;
}

// keypad and encoder steps must not outrun an animated scroll: the next row has to exist for the next step.
// Touching a row does not scroll, it would move the card under the finger.
void VirtualList::rowFocused(lv_event_t *e)
{
    lv_indev_t *indev = lv_indev_active();
    if (!indev || lv_indev_get_type(indev) != LV_INDEV_TYPE_POINTER)
        lv_obj_scroll_to_view(lv_event_get_current_target_obj(e), LV_ANIM_OFF);
}

void VirtualList::update(void)
{
    if (!panel || updating)
        return;
    updating = true;
    lv_obj_update_layout(panel);
    if (!rowHeight && !items.empty()) {
        if (rows.empty() && !addRow()) {
            updating = false;
            return;
        }
        lv_obj_update_layout(rows[0].obj);
        rowHeight = lv_obj_get_height(rows[0].obj);
    }
    const int32_t pitch = rowHeight + gap;
    const size_t n = items.size();
    lv_obj_set_y(spacer, n && pitch ? (int32_t)n * pitch - gap - 1 : 0);

    // the rows in view, one more at each side for focus movement and one for partly visible rows
    size_t count = 0;
    if (n && pitch > 0) {
        size_t wanted = std::min<size_t>(n, lv_obj_get_content_height(panel) / pitch + 4);
        while (rows.size() < wanted && addRow())
            ;
        count = std::min(rows.size(), n);
    }
    int32_t scrollY = std::max<int32_t>(0, lv_obj_get_scroll_y(panel));
    size_t first = pitch > 0 && scrollY > pitch ? scrollY / pitch - 1 : 0;
    if (first + count > n)
        first = n - count;

    // rows that stay in view keep their key, so focus and state move with it
    std::vector<lv_obj_t *> ordered(count, nullptr);
    std::vector<bool> used(rows.size(), false);
    for (size_t i = 0; i < count; i++) {
        for (size_t r = 0; r < rows.size(); r++) {
            if (!used[r] && rows[r].key == items[first + i]) {
                ordered[i] = rows[r].obj;
                used[r] = true;
                break;
            }
        }
    }
    size_t next = 0;
    for (size_t i = 0; i < count; i++) {
        if (ordered[i])
            continue;
        while (used[next])
            next++;
        used[next] = true;
        ordered[i] = rows[next].obj;
        rows[next].key = items[first + i];
        bind(rows[next].obj, rows[next].key);
    }
    for (size_t i = 0; i < count; i++) {
        lv_obj_set_y(ordered[i], (int32_t)(first + i) * pitch);
        lv_obj_set_hidden(ordered[i], false);
    }
    for (size_t r = 0; r < rows.size(); r++) {
        if (!used[r]) {
            rows[r].key = 0;
            lv_obj_set_hidden(rows[r].obj, true);
        }
    }
    orderGroup(ordered);
    updating = false;
}

// keypad and encoder walk through the group, which therefore has to follow the item order
void VirtualList::orderGroup(const std::vector<lv_obj_t *> &ordered)
{
    lv_group_t *group = ordered.empty() ? nullptr : lv_obj_get_group(ordered[0]);
    if (!group)
        return;
    lv_ll_t *list = &group->obj_ll;
    auto isRow = [this](const lv_obj_t *obj) {
        return std::any_of(rows.begin(), rows.end(), [obj](const Row &r) { return r.obj == obj; });
    };
    // the rows move, in item order, before whatever follows them
    void *after = nullptr;
    bool seen = false;
    for (void *node = lv_ll_get_head(list); node && !after; node = lv_ll_get_next(list, node)) {
        if (isRow(*static_cast<lv_obj_t **>(node)))
            seen = true;
        else if (seen)
            after = node;
    }
    for (lv_obj_t *row : ordered) {
        for (void *node = lv_ll_get_head(list); node; node = lv_ll_get_next(list, node)) {
            if (*static_cast<lv_obj_t **>(node) == row) {
                lv_ll_move_before(list, node, after);
                break;
            }
        }
    }
}

void VirtualList::refresh(uint32_t key)
{
    if (lv_obj_t *row = rowOf(key))
        bind(row, key);
}

void VirtualList::refreshAll(void)
{
    for (const Row &r : rows) {
        if (r.key)
            bind(r.obj, r.key);
    }
}

void VirtualList::scrollTo(uint32_t key)
{
    auto it = std::find(items.begin(), items.end(), key);
    if (!panel || it == items.end())
        return;
    lv_obj_scroll_to_y(panel, (int32_t)(it - items.begin()) * (rowHeight + gap), LV_ANIM_OFF);
    update();
}

lv_obj_t *VirtualList::rowOf(uint32_t key) const
{
    for (const Row &r : rows) {
        if (key && r.key == key)
            return r.obj;
    }
    return nullptr;
}

uint32_t VirtualList::keyOf(const lv_obj_t *row) const
{
    for (const Row &r : rows) {
        if (r.obj == row)
            return r.key;
    }
    return 0;
}
