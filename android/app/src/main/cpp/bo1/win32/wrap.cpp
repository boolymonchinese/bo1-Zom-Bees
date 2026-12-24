// The engine calls fopen/remove/rename directly with Windows paths (and so do the zlib/jpeg copies inside it). The
// engine library is linked with -Wl,--wrap=fopen,--wrap=remove,--wrap=rename, which sends those calls here without
// touching the sources. Nothing in bo1/win32 may call these three itself (it uses open, unlink and renameat).
#include <bo1_crt.h>

#include "paths.h"

extern "C" FILE* __wrap_fopen(const char* path, const char* mode) { return bo1_fopen(path, mode); }
extern "C" int __wrap_remove(const char* path) { return bo1::win32::RemoveFile(path) ? 0 : -1; }
extern "C" int __wrap_rename(const char* from, const char* to) { return bo1::win32::RenamePath(from, to) ? 0 : -1; }
