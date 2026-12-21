// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace hba::test {
struct Library {
#if defined(_WIN32)
    HMODULE handle = nullptr;
    explicit Library(const char* path) : handle(LoadLibraryA(path)) {}
    ~Library() {
        if (handle != nullptr)
            FreeLibrary(handle);
    }
    void* symbol(const char* name) const { return reinterpret_cast<void*>(GetProcAddress(handle, name)); }
#else
    void* handle = nullptr;
    explicit Library(const char* path) : handle(dlopen(path, RTLD_LOCAL | RTLD_NOW)) {}
    ~Library() {
        if (handle != nullptr)
            dlclose(handle);
    }
    void* symbol(const char* name) const { return dlsym(handle, name); }
#endif
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
};
} // namespace hba::test
