// Compile the real FatFsStorage.cpp, injecting only its filesystem boundary.
// Retain the first sync failure even when the backend would report success on retry.
#include "ff.h"
#include "storage/FatFsStorage.h"
#include "util/ISpiLock.h"
#include <algorithm>
#include <doctest/doctest.h>
#include <memory>
#include <set>

namespace
{
class CountingSpiLock : public ISpiLock
{
  public:
    void lock(void) override { depth++; }
    bool lock(uint32_t) override
    {
        lock();
        return true;
    }
    void unlock(void) override { depth--; }
    int depth = 0;
};

CountingSpiLock spi;
std::set<FIL *> liveFiles;
FRESULT nextSyncResult = FR_OK;
int syncCalls = 0;
int closeCalls = 0;

class TestBus : public ISdBus
{
  public:
    IStorage::Status mount(bool) override { return IStorage::Status::Ok; }
    void unmount(void) override {}
    uint8_t drive(void) const override { return 0; }
    StorageInfo::CardType cardType(void) override { return StorageInfo::eSDHC; }
    fs::FS *arduinoFS(void) override { return nullptr; }
};

struct Fixture {
    Fixture()
    {
        REQUIRE(liveFiles.empty());
        REQUIRE(spi.depth == 0);
        nextSyncResult = FR_OK;
        syncCalls = closeCalls = 0;
        ISpiLock::install(&spi);
        REQUIRE(storage.mount() == IStorage::Status::Ok);
    }
    ~Fixture()
    {
        CHECK(liveFiles.empty());
        CHECK(spi.depth == 0);
    }
    FatFsStorage storage{std::make_unique<TestBus>()};
};
} // namespace

FRESULT f_open(FIL *file, const char *, BYTE)
{
    *file = {};
    liveFiles.insert(file);
    return FR_OK;
}
FRESULT f_read(FIL *, void *, UINT, UINT *read)
{
    *read = 0;
    return FR_OK;
}
FRESULT f_write(FIL *file, const void *, UINT len, UINT *written)
{
    REQUIRE(liveFiles.count(file) == 1);
    *written = len;
    file->position += len;
    file->length = std::max(file->length, file->position);
    return FR_OK;
}
FRESULT f_lseek(FIL *file, FSIZE_t pos)
{
    file->position = pos;
    return FR_OK;
}
FRESULT f_sync(FIL *file)
{
    CHECK(spi.depth > 0);
    REQUIRE(liveFiles.count(file) == 1);
    syncCalls++;
    FRESULT result = nextSyncResult;
    nextSyncResult = FR_OK;
    return result;
}
FRESULT f_close(FIL *file)
{
    CHECK(spi.depth > 0);
    REQUIRE(liveFiles.erase(file) == 1);
    closeCalls++;
    return FR_OK;
}
FRESULT f_getfree(const char *, DWORD *, FATFS **)
{
    return FR_DISK_ERR;
}
FRESULT f_stat(const char *, FILINFO *)
{
    return FR_DISK_ERR;
}
FRESULT f_mkdir(const char *)
{
    return FR_OK;
}
FRESULT f_unlink(const char *)
{
    return FR_OK;
}
FRESULT f_opendir(FF_DIR *, const char *)
{
    return FR_DISK_ERR;
}
FRESULT f_readdir(FF_DIR *, FILINFO *)
{
    return FR_DISK_ERR;
}
FRESULT f_closedir(FF_DIR *)
{
    return FR_OK;
}

TEST_CASE("FatFsStorage sync keeps a valid file open")
{
    Fixture fixture;
    auto file = fixture.storage.open("/data", OpenMode::Write);
    REQUIRE(file);
    REQUIRE(file->write("first", 5) == 5);
    REQUIRE(file->sync() == IFile::SyncResult::Synced);
    CHECK(syncCalls == 1);
    CHECK(closeCalls == 0);
    REQUIRE(file->write("second", 6) == 6);
    CHECK(file->sync() == IFile::SyncResult::Synced);
    CHECK(syncCalls == 2);
    CHECK(file->size() == 11);
    CHECK(closeCalls == 0);
}

TEST_CASE("FatFsStorage retains sync errors until the handle is destroyed")
{
    Fixture fixture;
    auto file = fixture.storage.open("/data", OpenMode::Write);
    REQUIRE(file);
    REQUIRE(file->write("data", 4) == 4);
    SUBCASE("disk error")
    {
        nextSyncResult = FR_DISK_ERR;
    }
    SUBCASE("internal error")
    {
        nextSyncResult = FR_INT_ERR;
    }
    SUBCASE("invalid object")
    {
        nextSyncResult = FR_INVALID_OBJECT;
    }
    SUBCASE("timeout")
    {
        nextSyncResult = FR_TIMEOUT;
    }
    CHECK(file->sync() == IFile::SyncResult::Failed);
    REQUIRE(syncCalls == 1);
    CHECK(file->sync() == IFile::SyncResult::Failed);
    CHECK(syncCalls == 1);
    REQUIRE(file->write("new", 3) == 3);
    CHECK(file->sync() == IFile::SyncResult::Failed);
    CHECK(syncCalls == 1);
    file.reset();
    CHECK(closeCalls == 1);

    auto replacement = fixture.storage.open("/data", OpenMode::Write);
    REQUIRE(replacement);
    REQUIRE(replacement->write("replacement", 11) == 11);
    CHECK(replacement->sync() == IFile::SyncResult::Synced);
    CHECK(syncCalls == 2);
}

TEST_CASE("FatFsStorage sync rejects handles invalidated by volume lifecycle")
{
    Fixture fixture;
    auto oldFile = fixture.storage.open("/data", OpenMode::Write);
    REQUIRE(oldFile);
    REQUIRE(oldFile->write("data", 4) == 4);
    REQUIRE(oldFile->sync() == IFile::SyncResult::Synced);
    SUBCASE("remount")
    {
        REQUIRE(fixture.storage.mount() == IStorage::Status::Ok);
    }
    SUBCASE("eject")
    {
        REQUIRE(fixture.storage.eject());
    }
    SUBCASE("format")
    {
        REQUIRE(fixture.storage.format());
    }
    CHECK(oldFile->sync() == IFile::SyncResult::Failed);
    CHECK(syncCalls == 1);
    CHECK(closeCalls == 1);
    oldFile.reset();
    CHECK(closeCalls == 1);
    REQUIRE(fixture.storage.mount() == IStorage::Status::Ok);
    auto newFile = fixture.storage.open("/data", OpenMode::Write);
    REQUIRE(newFile);
    REQUIRE(newFile->write("new", 3) == 3);
    CHECK(newFile->sync() == IFile::SyncResult::Synced);
    CHECK(syncCalls == 2);
}
