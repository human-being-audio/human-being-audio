// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_library.h"

#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <pluginterfaces/vst/ivstmessage.h>
#include <studio/Product.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace {
using namespace Steinberg;
using namespace Steinberg::Vst;

void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "VST3 host: %s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

template <typename T> T symbol(const hba::test::Library& library, const char* name) {
    auto* address = library.symbol(name);
    if (address == nullptr) {
        std::fprintf(stderr, "VST3 host: missing entry point %s\n", name);
        std::exit(EXIT_FAILURE);
    }
    return reinterpret_cast<T>(address);
}

void checkPrograms(IEditController& controller) {
    int programs = 0;
    int automatable = 0;
    int bypass = 0;
    for (int32 i = 0; i < controller.getParameterCount(); ++i) {
        ParameterInfo info{};
        require(controller.getParameterInfo(i, info) == kResultOk, "cannot read a parameter from the edit controller");
        const bool automated = (info.flags & ParameterInfo::kCanAutomate) != 0;
        if (automated) {
            ++automatable;
            if ((info.flags & ParameterInfo::kIsBypass) != 0)
                ++bypass;
        }
        if ((info.flags & ParameterInfo::kIsProgramChange) != 0) {
            ++programs;
            require(!automated,
                    "Program is automatable. Restore the JUCE ProgramChangeParameter patch in cmake/patches/juce.");
        }
    }
    std::printf("%d Program parameters, %d automatable parameters including %d bypass\n", programs, automatable,
                bypass);
    require(controller.getParameterCount() > 0, "the controller returned no parameters");
    require(hba::product::programs.size() <= 1 || programs == 1, "expose one Program parameter for the factory bank");
    require(bypass <= 1 && automatable - bypass <= 64,
            "Keep the parameter table within 64 automatable controls plus the VST3 bypass.");
}

void probe(IPluginFactory& factory) {
    PClassInfo info{};
    bool found = false;
    for (int32 i = 0; i < factory.countClasses(); ++i) {
        if (factory.getClassInfo(i, &info) == kResultOk && std::strcmp(info.category, kVstAudioEffectClass) == 0) {
            found = true;
            break;
        }
    }
    require(found, "no audio component in the VST3 factory");
    IComponent* component = nullptr;
    require(factory.createInstance(info.cid, IComponent_iid, reinterpret_cast<void**>(&component)) == kResultOk &&
                component,
            "cannot create the audio component");
    require(component->initialize(nullptr) == kResultOk, "cannot initialize the audio component");
    TUID id{};
    require(component->getControllerClassId(id) == kResultOk, "no edit controller class");
    IEditController* controller = nullptr;
    require(factory.createInstance(id, IEditController_iid, reinterpret_cast<void**>(&controller)) == kResultOk &&
                controller,
            "cannot create the edit controller");
    require(controller->initialize(nullptr) == kResultOk, "cannot initialize the edit controller");
    Vst::IConnectionPoint* processorPort = nullptr;
    Vst::IConnectionPoint* editorPort = nullptr;
    component->queryInterface(IConnectionPoint_iid, reinterpret_cast<void**>(&processorPort));
    controller->queryInterface(IConnectionPoint_iid, reinterpret_cast<void**>(&editorPort));
    require(processorPort && editorPort, "missing JUCE connection points");
    require(processorPort->connect(editorPort) == kResultOk && editorPort->connect(processorPort) == kResultOk,
            "cannot connect the controller to its processor");
    checkPrograms(*controller);
    processorPort->disconnect(editorPort);
    editorPort->disconnect(processorPort);
    processorPort->release();
    editorPort->release();
    controller->terminate();
    component->terminate();
    controller->release();
    component->release();
}
} // namespace

int main(int argc, char** argv) {
    require(argc >= 2, "pass the VST3 binary");
    hba::test::Library library(argv[1]);
    require(library.handle != nullptr, "cannot open the VST3 binary");
#if defined(__APPLE__)
    require(argc == 3, "pass the VST3 bundle directory");
    auto url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(argv[2]),
                                                       static_cast<CFIndex>(std::strlen(argv[2])), true);
    require(url, "invalid VST3 bundle path");
    auto bundle = CFBundleCreate(nullptr, url);
    CFRelease(url);
    require(bundle && symbol<bool (*)(CFBundleRef)>(library, "bundleEntry")(bundle), "bundleEntry failed");
    CFRelease(bundle);
    const char* exitName = "bundleExit";
#elif defined(_WIN32)
    require(symbol<bool (*)()>(library, "InitDll")(), "InitDll failed");
    const char* exitName = "ExitDll";
#else
    require(symbol<bool (*)(void*)>(library, "ModuleEntry")(library.handle), "ModuleEntry failed");
    const char* exitName = "ModuleExit";
#endif
    auto* factory = symbol<Steinberg::IPluginFactory* (*)()>(library, "GetPluginFactory")();
    require(factory, "no plug-in factory");
    probe(*factory);
    factory->release();
    require(symbol<bool (*)()>(library, exitName)(), "module shutdown failed");
}
