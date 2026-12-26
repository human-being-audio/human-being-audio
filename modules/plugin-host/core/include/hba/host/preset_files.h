// SPDX-License-Identifier: GPL-3.0-or-later
// The player's own presets as files, the same in every product: their folder and its sub-folders read as
// categories, and a preset can be renamed, imported, exported or moved to the trash. Nothing the player made is
// overwritten: a clash asks (hba/host/preset_save.h's conversation), and a preset that is replaced goes to the
// trash. No JUCE here (the trash is handed in), so the modules' tests run every path; hba/host/preset_library.h
// puts it on screen.
#pragma once

#include <hba/core/preset_json.h>
#include <hba/host/preset_save.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace hba::host {

// The category of the presets in the folder itself. Each sub-folder is a category named after it, and holds the
// presets in the folders below it too.
inline constexpr std::string_view kUserPresetCategory = "User";

struct UserPresetFile {
    std::filesystem::path file;
    std::string category;
};

// Moves a file to the system's trash; false, with the system's words in `reason`, when it could not.
using TrashFile = std::function<bool(const std::filesystem::path& file, std::string& reason)>;

enum class PresetFileStatus { done, missing, ambiguous, unreadable, tooLarge, notPreset, newer, failed };

struct PresetFileResult {
    PresetFileStatus status = PresetFileStatus::failed;
    std::string name;           // the preset's name, when it is known
    std::filesystem::path file; // the file acted on
    std::string reason;         // the system's own words, when it gave any

    [[nodiscard]] bool ok() const noexcept { return status == PresetFileStatus::done; }
    explicit operator bool() const noexcept { return ok(); }
};

namespace detail {
inline std::string folded(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return out;
}

// A leading dot hides a file, and marks a save still being written (preset_save.h).
inline bool hidden(const std::filesystem::path& path) {
    const auto name = pathText(path.filename());
    return name.empty() || name.front() == '.';
}

inline bool presetFileName(const std::filesystem::path& path) {
    return !hidden(path) && folded(pathText(path.extension())) == ".json";
}

// Folders below a category's own are read this deep, which no real collection reaches.
inline constexpr int kMaxFolderDepth = 8;

inline void collectPresetFiles(const std::filesystem::path& folder, const std::string& category,
                               std::vector<UserPresetFile>& out) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    for (const fs::recursive_directory_iterator end; !ec && it != end; it.increment(ec)) {
        std::error_code probe;
        if (hidden(it->path())) {
            if (it->is_directory(probe))
                it.disable_recursion_pending();
            continue;
        }
        // A link to a folder is not followed (it could lead back up); a link to a file is read.
        if (it->is_directory(probe)) {
            if (it.depth() >= kMaxFolderDepth)
                it.disable_recursion_pending();
            continue;
        }
        if (presetFileName(it->path()) && it->is_regular_file(probe))
            out.push_back({it->path(), category});
    }
}

inline std::optional<std::string> readFileText(const std::filesystem::path& file, PresetFileResult& result) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        result.status = PresetFileStatus::missing;
        return std::nullopt;
    }
    const auto size = fs::file_size(file, ec);
    if (ec) {
        result.status = PresetFileStatus::unreadable;
        result.reason = ec.message();
        return std::nullopt;
    }
    if (size > kMaxPresetBytes) {
        result.status = PresetFileStatus::tooLarge;
        return std::nullopt;
    }
    errno = 0;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        result.status = PresetFileStatus::unreadable;
        result.reason = errnoReason(errno);
        return std::nullopt;
    }
    std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (in.bad()) {
        result.status = PresetFileStatus::unreadable;
        result.reason = errnoReason(errno);
        return std::nullopt;
    }
    return text;
}

inline hba::core::Json parseObject(std::string_view text) {
    auto root = hba::core::Json::parse(text, nullptr, false);
    return root.is_object() ? root : hba::core::Json{};
}
} // namespace detail

// The name a file or folder is listed under. A disk can hold one that is not UTF-8, which the favourites' JSON cannot:
// it is listed as that JSON writes it, so its star is found again.
inline std::string listedText(const std::filesystem::path& name) {
    using hba::core::Json;
    return Json::parse(Json(pathText(name)).dump(-1, ' ', false, Json::error_handler_t::replace)).get<std::string>();
}

// Every preset file in the player's folder: the folder's own under `topCategory`, then each sub-folder's (and the
// folders below it) under its name, by name; within a category by file name. Hidden files and folders are left out,
// as are links to folders below a category's own.
inline std::vector<UserPresetFile> listUserPresetFiles(const std::filesystem::path& folder,
                                                       std::string_view topCategory = kUserPresetCategory) {
    namespace fs = std::filesystem;
    std::vector<UserPresetFile> top;
    std::vector<std::pair<std::string, fs::path>> categories;
    std::error_code ec;
    if (!fs::is_directory(folder, ec))
        return top;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        if (detail::hidden(it->path()))
            continue;
        std::error_code probe;
        if (it->is_directory(probe))
            categories.emplace_back(listedText(it->path().filename()), it->path());
        else if (detail::presetFileName(it->path()) && it->is_regular_file(probe))
            top.push_back({it->path(), std::string(topCategory)});
    }
    const auto byFileName = [](const UserPresetFile& a, const UserPresetFile& b) {
        return detail::folded(pathText(a.file.filename())) < detail::folded(pathText(b.file.filename()));
    };
    std::sort(top.begin(), top.end(), byFileName);
    std::sort(categories.begin(), categories.end(),
              [](const auto& a, const auto& b) { return detail::folded(a.first) < detail::folded(b.first); });
    for (const auto& [name, path] : categories) {
        std::vector<UserPresetFile> files;
        detail::collectPresetFiles(path, name, files);
        std::sort(files.begin(), files.end(), byFileName);
        top.insert(top.end(), std::make_move_iterator(files.begin()), std::make_move_iterator(files.end()));
    }
    return top;
}

// The name a preset file carries, or the file's own name when it carries none: what every product lists it as.
inline std::string presetNameIn(std::string_view text, const std::filesystem::path& file) {
    const auto root = detail::parseObject(text);
    auto name = hba::core::jsonStringOr(root, "name");
    return name.empty() ? listedText(file.stem()) : name;
}

// `text` with its name set to `name`, everything else as it was and in its order; unchanged when it already
// carries that name.
inline std::string withPresetName(std::string_view text, std::string_view name) {
    auto root = detail::parseObject(text);
    if (root.is_null() || hba::core::jsonStringOr(root, "name") == name)
        return std::string(text);
    root["name"] = std::string(name);
    return root.dump(2, ' ', false, hba::core::Json::error_handler_t::replace) + "\n";
}

// The version a preset says it was written in: its "version" or "schemaVersion", or a numeric "format"; 0 when it
// says none.
inline int presetVersionIn(const hba::core::Json& root) {
    for (const char* key : {"version", "schemaVersion", "format"}) {
        const auto it = root.find(key);
        if (it != root.end() && it->is_number_integer())
            return it->get<int>();
    }
    return 0;
}

// The player's preset listed as `name` in `category`: the first of `folders` (in the order the product reads them)
// that holds it, as the product's own listing does. `ambiguous` when that folder holds two by that name, so neither
// is touched.
inline PresetFileResult findUserPresetFile(const std::vector<std::filesystem::path>& folders, std::string_view category,
                                           std::string_view name, std::string_view topCategory = kUserPresetCategory) {
    PresetFileResult result;
    result.status = PresetFileStatus::missing;
    result.name = std::string(name);
    for (const auto& folder : folders) {
        int found = 0;
        for (const auto& item : listUserPresetFiles(folder, topCategory)) {
            if (item.category != category)
                continue;
            PresetFileResult read;
            const auto text = detail::readFileText(item.file, read);
            if (text && presetNameIn(*text, item.file) == name) {
                ++found;
                result.file = item.file;
            }
        }
        if (found > 0) {
            result.status = found == 1 ? PresetFileStatus::done : PresetFileStatus::ambiguous;
            return result;
        }
    }
    return result;
}

// Whether the product can play a preset file's text: the reader its scan of the player's folder lists them with
// (HostPrograms::Bank::reads). A file it refuses is never imported, as the scan would leave it out unseen.
using PresetReader = std::function<bool(std::string_view text)>;

// A file the player picked to import, read and checked: a JSON object, at most kMaxPresetBytes, not written by a
// newer version than `newestVersion` (the newest this build's factory bank carries; 0 when the product's presets
// carry none), and one the product's `reads` takes.
struct PresetImport {
    PresetFileResult result;
    std::string text;
};

inline PresetImport readPresetImport(const std::filesystem::path& source, int newestVersion,
                                     const PresetReader& reads) {
    PresetImport out;
    out.result.file = source;
    auto text = detail::readFileText(source, out.result);
    if (!text)
        return out;
    const auto root = detail::parseObject(*text);
    if (root.is_null()) {
        out.result.status = PresetFileStatus::notPreset;
        return out;
    }
    out.result.name = trimPresetName(presetNameIn(*text, source));
    if (newestVersion > 0 && presetVersionIn(root) > newestVersion) {
        out.result.status = PresetFileStatus::newer;
        return out;
    }
    if (!reads || !reads(*text)) {
        out.result.status = PresetFileStatus::notPreset;
        return out;
    }
    out.result.status = PresetFileStatus::done;
    out.text = std::move(*text);
    return out;
}

namespace detail {
// Makes room for a preset at `target` by moving the one there to the trash.
inline bool trashForReplace(const std::filesystem::path& target, const TrashFile& trash, PresetSaveResult& result) {
    std::string reason;
    if (trash && trash(target, reason))
        return true;
    result.status = PresetSaveStatus::writeFailed;
    result.file = target;
    result.reason = "The preset it would replace couldn't be moved to the trash." +
                    (reason.empty() ? std::string{} : "\n" + reason);
    return false;
}
} // namespace detail

// Writes an imported preset's `text` into `folder` under `name` (its "name" set to it). A clash is `exists` unless
// `replace` is set, and replacing moves the preset already there to the trash first. Text the product's `reads`
// refuses is never written, and sends nothing to the trash.
inline PresetSaveResult importUserPreset(const std::filesystem::path& folder, std::string_view text,
                                         std::string_view name, bool replace, const TrashFile& trash,
                                         const PresetReader& reads) {
    namespace fs = std::filesystem;
    PresetSaveResult result;
    result.name = trimPresetName(name);
    const auto stem = presetFileStem(result.name);
    if (result.name.empty() || stem.empty())
        return writeUserPreset(folder, result.name, {}, false); // the same refusal a save gives
    const auto named = withPresetName(text, result.name);
    if (detail::parseObject(text).is_null() || !reads || !reads(named)) {
        result.status = PresetSaveStatus::writeFailed;
        result.file = folder;
        result.reason = "What was read is not a preset this plug-in can open.";
        return result;
    }
    if (replace) {
        const auto target = folder / utf8Path(stem + ".json");
        std::error_code ec;
        if (fs::exists(fs::symlink_status(target, ec)) && !detail::trashForReplace(target, trash, result))
            return result;
    }
    return writeUserPreset(folder, result.name, named, false);
}

// Renames the player's preset `file` to `name` in its own folder: its "name" is rewritten, it is saved under the
// new name and the old file goes. Another preset by that name is `exists` unless `replace` is set, and replacing
// moves that one to the trash first. A name that only changes the file's case or spacing renames it in place.
inline PresetSaveResult renameUserPreset(const std::filesystem::path& file, std::string_view name, bool replace,
                                         const TrashFile& trash) {
    namespace fs = std::filesystem;
    PresetSaveResult result;
    result.name = trimPresetName(name);
    const auto stem = presetFileStem(result.name);
    if (result.name.empty() || stem.empty())
        return writeUserPreset(file.parent_path(), result.name, {}, false); // the same refusal a save gives
    PresetFileResult read;
    const auto text = detail::readFileText(file, read);
    if (!text) {
        result.status =
            read.status == PresetFileStatus::missing ? PresetSaveStatus::missing : PresetSaveStatus::writeFailed;
        result.file = file;
        result.reason = read.status == PresetFileStatus::tooLarge ? "It is too large to be a preset." : read.reason;
        return result;
    }
    const auto folder = file.parent_path();
    const auto target = folder / utf8Path(stem + ".json");
    std::error_code ec;
    const bool itself = fs::equivalent(file, target, ec);
    if (!itself && fs::exists(fs::symlink_status(target, ec))) {
        if (!replace) {
            result.status = PresetSaveStatus::exists;
            result.file = target;
            detail::observeClash(result);
            return result;
        }
        if (!detail::trashForReplace(target, trash, result))
            return result;
    }
    result = writeUserPreset(folder, result.name, withPresetName(*text, result.name), itself);
    if (result.ok() && !itself) {
        std::error_code ignored;
        fs::remove(file, ignored); // its text is in the new file now
    }
    return result;
}

// Copies the player's preset to `destination`, a file they chose (the system's save dialog has asked before
// replacing one), through a temporary file so a failed copy leaves what was there.
// `replace` is off when no one was asked about the file there (the dialog's name was given an extension after).
inline PresetFileResult exportPresetFile(const std::filesystem::path& source, const std::filesystem::path& destination,
                                         bool replace = true) {
    PresetFileResult result;
    result.file = source;
    const auto text = detail::readFileText(source, result);
    if (!text)
        return result;
    result.name = presetNameIn(*text, source);
    auto placed = detail::placeFile(destination, *text, replace);
    result.status = placed.status == PresetSaveStatus::saved ? PresetFileStatus::done : PresetFileStatus::failed;
    result.reason = placed.status == PresetSaveStatus::exists
                        ? "A file by that name is already there: export it under another name."
                        : std::move(placed.reason);
    if (!result.ok())
        result.file = destination;
    return result;
}

// Moves the player's preset to the trash. Never deleted outright: when the trash will not take it, it stays.
inline PresetFileResult trashUserPreset(const std::filesystem::path& file, const TrashFile& trash) {
    PresetFileResult result;
    result.file = file;
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::symlink_status(file, ec))) {
        result.status = PresetFileStatus::missing;
        return result;
    }
    std::string reason;
    const bool moved = trash && trash(file, reason);
    result.status = moved ? PresetFileStatus::done : PresetFileStatus::failed;
    result.reason = std::move(reason);
    return result;
}

// A favourite preset as the kit's library keeps it: "category/name".
inline std::string presetFavouriteKey(std::string_view category, std::string_view name) {
    return std::string(category) + "/" + std::string(name);
}

// The favourites after a preset in `category` is renamed from `from` to `to`: its star goes with it. Unchanged
// (and so not written) when it had none.
inline std::optional<std::vector<std::string>> renamedFavourites(std::vector<std::string> keys,
                                                                 std::string_view category, std::string_view from,
                                                                 std::string_view to) {
    const auto old = presetFavouriteKey(category, from);
    const auto it = std::find(keys.begin(), keys.end(), old);
    if (it == keys.end() || from == to)
        return std::nullopt;
    const auto renamed = presetFavouriteKey(category, to);
    if (std::find(keys.begin(), keys.end(), renamed) == keys.end())
        *it = renamed;
    else
        keys.erase(it);
    return keys;
}

// What the player is told about a result. `product` names the plug-in; `failedTo` finishes "couldn't ..." for a
// failure ("be moved to the Trash").
inline std::string describePresetFile(const PresetFileResult& result, std::string_view product,
                                      std::string_view failedTo) {
    const auto quoted = "\"" + (result.name.empty() ? pathText(result.file.filename()) : result.name) + "\"";
    const auto file = "\"" + pathText(result.file.filename()) + "\"";
    const auto because = result.reason.empty() ? std::string{} : "\n" + result.reason;
    const std::string named(product);
    switch (result.status) {
    case PresetFileStatus::done:
        return {};
    case PresetFileStatus::missing:
        return quoted + " is no longer where it was. The list has been read again.";
    case PresetFileStatus::ambiguous:
        return "More than one preset in the folder is named " + quoted +
               ". Rename one of them in the folder, then try again.";
    case PresetFileStatus::unreadable:
        return file + " couldn't be read." + because;
    case PresetFileStatus::tooLarge:
        return file + " is too large to be a preset.";
    case PresetFileStatus::notPreset:
        return file + " isn't a preset for " + named + ".";
    case PresetFileStatus::newer:
        return quoted + " was saved by a newer version of " + named + ". Update " + named + " to open it.";
    case PresetFileStatus::failed:
        return quoted + " couldn't " + std::string(failedTo) + "." + because;
    }
    return {};
}

// What the player is told, once, about the files an import refused: each file and why, a line each.
inline std::string describeRefusedImports(const std::vector<PresetFileResult>& refused, std::string_view product) {
    if (refused.size() == 1)
        return describePresetFile(refused.front(), product, "be imported");
    constexpr std::size_t kListed = 8;
    std::string out = std::to_string(refused.size()) + " files weren't imported:";
    for (std::size_t i = 0; i < std::min(refused.size(), kListed); ++i)
        out += "\n" + describePresetFile(refused[i], product, "be imported");
    if (refused.size() > kListed)
        out += "\nAnd " + std::to_string(refused.size() - kListed) + " more.";
    return out;
}

} // namespace hba::host
