#include "util/LogMessage.h"
#include <algorithm>
#include <doctest/doctest.h>
#include <vector>

namespace
{
constexpr uint32_t sentAt = 1760000000;

struct Stream {
    std::vector<uint8_t> bytes;
    size_t position = 0;

    template <typename T> void put(T value)
    {
        const auto *data = reinterpret_cast<const uint8_t *>(&value);
        bytes.insert(bytes.end(), data, data + sizeof(value));
    }

    // entry as written by a 32-bit target; Time is its time_t
    template <typename Time> void putEntry(uint32_t from, const char *text)
    {
        put<uint16_t>(strlen(text));
        put<uint16_t>(0xa5a5); // padding is not initialized
        put<Time>(sentAt);
        put<uint32_t>(from);
        put<uint32_t>(UINT32_MAX);
        put<uint8_t>(3);
        put<uint8_t>(LogMessage::eAcked);
        put<uint8_t>(1);
        put<uint8_t>(0xa5);
        bytes.insert(bytes.end(), text, text + strlen(text));
    }

    std::function<size_t(uint8_t *, size_t)> reader()
    {
        return [this](uint8_t *data, size_t length) {
            const size_t available = std::min(length, bytes.size() - position);
            std::copy_n(bytes.begin() + position, available, data);
            position += available;
            return available;
        };
    }
};

void checkHeader(const LogMessageEnv &entry, uint32_t from, size_t length)
{
    CHECK(entry.length() == length);
    CHECK(entry.time == sentAt);
    CHECK(entry.from == from);
    CHECK(entry.to == UINT32_MAX);
    CHECK(entry.ch == 3);
    CHECK(entry.status == LogMessage::eAcked);
    CHECK(entry.trashFlag);
}
} // namespace

TEST_CASE("32-bit message log headers are read with either time_t size")
{
    Stream stream;
    LogMessageEnv entry;

    SUBCASE("32-bit time_t")
    {
        stream.putEntry<uint32_t>(0x12345678, "");
        CHECK(entry.readHeader32(stream.reader()) == 20);
        checkHeader(entry, 0x12345678, 0);
    }

    SUBCASE("64-bit time_t")
    {
        stream.putEntry<uint64_t>(0x12345678, "");
        CHECK(entry.readHeader32(stream.reader()) == 24);
        checkHeader(entry, 0x12345678, 0);
    }

    SUBCASE("both in one log file")
    {
        stream.putEntry<uint32_t>(1, "old");
        stream.putEntry<uint64_t>(2, "newer");
        CHECK(entry.readHeader32(stream.reader()) == 20);
        checkHeader(entry, 1, 3);
        stream.position += entry.length();
        CHECK(entry.readHeader32(stream.reader()) == 24);
        checkHeader(entry, 2, 5);
        stream.position += entry.length();
        CHECK(entry.readHeader32(stream.reader()) == 0);
    }
}

TEST_CASE("truncated 32-bit message log headers are rejected")
{
    Stream stream;
    LogMessageEnv entry;

    SUBCASE("32-bit time_t")
    {
        stream.putEntry<uint32_t>(1, "");
        stream.bytes.resize(19);
    }

    SUBCASE("64-bit time_t")
    {
        stream.putEntry<uint64_t>(1, "");
        stream.bytes.resize(23);
    }

    CHECK(entry.readHeader32(stream.reader()) == 0);
}
