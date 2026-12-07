// SPDX-License-Identifier: GPL-3.0-or-later
// The system's trash as hba/host/preset_files.h's TrashFile: the Trash on macOS, the Recycle Bin on Windows, and on
// Linux the desktop's trash through GIO (juce::File::moveToTrash). A file is never deleted outright: where there is
// no trash to take it (no GIO, or a Windows drive without a Recycle Bin), it stays where it is and this says why.
#pragma once

#include <filesystem>
#include <string>

namespace hba::host {

// False, with the reason in `reason`, when the file is still where it was.
bool moveToSystemTrash(const std::filesystem::path& file, std::string& reason);

} // namespace hba::host
