#pragma once

#include "lvgl.h"
#include <stddef.h>
#include <stdint.h>

/**
 * A string subject that owns its double buffer (LVGL 9.6 requires the caller to
 * provide it). Setting the same text again does not notify observers.
 */
class StringSubject
{
  public:
    explicit StringSubject(size_t capacity = 64);
    ~StringSubject();
    StringSubject(const StringSubject &) = delete;
    StringSubject &operator=(const StringSubject &) = delete;

    void init(void);
    void set(const char *text);
    void setf(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
    const char *get(void) const;
    lv_subject_t *subject(void) const { return subj; }

  private:
    size_t capacity;
    char *buf = nullptr;
    char *prevBuf = nullptr;
    lv_subject_t *subj = nullptr;
};

/**
 * Change notification of a collection store. Published through a POINTER
 * subject; observers compare `seq` with the value they saw when they
 * subscribed, because LVGL calls a new observer immediately with the last published event.
 */
struct ModelChange {
    enum class Kind : uint8_t { None = 0, Added, Updated, Removed, Cleared, Status };
    Kind kind = Kind::None;
    uint32_t key = 0;   // node number or chat key
    uint32_t index = 0; // element index inside the keyed item (e.g. message index), if any
    uint32_t seq = 0;
};

/**
 * Helper for stores: publishes a ModelChange through a pointer subject, forcing
 * a notification even though the pointer itself does not change.
 */
class ChangePublisher
{
  public:
    void init(void);
    void publish(ModelChange::Kind kind, uint32_t key, uint32_t index = 0);
    lv_subject_t *subject(void) const { return subj; }
    uint32_t seq(void) const { return last.seq; }
    static const ModelChange *get(lv_subject_t *subject);

  private:
    lv_subject_t *subj = nullptr;
    ModelChange last;
};
