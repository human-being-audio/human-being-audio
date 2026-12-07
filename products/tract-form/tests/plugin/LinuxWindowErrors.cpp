// Under a window manager X answers BadWindow when a window's frame goes between two of JUCE's requests (X_QueryTree
// as the import test's message closed, 2026-12-07), and Xlib's own handler ends the process on any error. A host
// installs its handler and JUCE installs one only in a standalone app, so this test executable had neither.
#include <catch2/catch_test_run_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>
#include <dlfcn.h>

namespace {

class IgnoreXErrors final : public Catch::EventListenerBase {
  public:
    using Catch::EventListenerBase::EventListenerBase;

    void testRunStarting(const Catch::TestRunInfo&) override {
        using Handler = int (*)(void*, void*);
        using SetHandler = Handler (*)(Handler);
        // The library JUCE loads by the same name; it stays loaded for the life of the process.
        if (void* const xlib = dlopen("libX11.so.6", RTLD_NOW))
            if (void* const set = dlsym(xlib, "XSetErrorHandler"))
                reinterpret_cast<SetHandler>(set)([](void*, void*) { return 0; });
    }
};

} // namespace

CATCH_REGISTER_LISTENER(IgnoreXErrors)
