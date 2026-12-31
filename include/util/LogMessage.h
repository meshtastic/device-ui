#pragma once

#include "ILogEntry.h"
#include <assert.h>
#include <cstring>
#include <ctime>

constexpr uint32_t messagePayloadSize = 233;

/**
 * @brief Header for storing message logs containing the actual size of the payload
 * Note: this struct does have vtable pointers, i.e. sizeof(LogMessageHeader)-8 is the real data size
 */
struct LogMessageHeader : public ILogEntry {
    size_t length(void) const override { return _size; }

    uint16_t _size;
    time_t time;
    uint32_t from;
    uint32_t to;
    uint8_t ch;
    enum MsgStatus : uint8_t { eNone, eDefault, eHeard, eNoResponse, eAcked, eFailed, eDeleted, eUnread } status;
    bool trashFlag;
    uint32_t reserved;
};

/**
 * @brief Optional data stored behind the text's NUL terminator. Readers that take the payload as a C string
 * ignore it. (The header's `reserved` field is not written on 32 bit targets.)
 */
struct __attribute__((packed)) LogMessageMeta {
    static constexpr uint8_t magic = 0xA5;
    uint8_t marker = magic;
    uint8_t reaction = 0; // the text is a tapback to replyId
    uint8_t error = 0;    // meshtastic_Routing_Error of a failed delivery
    int16_t rssi = 0;     // of the acknowledgement, 0 = unknown
    uint32_t packetId = 0;
    uint32_t replyId = 0;
};

/**
 * @brief Structure for storing message logs containing the actual payload
 */
struct LogMessage : public LogMessageHeader {
    // text, NUL, meta, terminating NUL
    uint8_t bytes[messagePayloadSize + sizeof(LogMessageMeta) + 2];

    size_t textLength(void) const { return strnlen((const char *)bytes, _size); }

    bool getMeta(LogMessageMeta &meta) const
    {
        size_t text = textLength();
        if (text > messagePayloadSize || _size != text + 1 + sizeof(LogMessageMeta) || bytes[text + 1] != LogMessageMeta::magic)
            return false;
        memcpy(&meta, bytes + text + 1, sizeof(meta));
        return true;
    }

    void setMeta(const LogMessageMeta &meta)
    {
        size_t text = textLength();
        if (text > messagePayloadSize)
            return;
        bytes[text] = 0;
        memcpy(bytes + text + 1, &meta, sizeof(meta));
        _size = (uint16_t)(text + 1 + sizeof(meta));
    }
};

/**
 * Log message envelope that implements the actual interface for ILogEntry
 * (size, serialize and deserialize)
 */
class LogMessageEnv : public LogMessage
{
  public:
    LogMessageEnv(void) = default;
    LogMessageEnv(uint32_t _from, uint32_t _to, uint16_t _ch, time_t _time, MsgStatus _status, bool _trashFlag, uint32_t _len,
                  const uint8_t *msg)
    {
        assert(_len <= messagePayloadSize);
        _size = (uint16_t)_len;
        time = _time;
        from = _from;
        to = _to;
        ch = _ch;
        status = _status;
        trashFlag = _trashFlag;
        reserved = 0;
        if (_len)
            memcpy(bytes, msg, _len);
    }

    size_t size(void) const override { return sizeof(LogMessageHeader) - 8 + _size; }

    virtual size_t serialize(std::function<size_t(const uint8_t *, size_t)> write) const override
    {
        return write((uint8_t *)&_size, sizeof(LogMessageHeader) - 8) + write(bytes, _size);
    }

    virtual size_t deserialize(std::function<size_t(uint8_t *, size_t)> read) override
    {
        size_t len = read((uint8_t *)&_size, sizeof(LogMessageHeader) - 8);
        if (len == sizeof(LogMessageHeader) - 8 && _size < sizeof(bytes)) {
            const size_t payloadRead = _size ? read(bytes, _size) : 0;
            if (payloadRead != _size)
                return 0;
            len += payloadRead;
            bytes[_size] = 0;
        } else {
            _size = 0;
            bytes[0] = 0;
            return 0;
        }
        return len;
    }
};