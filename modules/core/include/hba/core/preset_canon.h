// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/core/preset_json.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace hba::core {

inline std::string readPresetText(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::ostringstream text;
    text << in.rdbuf();
    return in && text ? text.str() : std::string{};
}

namespace detail {
inline std::error_code presetIoError() {
    return errno != 0 ? std::error_code(errno, std::generic_category()) : std::make_error_code(std::errc::io_error);
}

inline std::error_code replacePresetText(const std::filesystem::path& path, const std::string& text) {
    namespace fs = std::filesystem;
    std::error_code error;
    const auto target = fs::canonical(path, error); // A preset opened through a symlink keeps its link.
    if (error)
        return error;
    const auto mode = fs::status(target, error).permissions();
    if (error)
        return error;
    constexpr auto writable = fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;
    if ((mode & writable) == fs::perms::none)
        return std::make_error_code(std::errc::permission_denied);
    if (!std::fstream(target, std::ios::in | std::ios::out))
        return presetIoError();

    // Exclusive creation ensures we only write and clean up our own sibling file.
    const auto temporary = target.parent_path() / (".hba-canon-" + std::to_string(std::random_device{}()));
#ifdef _WIN32
    std::FILE* out = nullptr;
    if (const auto code = _wfopen_s(&out, temporary.c_str(), L"wx"))
        return {code, std::generic_category()};
#else
    std::FILE* out = std::fopen(temporary.c_str(), "wx");
    if (out == nullptr)
        return presetIoError();
#endif
    fs::permissions(temporary, mode, error);
    if (!error && std::fwrite(text.data(), 1, text.size(), out) != text.size())
        error = presetIoError();
    if (std::fclose(out) != 0 && !error)
        error = presetIoError();
    if (!error)
        fs::rename(temporary, target, error);
    if (error) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
    }
    return error;
}

// Playback can ignore extensions. A rewrite must account for each field it would remove.
inline std::string rewriteError(const Json& source, const Json& output, const auto& parameters) {
    if (!source.is_object() || !output.is_object())
        return "cannot verify preset rewrite";
    for (const auto* key : {"version", "schemaVersion", "format"})
        if (source.contains(key) && (!output.contains(key) || source[key] != output[key]))
            return std::string("cannot rewrite a preset with a different ") + key;

    for (const auto& change : Json::diff(source, output)) {
        if (change["op"] != "remove")
            continue;
        const auto& path = change["path"].get_ref<const std::string&>();
        constexpr std::string_view prefix = "/params/";
        if (path.starts_with(prefix)) {
            const auto key = path.substr(prefix.size());
            const auto spec = std::ranges::find_if(parameters, [&](const auto& row) { return row.key == key; });
            if (spec != parameters.end() && source["params"].contains(key)) {
                const auto value = readParamJson(*spec, source["params"][key], [](const auto&, float x) { return x; });
                if (value == spec->def)
                    continue;
            }
        }
        return "rewrite would discard " + path;
    }
    return {};
}
} // namespace detail

template <class Parse, class Serialise>
int canonicalisePresets(std::span<char*> paths, Parse parse, Serialise serialise, const auto& parameters) {
    int status = 0;
    for (const auto* path : paths) {
        const auto before = readPresetText(path);
        std::string reason;
        if (const auto preset = parse(before, &reason)) {
            const auto after = serialise(*preset);
            if (after == before)
                continue;
            reason = detail::rewriteError(Json::parse(before, nullptr, false), Json::parse(after, nullptr, false),
                                          parameters);
            if (reason.empty()) {
                const auto error = detail::replacePresetText(path, after);
                if (!error) {
                    std::cout << "rewrote " << path << '\n';
                    continue;
                }
                reason = error.message();
            }
        } else if (before.empty()) {
            reason = "cannot read";
        }
        std::cerr << path << ": " << reason << '\n';
        status = 1;
    }
    return status;
}

} // namespace hba::core
