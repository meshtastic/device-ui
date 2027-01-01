#pragma once

#include "lvgl.h"
#include <functional>
#include <stdint.h>
#include <vector>

/**
 * A scrollable list of equally high rows that only builds the rows in view; rows are recycled while scrolling.
 * Works with any layout: the caller creates and fills the rows, the list places them. Keys are never 0.
 */
class VirtualList
{
  public:
    using Create = std::function<lv_obj_t *(lv_obj_t *parent)>;
    using Bind = std::function<void(lv_obj_t *row, uint32_t key)>;

    VirtualList() = default;
    VirtualList(const VirtualList &) = delete;
    VirtualList &operator=(const VirtualList &) = delete;

    // takes over the layout of `panel`; `create` is called on demand, `bind` whenever a row shows another key
    void attach(lv_obj_t *panel, Create create, Bind bind);
    // forget all widgets; they are deleted with the panel
    void detach(void);

    // keys in display order; the view stays with its items rather than its position
    void setItems(std::vector<uint32_t> keys);
    void refresh(uint32_t key);
    void refreshAll(void);
    void scrollTo(uint32_t key);

    size_t size(void) const { return items.size(); }
    uint32_t keyAt(size_t index) const { return index < items.size() ? items[index] : 0; }
    // row currently showing the key, nullptr if it is out of view
    lv_obj_t *rowOf(uint32_t key) const;
    // key shown by a row, 0 if none
    uint32_t keyOf(const lv_obj_t *row) const;
    size_t poolSize(void) const { return rows.size(); }

  private:
    struct Row {
        lv_obj_t *obj;
        uint32_t key; // 0 = unused
    };

    void update(void);
    bool addRow(void);
    void orderGroup(const std::vector<lv_obj_t *> &ordered);
    static void panelEvent(lv_event_t *e);
    static void rowFocused(lv_event_t *e);

    lv_obj_t *panel = nullptr;
    lv_obj_t *spacer = nullptr; // defines the scrollable height
    Create create;
    Bind bind;
    std::vector<uint32_t> items;
    std::vector<Row> rows;
    int32_t rowHeight = 0;
    int32_t gap = 0;
    bool updating = false;
};
