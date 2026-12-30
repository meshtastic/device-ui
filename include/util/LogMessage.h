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
 * @brief Structure for storing message logs containing the actual payload
 */
struct LogMessage : public LogMessageHeader {
    uint8_t bytes[messagePayloadSize];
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
        assert(_len < messagePayloadSize);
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

    /**
     * Read the header as stored by 32-bit targets. It is a raw struct, so its layout depends on the time_t of the
     * toolchain: 4 bytes up to ESP-IDF 4 (20 byte header), 8 bytes since ESP-IDF 5 (24 byte header):
     *   size:2 pad:2 time:4|8 from:4 to:4 ch:1 status:1 trashFlag:1 pad:1
     * Bytes 8..11 tell them apart: upper half of the 64-bit time (zero until 2106) or sender node (never zero).
     * @return header length, 0 if incomplete
     */
    size_t readHeader32(const std::function<size_t(uint8_t *, size_t)> &read)
    {
        constexpr size_t legacyLen = 20, currentLen = 24;
        uint8_t raw[currentLen];
        if (read(raw, legacyLen) != legacyLen)
            return 0;
        uint32_t timeHigh;
        memcpy(&timeHigh, raw + 8, sizeof(timeHigh));
        const size_t len = timeHigh ? legacyLen : currentLen;
        if (len == currentLen && read(raw + legacyLen, currentLen - legacyLen) != currentLen - legacyLen)
            return 0;

        uint32_t timeLow;
        memcpy(&_size, raw, sizeof(_size));
        memcpy(&timeLow, raw + 4, sizeof(timeLow));
        time = timeLow;
        const uint8_t *tail = raw + len - 12; // same fields in both layouts
        memcpy(&from, tail, sizeof(from));
        memcpy(&to, tail + 4, sizeof(to));
        ch = tail[8];
        status = static_cast<MsgStatus>(tail[9]);
        trashFlag = tail[10] != 0;
        reserved = 0;
        return len;
    }

    virtual size_t deserialize(std::function<size_t(uint8_t *, size_t)> read) override
    {
        constexpr size_t headerLen = sizeof(LogMessageHeader) - 8;
        size_t len;
        if constexpr (sizeof(void *) == 4 && sizeof(time_t) == 8)
            len = readHeader32(read);
        else
            len = read((uint8_t *)&_size, headerLen) == headerLen ? headerLen : 0;
        if (len && _size < messagePayloadSize) {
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