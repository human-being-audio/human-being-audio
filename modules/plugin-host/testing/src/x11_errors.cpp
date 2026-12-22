// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/desktop_test.h>

#include <X11/Xlib.h>
#include <X11/Xproto.h>
#include <dlfcn.h>

#include <cstdlib>

namespace {

XErrorHandler previous = nullptr;

int ignoreClosedWindow(Display* display, XErrorEvent* error) {
    if (error->error_code == BadWindow && error->request_code == X_QueryTree)
        return 0;
    return previous(display, error);
}

// Loaded as JUCE loads it, for a product that links no X11 of its own.
XErrorHandler setErrorHandler(XErrorHandler handler) {
    static const auto set =
        reinterpret_cast<decltype(&XSetErrorHandler)>(dlsym(dlopen("libX11.so.6", RTLD_LAZY), "XSetErrorHandler"));
    if (set == nullptr)
        std::abort();
    return set(handler);
}

} // namespace

namespace hba::host {

IgnoreClosedWindows::IgnoreClosedWindows() { previous = setErrorHandler(ignoreClosedWindow); }
IgnoreClosedWindows::~IgnoreClosedWindows() { setErrorHandler(previous); }

} // namespace hba::host
