#pragma once

// Test-only FatFs boundary for compiling the production storage wrapper on a host.
#include <cstdint>

using BYTE = uint8_t;
using UINT = unsigned int;
using DWORD = uint32_t;
using FSIZE_t = uint32_t;

enum FRESULT { FR_OK, FR_DISK_ERR, FR_INT_ERR, FR_INVALID_OBJECT, FR_TIMEOUT, FR_EXIST };

struct FIL {
    FSIZE_t position;
    FSIZE_t length;
};
struct FATFS {
    uint32_t csize;
    uint32_t n_fatent;
    uint8_t fs_type;
};
struct FILINFO {
    char fname[256];
    BYTE fattrib;
};
struct FF_DIR {
};

#define FF_MAX_SS 512
#define FF_MIN_SS 512
#define FS_EXFAT 4
#define FS_FAT32 3
#define FA_READ 0x01
#define FA_WRITE 0x02
#define FA_CREATE_ALWAYS 0x08
#define FA_OPEN_APPEND 0x30
#define AM_DIR 0x10

inline FSIZE_t f_tell(const FIL *file)
{
    return file->position;
}
inline FSIZE_t f_size(const FIL *file)
{
    return file->length;
}

FRESULT f_open(FIL *, const char *, BYTE);
FRESULT f_read(FIL *, void *, UINT, UINT *);
FRESULT f_write(FIL *, const void *, UINT, UINT *);
FRESULT f_lseek(FIL *, FSIZE_t);
FRESULT f_sync(FIL *);
FRESULT f_close(FIL *);
FRESULT f_getfree(const char *, DWORD *, FATFS **);
FRESULT f_stat(const char *, FILINFO *);
FRESULT f_mkdir(const char *);
FRESULT f_unlink(const char *);
FRESULT f_opendir(FF_DIR *, const char *);
FRESULT f_readdir(FF_DIR *, FILINFO *);
FRESULT f_closedir(FF_DIR *);
