#pragma once

#include "graphics/layout/LayoutConfig.h"
#include "graphics/layout/LayoutMetrics.h"
#include "graphics/plugin/Intent.h"
#include "lvgl.h"

class UIModel;

/**
 * Builds the widgets of one size class. A layout may be generated C (EEZ
 * Studio) or declarative (XML); plugins only see widgets through their names, so they work with any layout.
 *
 * Dynamic content is created through createWidget() with these components and
 * child names: "node_entry"        : short_name, long_name "chat_entry" :
 * chat_id, chat_name "message_container" : (root only) "sent_message"      :
 * time_label, text_label "received_message"  : time_label, text_label
 *
 * Optional (see hasWidget()): "message_separator" : date_label "reaction_chip" : emoji_image, emoji_label
 * "tapback_menu" : tapback_bar, tapback_0..5 with emoji_image "virtual_keyboard" : (root keyboard)
 * The tapbacks are the images tapback_<love|like|dislike|laugh|emphasize|question>[_small] of image().
 * The node list's popups "node_menu", "node_filter", "node_rename", "node_confirm", "node_trace" (with
 * "trace_hop") and "node_qr" are optional too; their child names are those of layouts/large.
 */
class LayoutProvider
{
  public:
    enum class FontRole : uint8_t { Small = 0, Normal, Large, Huge };

    explicit LayoutProvider(SizeClass c) : tokens(LayoutMetrics::forClass(c)) {}
    virtual ~LayoutProvider() = default;

    virtual const char *name(void) const = 0;
    const LayoutMetrics &metrics(void) const { return tokens; }

    // load fonts/icons and register model subjects; called once after LVGL is up
    virtual void init(UIModel &model) { (void)model; }
    virtual lv_obj_t *createBootScreen(void) = 0;
    virtual bool supports(Route route) const = 0;
    // build the screen of a route; focusable widgets join the current default group
    virtual lv_obj_t *createScreen(Route route) = 0;
    virtual lv_obj_t *createWidget(const char *component, lv_obj_t *parent) = 0;
    // whether createWidget() can build the component; layouts without it fall back to simpler UI
    virtual bool hasWidget(const char *component) const = 0;
    virtual const lv_font_t *font(FontRole role) const;
    // re-colour the given live screens after colors::select(); layouts with baked-in colours ignore it
    virtual void applyPalette(lv_obj_t *const *roots, size_t count)
    {
        (void)roots;
        (void)count;
    }
    // named image source of this layout (e.g. "no_tile_image"), nullptr if it has none
    virtual const void *image(const char *name) const
    {
        (void)name;
        return nullptr;
    }

  protected:
    LayoutMetrics tokens; // layouts may adapt them to the display in init()
};
