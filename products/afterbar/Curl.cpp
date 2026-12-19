// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Provider.h"
#include <curl/curl.h>
#include <memory>
#include <stdexcept>

namespace afterbar {
namespace {
struct Curl {
    Curl() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            throw std::runtime_error("Could not initialise HTTPS.");
    }
    ~Curl() { curl_global_cleanup(); }
};
size_t receive(char* data, size_t size, size_t count, void* result) noexcept {
    try {
        static_cast<std::string*>(result)->append(data, size * count);
        return size * count;
    } catch (...) {
        return 0;
    }
}
int progress(void* token, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
    return static_cast<std::stop_token*>(token)->stop_requested();
}
} // namespace

std::string post(const std::string& key, const std::string& body, std::stop_token stop) {
    checkRequest(key, stop);
    static const Curl library;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), &curl_easy_cleanup);
    if (!handle)
        throw std::runtime_error("Could not create an HTTPS request.");
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, &curl_slist_free_all);
    auto header = [&](const char* s) {
        auto* result = curl_slist_append(headers.get(), s);
        if (!result)
            throw std::bad_alloc();
        headers.release();
        headers.reset(result);
    };
    header("Content-Type: application/json");
    header(("Authorization: Bearer " + key).c_str());
    auto set = [&](CURLoption option, auto value) {
        if (curl_easy_setopt(handle.get(), option, value) != CURLE_OK)
            throw std::runtime_error("Could not configure the HTTPS request.");
    };
    std::string result;
    set(CURLOPT_URL, "https://api.openai.com/v1/responses");
    set(CURLOPT_HTTPHEADER, headers.get());
    set(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body.size()));
    set(CURLOPT_POSTFIELDS, body.c_str());
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_FOLLOWLOCATION, 0L);
    set(CURLOPT_CONNECTTIMEOUT, 30L);
    set(CURLOPT_LOW_SPEED_LIMIT, 1L);
    set(CURLOPT_LOW_SPEED_TIME, 60L);
    set(CURLOPT_WRITEFUNCTION, &receive);
    set(CURLOPT_WRITEDATA, &result);
    set(CURLOPT_NOPROGRESS, 0L);
    set(CURLOPT_XFERINFODATA, &stop);
    set(CURLOPT_XFERINFOFUNCTION, &progress);
    const auto code = curl_easy_perform(handle.get());
    if (stop.stop_requested())
        throw std::runtime_error("Cancelled.");
    long status = 0;
    if (code != CURLE_OK || curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &status) != CURLE_OK)
        throw std::runtime_error("Network error " + std::to_string(code) + ". Check your connection.");
    char* type = nullptr;
    if (curl_easy_getinfo(handle.get(), CURLINFO_CONTENT_TYPE, &type) != CURLE_OK)
        throw std::runtime_error("Cannot read the OpenAI response type.");
    return responseBody(status, type ? type : "", result);
}
} // namespace afterbar
