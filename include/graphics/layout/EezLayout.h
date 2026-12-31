#pragma once

#include "graphics/layout/LayoutProvider.h"

/**
 * Layout backed by an EEZ Studio export (generated/ui_<view>). Screens are
 * created on demand with the generated create_screen_*() functions and their
 * widgets named from the `objects` struct fields (tools/eez_names.py), so plugins resolve them by name like any other layout.
 */
class EezLayout : public LayoutProvider
{
  public:
    explicit EezLayout(SizeClass c) : LayoutProvider(c) {}
    const char *name(void) const override { return "eez"; }
    lv_obj_t *createBootScreen(void) override;
    bool supports(Route route) const override;
    lv_obj_t *createScreen(Route route) override;
    lv_obj_t *createWidget(const char *component, lv_obj_t *parent) override;
    bool hasWidget(const char *component) const override;
    const void *image(const char *name) const override;
};
