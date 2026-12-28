#include "storage/KeyBackup.h"
#include "storage/RemoteStorage.h"
#include <doctest/doctest.h>
#include <string>

namespace
{
class WriteOnlyRemoteFS : public IRemoteFS
{
  public:
    bool writeChunk(const char *path, uint32_t offset, const uint8_t *buf, uint32_t len, bool create) override
    {
        writeCalls++;
        lastPath = path;
        if (writesBeforeFailure == 0)
            return false;
        if (writesBeforeFailure > 0)
            writesBeforeFailure--;
        if (create)
            data.clear();
        if (offset != data.size())
            return false;
        data.append(reinterpret_cast<const char *>(buf), len);
        return true;
    }

    bool readChunk(const char *, uint32_t, uint8_t *, uint32_t, uint32_t *, uint32_t *) override { return false; }
    bool remove(const char *) override
    {
        removeCalls++;
        return false;
    }
    bool listDir(const char *, std::set<std::string> &) override { return false; }
    bool sdInfo(RemoteSdInfo &) override { return false; }
    bool sdEject(void) override { return false; }
    bool sdMount(void) override { return false; }
    bool sdFormat(void) override { return false; }

    std::string data;
    std::string lastPath;
    int writesBeforeFailure = -1;
    int writeCalls = 0;
    int removeCalls = 0;
};

struct Fixture {
    Fixture() { RemoteStorage::setBackend(&remote); }
    ~Fixture() { RemoteStorage::setBackend(previous); }
    WriteOnlyRemoteFS remote;
    RemoteStorage storage;
    IRemoteFS *previous = RemoteStorage::backend();
};
} // namespace

TEST_CASE("RemoteStorage distinguishes acknowledged writes from unsupported synchronization")
{
    Fixture fixture;
    const std::string data(9000, 'z');
    auto file = fixture.storage.open("/data", OpenMode::Write);
    REQUIRE(file);
    REQUIRE(file->write(data.data(), data.size()) == (int32_t)data.size());
    CHECK(fixture.remote.data == data);
    CHECK(file->sync() == IFile::SyncResult::Unsupported);
    REQUIRE(file->print("!"));
    CHECK(fixture.remote.data == data + "!");
    CHECK(file->sync() == IFile::SyncResult::Unsupported);
}

TEST_CASE("RemoteStorage unsupported synchronization does not certify a failed write")
{
    Fixture fixture;
    const std::string data(9000, 'z');
    auto file = fixture.storage.open("/data", OpenMode::Write);
    REQUIRE(file);
    int32_t expectedWrite = -1;
    size_t expectedSize = 0;
    SUBCASE("first chunk fails")
    {
        fixture.remote.writesBeforeFailure = 0;
    }
    SUBCASE("later chunk fails")
    {
        fixture.remote.writesBeforeFailure = 1;
        expectedWrite = 4096;
        expectedSize = 4096;
    }
    CHECK(file->write(data.data(), data.size()) == expectedWrite);
    CHECK(fixture.remote.data == data.substr(0, expectedSize));
    CHECK(file->sync() == IFile::SyncResult::Unsupported);
}

TEST_CASE("KeyBackup preserves complete RemoteStorage writes without checked synchronization")
{
    Fixture fixture;
    fixture.remote.data = "previous backup";

    CHECK(KeyBackup::save(fixture.storage, "test-device", "AQID", "BAUG"));

    CHECK(fixture.remote.data == "config:\n  security:\n      privateKey: base64:AQID\n      publicKey: base64:BAUG\n");
    CHECK(fixture.remote.lastPath == "/keys/test-device.yml");
    CHECK(fixture.remote.writeCalls == 1);
    CHECK(fixture.remote.removeCalls == 0);
}

TEST_CASE("KeyBackup rejects an unacknowledged first RemoteStorage chunk")
{
    Fixture fixture;
    fixture.remote.writesBeforeFailure = 0;

    CHECK_FALSE(KeyBackup::save(fixture.storage, "test-device", "AQID", "BAUG"));

    CHECK(fixture.remote.data.empty());
    CHECK(fixture.remote.lastPath == "/keys/test-device.yml");
    CHECK(fixture.remote.writeCalls == 1);
    CHECK(fixture.remote.removeCalls == 0);
}

TEST_CASE("KeyBackup rejects a partial RemoteStorage write without deleting its accepted bytes")
{
    Fixture fixture;
    fixture.remote.writesBeforeFailure = 1;
    // Oversized synthetic input exercises a later transport chunk failure; it is not a real key.
    const std::string syntheticKey(8192, 'A');

    CHECK_FALSE(KeyBackup::save(fixture.storage, "test-device", syntheticKey, "BAUG"));

    REQUIRE(fixture.remote.data.size() == 4096);
    constexpr char prefix[] = "config:\n  security:\n      privateKey: base64:";
    CHECK(fixture.remote.data.compare(0, sizeof(prefix) - 1, prefix) == 0);
    CHECK(fixture.remote.data.find_first_not_of('A', sizeof(prefix) - 1) == std::string::npos);
    CHECK(fixture.remote.lastPath == "/keys/test-device.yml");
    CHECK(fixture.remote.writeCalls == 2);
    CHECK(fixture.remote.removeCalls == 0);
}
