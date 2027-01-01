// Additional FatFs declarations for the unchanged F4.3 syntax mock only.
#pragma once
#include "ff.h"
#define FA_WRITE 2
#define FA_OPEN_ALWAYS 16
#define FR_NO_PATH 101
FRESULT f_write(FIL*,const void*,UINT,UINT*);
FRESULT f_sync(FIL*);
FRESULT f_mkdir(const TCHAR*);
