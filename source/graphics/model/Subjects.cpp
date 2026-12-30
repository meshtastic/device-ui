#include "graphics/model/Subjects.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

StringSubject::StringSubject(size_t capacity) : capacity(capacity) {}

StringSubject::~StringSubject()
{
    if (subj)
        lv_subject_delete(subj);
    delete[] buf;
    delete[] prevBuf;
}

void StringSubject::init(void)
{
    if (subj)
        return;
    buf = new char[capacity]();
    prevBuf = new char[capacity]();
    subj = lv_subject_create(LV_SUBJECT_TYPE_STRING);
    lv_subject_set_string_buffer_static(subj, buf, prevBuf, capacity);
    lv_subject_set_string(subj, "");
}

void StringSubject::set(const char *text)
{
    if (!subj)
        return;
    if (!text)
        text = "";
    if (strncmp(text, buf, capacity) == 0)
        return;
    lv_subject_set_string(subj, text);
}

void StringSubject::setf(const char *fmt, ...)
{
    char tmp[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(tmp, sizeof(tmp), fmt, args);
    va_end(args);
    set(tmp);
}

const char *StringSubject::get(void) const
{
    return buf ? buf : "";
}

void ChangePublisher::init(void)
{
    if (!subj)
        subj = lv_subject_create(LV_SUBJECT_TYPE_POINTER);
}

void ChangePublisher::publish(ModelChange::Kind kind, uint32_t key, uint32_t index)
{
    last.kind = kind;
    last.key = key;
    last.index = index;
    last.seq++;
    if (!subj)
        return;
    if (lv_subject_get_pointer(subj) == &last)
        lv_subject_notify(subj);
    else
        lv_subject_set_pointer(subj, &last);
}

const ModelChange *ChangePublisher::get(lv_subject_t *subject)
{
    return static_cast<const ModelChange *>(lv_subject_get_pointer(subject));
}
