// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Provider.h"
#include <nlohmann/json.hpp>

namespace afterbar {
using Json = nlohmann::json;

// A provider message can echo the prompt or a key. Expose only the machine-readable error code.
static std::string reason(const Json& object) {
    if (object.contains("error") && object["error"].is_object())
        return reason(object["error"]);
    if (!object.contains("code") || !object["code"].is_string())
        return {};
    const auto& code = object["code"].get_ref<const std::string&>();
    if (code.empty() || code.size() > 80 ||
        code.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos)
        return {};
    return code;
}

std::string responseBody(long status, std::string_view type, std::string_view bytes) {
    if (status == 400) {
        const auto code = reason(Json::parse(bytes, nullptr, false));
        if (!code.empty())
            throw std::runtime_error("OpenAI HTTP 400 / " + code + ". Check the request.");
    }
    checkResponse(status, bytes.size());
    if (type.starts_with("application/json"))
        return std::string(bytes);
    if (!type.starts_with("text/event-stream"))
        throw std::runtime_error("Unexpected OpenAI response type.");
    // The server streams while composing. Text deltas can be an unfinished score.
    std::string data;
    while (!bytes.empty()) {
        auto newline = bytes.find_first_of("\r\n");
        if (newline == std::string_view::npos)
            break;
        auto line = bytes.substr(0, newline);
        bytes.remove_prefix(newline + (bytes.substr(newline).starts_with("\r\n") ? 2 : 1));
        if (line.starts_with("data:")) {
            line.remove_prefix(5);
            if (line.starts_with(' '))
                line.remove_prefix(1);
            data.append(line);
            data += '\n';
        }
        if (!line.empty() || data.empty())
            continue;
        auto event = Json::parse(data, nullptr, false);
        data.clear();
        if (!event.is_object())
            throw std::runtime_error("Invalid OpenAI stream event.");
        auto kind = event.value("type", "");
        if (kind == "response.completed" || kind == "response.incomplete" || kind == "response.failed") {
            auto& response = event.at("response");
            if (kind != "response." + response.value("status", ""))
                throw std::runtime_error("Inconsistent OpenAI stream status.");
            return response.dump();
        }
        if (kind == "error")
            throw std::runtime_error("OpenAI stream error. " + reason(event));
    }
    throw std::runtime_error("The stream ended before the final response. Check OpenAI usage before trying again.");
}
} // namespace afterbar
