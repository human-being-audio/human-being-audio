// SPDX-License-Identifier: GPL-3.0-or-later
// Saving a user preset, the same way in every product: the name is asked for, a clash asks to replace or rename,
// the file goes into the product's preset folder, and a failure is shown with the system's reason. Renaming and
// importing a preset hold the same conversation (hba/host/preset_files.h).
// No JUCE here, so the modules' tests can run every path; hba/host/preset_save_dialog.h puts it on screen.
#pragma once

#include <hba/core/preset_json.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <fcntl.h>
#if defined(_WIN32)
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <sys/file.h>
#include <unistd.h>
#endif

namespace hba::host {

// `missing`: what was to be renamed is no longer there (hba/host/preset_files.h).
enum class PresetSaveStatus { saved, emptyName, unusableName, exists, folderUnavailable, writeFailed, missing };

// Larger than any preset; a file past it is not read.
inline constexpr std::size_t kMaxPresetBytes = std::size_t{8} << 20;

struct PresetSaveResult {
    PresetSaveStatus status = PresetSaveStatus::writeFailed;
    std::string name;           // as saved: trimmed
    std::filesystem::path file; // the preset's file; the folder, when the folder is what failed
    std::string reason;         // the system's own words, when it gave any
    // On `exists`: the name the preset already in `file` carries. Two names can share a file name (characters a file
    // name cannot hold are dropped), so the question names what replacing takes away: a save writes over that preset,
    // and an import or a rename moves it to the trash.
    std::string existing;
    std::optional<std::string> observed;
    bool changed = false;

    [[nodiscard]] bool ok() const noexcept { return status == PresetSaveStatus::saved; }
    explicit operator bool() const noexcept { return ok(); }
};

inline std::filesystem::path utf8Path(std::string_view text) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

inline std::string pathText(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

inline std::string trimPresetName(std::string_view name) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!name.empty() && space(name.front()))
        name.remove_prefix(1);
    while (!name.empty() && space(name.back()))
        name.remove_suffix(1);
    return std::string(name);
}

// The file name a preset is saved under, without ".json"; empty when the name has nothing a file name can hold.
// Leading dots would hide the file and trailing dots and spaces are refused by Windows, so both are dropped.
inline std::string presetFileStem(std::string_view name) {
    constexpr std::string_view kRefused = "\"#@,;:<>*^|?\\/";
    std::string stem;
    for (const char c : trimPresetName(name)) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7f || kRefused.find(c) != std::string_view::npos)
            continue;
        stem.push_back(c);
    }
    constexpr std::size_t kMaxBytes = 128;
    if (stem.size() > kMaxBytes) {
        std::size_t cut = kMaxBytes;
        while (cut > 0 && (static_cast<unsigned char>(stem[cut]) & 0xc0) == 0x80)
            --cut; // never split a UTF-8 character
        stem.resize(cut);
    }
    const auto edge = [](char c) { return c == ' ' || c == '.'; };
    while (!stem.empty() && edge(stem.back()))
        stem.pop_back();
    std::size_t lead = 0;
    while (lead < stem.size() && edge(stem[lead]))
        ++lead;
    stem.erase(0, lead);

    std::string upper = stem;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
    static constexpr std::array<std::string_view, 22> kDevices{
        "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
        "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
    if (std::find(kDevices.begin(), kDevices.end(), upper) != kDevices.end())
        stem += '_'; // Windows reserves these names in every folder
    return stem;
}

namespace detail {
inline std::string errnoReason(int code) {
    return code != 0 ? std::error_code(code, std::generic_category()).message() : std::string{};
}

// Distinct for every save, in this process and across processes, so two instances saving at once never share
// (and never delete) each other's temporary file.
inline std::string saveTag() {
    static std::atomic<std::uint64_t> count{0};
    std::random_device seed;
    const auto clock = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::uint64_t tag = (static_cast<std::uint64_t>(seed()) << 32) ^ static_cast<std::uint64_t>(seed()) ^ clock ^
                              (count.fetch_add(1) * 0x9e3779b97f4a7c15ULL);
    std::array<char, 16> text{};
    const auto end = std::to_chars(text.data(), text.data() + text.size(), tag, 16).ptr;
    return std::string(text.data(), end);
}

struct Placed {
    PresetSaveStatus status = PresetSaveStatus::writeFailed;
    std::string reason;
};

#if !defined(_WIN32)
// moveNewFile where the disk has no move that refuses a taken name (exFAT): an empty file made here claims the name,
// and `source` moves over it.
inline std::error_code claimAndMove(const std::filesystem::path& source, const std::filesystem::path& target) {
    const int claim = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (claim < 0)
        return {errno, std::generic_category()};
    ::close(claim);
    std::error_code ec;
    std::filesystem::rename(source, target, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(target, ignored);
    }
    return ec;
}
#endif

// The destination may have appeared while we wrote the temporary file. Only the move can decide who won.
inline std::error_code moveNewFile(const std::filesystem::path& source, const std::filesystem::path& target) {
#if defined(_WIN32)
    if (::_wrename(source.c_str(), target.c_str()) == 0)
        return {};
    // The CRT also reports access denied for an existing destination.
    const int code = errno;
    std::error_code ec;
    if (std::filesystem::exists(std::filesystem::symlink_status(target, ec)))
        return std::make_error_code(std::errc::file_exists);
    return {code, std::generic_category()};
#else
#if defined(__APPLE__)
    const int moved = ::renamex_np(source.c_str(), target.c_str(), RENAME_EXCL);
#else
    const int moved = ::renameat2(AT_FDCWD, source.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE);
#endif
    if (moved == 0)
        return {};
    const int code = errno;
    if (code == ENOTSUP || code == EINVAL || code == ENOSYS)
        return claimAndMove(source, target);
    return {code, std::generic_category()};
#endif
}

// The temporary lives beside the destination. Never unlink the player's original if replacement fails.
inline Placed placeFile(const std::filesystem::path& file, std::string_view text, bool replace) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!replace && fs::exists(fs::symlink_status(file, ec)))
        return {PresetSaveStatus::exists, {}};
    const auto temporary = file.parent_path() / utf8Path("." + pathText(file.stem()) + "." + saveTag() + ".saving");
    const auto fail = [&](std::string reason) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return Placed{PresetSaveStatus::writeFailed, std::move(reason)};
    };
    {
        errno = 0;
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out)
            return fail(errnoReason(errno));
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        out.close();
        if (out.fail())
            return fail(errnoReason(errno));
    }
    if (replace)
        fs::rename(temporary, file, ec);
    else
        ec = moveNewFile(temporary, file);
    if (!replace && ec == std::errc::file_exists) {
        fs::remove(temporary, ec);
        if (ec)
            return {PresetSaveStatus::writeFailed, ec.message()};
        return {PresetSaveStatus::exists, {}};
    }
    if (ec)
        return fail(ec.message());
    return {PresetSaveStatus::saved, {}};
}

// The name in the prompt and the bytes it authorizes must come from the same read.
inline void observeClash(PresetSaveResult& result) {
    namespace fs = std::filesystem;
    result.existing = pathText(result.file.stem());
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(result.file, ec)))
        return;
    const auto size = fs::file_size(result.file, ec);
    if (ec || size > kMaxPresetBytes)
        return;
    std::ifstream in(result.file, std::ios::binary);
    std::string text(static_cast<std::size_t>(size), char{});
    if (!in.read(text.data(), static_cast<std::streamsize>(size)) || in.peek() != std::char_traits<char>::eof() ||
        in.bad())
        return;
    result.observed = std::move(text);
    const auto root = hba::core::Json::parse(*result.observed, nullptr, false);
    if (root.is_object())
        if (auto name = hba::core::jsonStringOr(root, "name"); !name.empty())
            result.existing = std::move(name);
}

// Serializes HBA replacement decisions across hosts. Never wait on another editor or hold a lock across a prompt.
class ReplacementLock {
  public:
    explicit ReplacementLock(const std::filesystem::path& folder) {
#if defined(_WIN32)
        const auto file = folder / L".hba-replace.lock";
        held_ = ::_wsopen_s(&fd_, file.c_str(), _O_CREAT | _O_EXCL | _O_TEMPORARY | _O_RDWR | _O_NOINHERIT, _SH_DENYRW,
                            _S_IREAD | _S_IWRITE) == 0;
#else
        fd_ = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        held_ = fd_ >= 0 && ::flock(fd_, LOCK_EX | LOCK_NB) == 0;
#endif
    }
    ReplacementLock(const ReplacementLock&) = delete;
    ReplacementLock& operator=(const ReplacementLock&) = delete;
    ~ReplacementLock() {
#if defined(_WIN32)
        if (held_)
            ::_close(fd_);
#else
        if (fd_ >= 0)
            ::close(fd_);
#endif
    }
    explicit operator bool() const noexcept { return held_; }

  private:
    int fd_ = -1;
    bool held_ = false;
};
} // namespace detail

// Writes `text` as the preset `name` in `directory`. An existing file is replaced only when `replace` is set;
// otherwise the result is `exists` and nothing is touched. The text goes to a temporary file first and is moved
// over the old one (detail::placeFile), so a write that fails leaves the earlier preset as it was.
inline PresetSaveResult writeUserPreset(const std::filesystem::path& directory, std::string_view name,
                                        std::string_view text, bool replace) {
    namespace fs = std::filesystem;
    PresetSaveResult result;
    result.name = trimPresetName(name);
    if (result.name.empty()) {
        result.status = PresetSaveStatus::emptyName;
        return result;
    }
    const auto stem = presetFileStem(result.name);
    if (stem.empty()) {
        result.status = PresetSaveStatus::unusableName;
        return result;
    }

    std::error_code ec;
    fs::create_directories(directory, ec);
    std::error_code probe;
    if (ec || !fs::is_directory(directory, probe)) {
        result.status = PresetSaveStatus::folderUnavailable;
        result.file = directory;
        result.reason = ec ? ec.message() : std::string{};
        return result;
    }

    result.file = directory / utf8Path(stem + ".json");
    auto placed = detail::placeFile(result.file, text, replace);
    result.status = placed.status;
    result.reason = std::move(placed.reason);
    if (result.status == PresetSaveStatus::exists)
        detail::observeClash(result);
    return result;
}

// What the player is told about a result, in the studio's words.
inline std::string describePresetSave(const PresetSaveResult& result) {
    const auto quoted = "\"" + result.name + "\"";
    const auto because = result.reason.empty() ? std::string{} : "\n" + result.reason;
    switch (result.status) {
    case PresetSaveStatus::saved:
        return "Saved " + quoted + ".";
    case PresetSaveStatus::emptyName:
        return "Give the preset a name.";
    case PresetSaveStatus::unusableName:
        return quoted + " has nothing a file name can use. Try letters or numbers.";
    case PresetSaveStatus::exists:
        return "A preset named \"" + (result.existing.empty() ? result.name : result.existing) + "\" already exists.";
    case PresetSaveStatus::folderUnavailable:
        return "The preset folder can't be written:\n" + pathText(result.file) + because;
    case PresetSaveStatus::writeFailed:
        return quoted + " couldn't be written to\n" + pathText(result.file) + because;
    case PresetSaveStatus::missing:
        return "The preset is no longer in the folder:\n" + pathText(result.file);
    }
    return {};
}

// The conversation of a save. Each prompt is answered by calling one of the answers below, at once or later.
class PresetSaveFlow {
  public:
    enum class Step { idle, naming, replacing, failed };
    using Write = std::function<PresetSaveResult(const std::string& name, bool replace)>;
    struct Prompts {
        std::function<void(const std::string& name)> askName;      // answered by named() or cancel()
        std::function<void(const std::string& name)> askReplace;   // answered by replace(), rename() or cancel()
        std::function<void(const std::string& message)> showError; // answered by dismissError()
    };

    PresetSaveFlow(Prompts prompts, Write write) : prompts_(std::move(prompts)), write_(std::move(write)) {}

    void start(std::string suggested) {
        name_ = std::move(suggested);
        last_.reset();
        ask();
    }
    // Writes under `name` at once; the name is asked for only if it clashes or cannot be used (an import keeps the
    // name the file carries).
    void startWith(std::string name) {
        name_ = std::move(name);
        last_.reset();
        save(false);
    }
    void named(std::string typed) {
        if (step_ != Step::naming)
            return;
        name_ = std::move(typed);
        save(false);
    }
    void replace() {
        if (step_ == Step::replacing)
            save(true);
    }
    void rename() {
        if (step_ == Step::replacing)
            ask();
    }
    void dismissError() {
        if (step_ != Step::failed)
            return;
        const bool nameProblem =
            last_ && (last_->status == PresetSaveStatus::emptyName || last_->status == PresetSaveStatus::unusableName);
        if (nameProblem)
            ask();
        else
            step_ = Step::idle;
    }
    void cancel() { step_ = Step::idle; }

    [[nodiscard]] Step step() const noexcept { return step_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const std::optional<PresetSaveResult>& last() const noexcept { return last_; }

  private:
    void ask() {
        step_ = Step::naming;
        if (prompts_.askName)
            prompts_.askName(name_);
    }
    PresetSaveResult replaceObserved() {
        PresetSaveResult current;
        current.file = last_->file;
        current.name = last_->name;
        detail::ReplacementLock lock(current.file.parent_path());
        if (!lock) {
            current.reason = "Couldn't lock the preset folder. Try again.";
            return current;
        }
        detail::observeClash(current);
        if (!last_->observed || !current.observed) {
            current.reason = "Couldn't verify the existing preset. Save under another name.";
            return current;
        }
        if (current.observed != last_->observed) {
            current.status = PresetSaveStatus::exists;
            current.changed = true;
            return current;
        }
        return write_(name_, true);
    }
    void save(bool overwrite) {
        last_ = overwrite ? replaceObserved() : (write_ ? write_(name_, false) : PresetSaveResult{});
        if (last_->status == PresetSaveStatus::saved) {
            step_ = Step::idle;
        } else if (last_->status == PresetSaveStatus::exists) {
            step_ = Step::replacing;
            if (prompts_.askReplace)
                prompts_.askReplace(last_->existing.empty() ? last_->name : last_->existing);
        } else {
            step_ = Step::failed;
            if (prompts_.showError)
                prompts_.showError(describePresetSave(*last_));
        }
    }

    Prompts prompts_;
    Write write_;
    Step step_ = Step::idle;
    std::string name_;
    std::optional<PresetSaveResult> last_;
};

} // namespace hba::host
