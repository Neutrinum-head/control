#pragma once
#include <cstdint>
#include <cstddef>
using TCHAR=uint16_t;using FSIZE_t=uint64_t;using UINT=unsigned;using BYTE=uint8_t;
enum FRESULT {FR_OK,FR_DISK_ERR};
struct FIL{FSIZE_t size=0,pos=0;};struct DIR{unsigned i=0;};struct FILINFO{BYTE fattrib=0;TCHAR fname[256]{};};
#define FA_READ 1
#define AM_DIR 16
#define f_size(p) ((p)->size)
#define f_tell(p) ((p)->pos)
FRESULT f_opendir(DIR*,const TCHAR*);FRESULT f_readdir(DIR*,FILINFO*);FRESULT f_closedir(DIR*);FRESULT f_open(FIL*,const TCHAR*,BYTE);FRESULT f_close(FIL*);FRESULT f_lseek(FIL*,FSIZE_t);FRESULT f_read(FIL*,void*,UINT,UINT*);
