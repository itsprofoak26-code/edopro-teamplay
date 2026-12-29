// Lets the engine tests, which load ocgcore.dll at run time, build on a Mac
#ifndef TEAMPLAY_COMPAT_WINDOWS_H
#define TEAMPLAY_COMPAT_WINDOWS_H
#include <dlfcn.h>
using HMODULE = void*;
inline HMODULE LoadLibraryA(const char* path) { return dlopen(path, RTLD_NOW); }
inline void* GetProcAddress(HMODULE lib, const char* name) { return dlsym(lib, name); }
#endif
