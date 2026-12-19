// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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
    if (action == Credential::load || action == Credential::exists) {
        PCREDENTIALW raw{};
        if (CredReadW(target, CRED_TYPE_GENERIC, 0, &raw)) {
            // Credential Manager cannot read an item without its secret, so its copy is wiped before it is freed.
            const auto wipe = [](CREDENTIALW* item) {
                SecureZeroMemory(item->CredentialBlob, item->CredentialBlobSize);
                CredFree(item);
            };
            std::unique_ptr<CREDENTIALW, decltype(wipe)> saved(raw, wipe);
            if (action == Credential::exists)
                return "saved";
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
    if (action == Credential::exists) {
        // Without SECRET_SEARCH_UNLOCK or SECRET_SEARCH_LOAD_SECRETS the search neither unlocks nor reads a secret.
        if (auto* found = secret_password_search_sync(&schema, SECRET_SEARCH_NONE, nullptr, &error, "account", "OpenAI",
                                                      nullptr)) {
            g_list_free_full(found, g_object_unref);
            return "saved";
        }
    } else if (action == Credential::load) {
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
    if (missing) {
        if (action == Credential::exists || action == Credential::forget)
            return {};
        throw std::runtime_error("No key saved. Connect to OpenAI.");
    }
    throw std::runtime_error("Could not reach " + std::string(vaultName) +
                             ". Allow access when asked, or untick Keep in " + vaultName + ".");
}
} // namespace afterbar
