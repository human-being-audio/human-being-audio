// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/preset_save.h>
#include <hba/host/system_trash.h>

#include <juce_core/juce_core.h>

#if JUCE_WINDOWS
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#endif

namespace hba::host {

#if JUCE_WINDOWS
namespace {
// The trash runs on the library's worker thread. JUCE's own shell calls off the message thread (its file chooser's
// and message box's threads) run in a single-threaded COM apartment; so does this.
class ComApartment {
  public:
    ComApartment() : entered_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {}
    ~ComApartment() {
        if (entered_)
            CoUninitialize();
    }
    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

  private:
    bool entered_;
};

// The shell's delete with undo (juce::File::moveToTrash) deletes outright, and reports success, on a drive with no
// Recycle Bin (a network share, many removable drives).
bool hasRecycleBin(const std::filesystem::path& file) {
    std::wstring volume(MAX_PATH + 1, L'\0');
    if (!GetVolumePathNameW(file.c_str(), volume.data(), static_cast<DWORD>(volume.size())))
        return false;
    SHQUERYRBINFO info{};
    info.cbSize = sizeof(info);
    return SUCCEEDED(SHQueryRecycleBinW(volume.c_str(), &info));
}
} // namespace
#endif

bool moveToSystemTrash(const std::filesystem::path& file, std::string& reason) {
#if JUCE_WINDOWS
    const ComApartment apartment;
    if (!hasRecycleBin(file)) {
        reason = "Its drive has no Recycle Bin, so it is still in its folder.";
        return false;
    }
#endif
    const juce::File target(juce::String::fromUTF8(pathText(file).c_str()));
    if (target.moveToTrash() && !target.existsAsFile())
        return true;
    reason = "The system's trash didn't take it, so it is still in its folder.";
    return false;
}

} // namespace hba::host
