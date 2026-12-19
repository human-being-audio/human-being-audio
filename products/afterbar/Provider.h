// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <stop_token>
#include <string>
#include <string_view>
#include <stdexcept>

namespace afterbar {
#if defined(__APPLE__)
inline constexpr auto vaultName = "Keychain";
#elif defined(_WIN32)
inline constexpr auto vaultName = "Credential Manager";
#elif defined(__linux__)
inline constexpr auto vaultName = "the keyring";
#endif
// exists never asks the player for access and never hands the secret on: Keychain and the keyring answer from the
// item's attributes, and Credential Manager, which reads an item whole, has its copy wiped. It returns an empty string
// when no key is saved. forget succeeds when there is nothing to delete.
enum class Credential { save, load, forget, exists };
std::string credential(Credential, const std::string& value);
#if defined(__APPLE__)
// The same calls on another Keychain item. A test makes and deletes its own under a service name of its own.
std::string keychainItem(const std::string& service, Credential, const std::string& value);
#endif
std::string post(const std::string& key, const std::string& body, std::stop_token stop);
inline void checkRequest(const std::string& key, std::stop_token stop) {
    if (stop.stop_requested())
        throw std::runtime_error("Cancelled.");
    if (key.empty() || key.size() > 512 ||
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") != std::string::npos)
        throw std::runtime_error("Enter an OpenAI API key.");
}
std::string responseBody(long status, std::string_view type, std::string_view bytes);
inline void checkResponse(long status, size_t bytes) {
    if (status != 200) {
        const char* detail = status == 401                    ? "Check the API key."
                             : status == 429                  ? "Check rate limits and billing."
                             : status == 403 || status == 404 ? "Check project access to GPT-6.3 Astra."
                                                              : "Request failed. Generate again.";
        throw std::runtime_error("OpenAI HTTP " + std::to_string(status) + ". " + detail);
    }
    if (!bytes)
        throw std::runtime_error("Empty response from OpenAI. Generate again.");
}
} // namespace afterbar
