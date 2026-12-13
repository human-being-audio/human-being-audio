// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Provider.h"
#include <stdexcept>
#include <memory>
#if defined(_WIN32)
#include <windows.h>
#include <wincred.h>
#else
#include <libsecret/secret.h>
#endif

namespace afterbar {
std::string credential(Credential action, const std::string& value) {
    bool missing = false;
#if defined(_WIN32)
    static constexpr wchar_t target[] = L"com.humanbeingaudio.research.afterbar.openai";
    if (action == Credential::load) {
        PCREDENTIALW raw{};
        if (CredReadW(target, CRED_TYPE_GENERIC, 0, &raw)) {
            std::unique_ptr<CREDENTIALW, decltype(&CredFree)> saved(raw, &CredFree);
            return {reinterpret_cast<const char*>(saved->CredentialBlob), saved->CredentialBlobSize};
        }
    } else if (action == Credential::save) {
        CREDENTIALW key{};
        key.Type = CRED_TYPE_GENERIC;
        key.TargetName = const_cast<LPWSTR>(target);
        key.UserName = const_cast<LPWSTR>(L"OpenAI API key");
        key.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(value.data()));
        key.CredentialBlobSize = static_cast<DWORD>(value.size());
        key.Persist = CRED_PERSIST_LOCAL_MACHINE;
        if (CredWriteW(&key, 0))
            return value;
    } else if (CredDeleteW(target, CRED_TYPE_GENERIC, 0))
        return {};
    missing = GetLastError() == ERROR_NOT_FOUND;
#else
    static const SecretSchema schema{
        "com.humanbeingaudio.research.afterbar.openai",
        SECRET_SCHEMA_NONE,
        {{"account", SECRET_SCHEMA_ATTRIBUTE_STRING}, {nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING}}};
    g_autoptr(GError) error = nullptr;
    if (action == Credential::load) {
        auto* found = secret_password_lookup_sync(&schema, nullptr, &error, "account", "OpenAI", nullptr);
        if (found) {
            std::unique_ptr<char, decltype(&secret_password_free)> saved(found, &secret_password_free);
            return saved.get();
        }
    } else if (action == Credential::save) {
        if (secret_password_store_sync(&schema, SECRET_COLLECTION_DEFAULT, "Afterbar OpenAI API key", value.c_str(),
                                       nullptr, &error, "account", "OpenAI", nullptr))
            return value;
    } else if (secret_password_clear_sync(&schema, nullptr, &error, "account", "OpenAI", nullptr))
        return {};
    missing = !error && action != Credential::save;
#endif
    if (missing)
        throw std::runtime_error("No saved Afterbar key found.");
    throw std::runtime_error(std::string(vaultName) +
                             " is unavailable or locked. Check access, or choose Session only.");
}
} // namespace afterbar
