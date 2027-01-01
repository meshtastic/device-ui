#include "graphics/plugin/GfxPlugin.h"
#include <string.h>

namespace
{
struct ActivateBinding {
    GfxPlugin *plugin;
    Intent intent;
};
} // namespace

GfxPlugin::GfxPlugin(Route route, const char *name) : route(route), name(name) {}

GfxPlugin::~GfxPlugin()
{
    detach();
}

void GfxPlugin::setContext(IIntentSink *s, LayoutProvider *l, UIModel *m)
{
    sink = s;
    layout = l;
    model = m;
}

lv_obj_t *GfxPlugin::findByName(lv_obj_t *root, const char *names)
{
    if (!root || !names)
        return nullptr;
    char name[64];
    const char *p = names;
    while (*p) {
        const char *end = strchr(p, '|');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > 0 && len < sizeof(name)) {
            memcpy(name, p, len);
            name[len] = '\0';
            lv_obj_t *obj = lv_obj_find_by_name(root, name);
            if (obj)
                return obj;
        }
        if (!end)
            break;
        p = end + 1;
    }
    return nullptr;
}

void GfxPlugin::attach(lv_obj_t *scr, lv_group_t *grp)
{
    screen = scr;
    group = grp;
    size_t count = 0;
    const char *const *names = slotNames(count);
    slots.assign(count, nullptr);
    for (size_t i = 0; i < count; i++)
        slots[i] = findByName(screen, names[i]);
    onAttach();
}

void GfxPlugin::detach(void)
{
    if (!screen)
        return;
    onDetach();
    for (Observer *o : observers) {
        lv_observer_delete(o->handle);
        delete o;
    }
    observers.clear();
    slots.clear();
    screen = nullptr;
    group = nullptr;
}

lv_obj_t *GfxPlugin::defaultFocus(void)
{
    if (!group)
        return nullptr;
    for (lv_obj_t *obj : slots) {
        if (obj && lv_obj_get_group(obj) == group)
            return obj;
    }
    return nullptr;
}

void GfxPlugin::emit(const Intent &intent)
{
    if (sink)
        sink->onIntent(intent);
}

void GfxPlugin::onActivate(lv_obj_t *obj, const Intent &intent)
{
    if (!obj)
        return;
    auto *binding = new ActivateBinding{this, intent};
    lv_obj_add_event_cb(
        obj,
        [](lv_event_t *e) {
            auto *b = static_cast<ActivateBinding *>(lv_event_get_user_data(e));
            if (lv_event_get_code(e) == LV_EVENT_DELETE) {
                delete b;
            } else if (lv_event_get_code(e) == ActivateEvent) {
                b->plugin->emit(b->intent);
            }
        },
        LV_EVENT_ALL, binding);
}

void GfxPlugin::observe(ChangePublisher &publisher, std::function<void(const ModelChange &)> fn)
{
    auto *o = new Observer{this, publisher.seq(), std::move(fn), nullptr};
    o->handle = lv_subject_add_observer(
        publisher.subject(),
        [](lv_observer_t *observer, lv_subject_t *subject) {
            auto *self = static_cast<Observer *>(lv_observer_get_user_data(observer));
            const ModelChange *change = ChangePublisher::get(subject);
            if (!change || change->seq <= self->seenSeq)
                return;
            self->seenSeq = change->seq;
            self->fn(*change);
        },
        o);
    observers.push_back(o);
}

void GfxPlugin::bindText(lv_obj_t *label, lv_subject_t *subject, const char *fmt)
{
    if (label && subject)
        lv_label_bind_text(label, subject, fmt);
}

void GfxPlugin::setOneLine(lv_obj_t *label)
{
    if (label)
        lv_obj_set_height(label, lv_font_get_line_height(lv_obj_get_style_text_font(label, LV_PART_MAIN)));
}
