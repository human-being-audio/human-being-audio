// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/script.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace hba::kit {

namespace {
std::optional<int> findKey(const Model& model, const std::string& key) {
    for (int i = 0; i < model.paramCount(); ++i) {
        if (model.param(i).key == key)
            return i;
    }
    return std::nullopt;
}

// A value the script can read: a parameter by its key, or a matrix route by slot (1-based, as the matrix
// numbers them): "route.3.amount", "route.3.source", "route.3.dest", "route.3.via", "route.3.points" (its response's
// breakpoints, 0 when straight), "route.3.at.0.75" (its response at three quarters of the source's travel).
// A drawn curve by number (1-based): "curve.1.points", "curve.1.played" (1 when the modulator plays its
// drawn curve), "curve.1.at.0.25" (the curve at a quarter of the cycle). And the player's library:
// "shapes.user" (how many shapes they saved), "shapes.favourites".
std::optional<float> readCurve(const Model& model, const std::string& key) {
    if (key == "shapes.user")
        return static_cast<float>(model.shapeLibrary().shapes.size());
    if (key == "shapes.favourites")
        return static_cast<float>(model.shapeLibrary().favourites.size());
    const auto dot = key.find('.', 6);
    if (key.rfind("curve.", 0) != 0 || dot == std::string::npos)
        return std::nullopt;
    const std::string number = key.substr(6, dot - 6);
    if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    const int index = std::atoi(number.c_str()) - 1;
    if (index < 0 || index >= model.curveCount())
        return std::nullopt;
    const std::string field = key.substr(dot + 1);
    const auto curve = model.curve(index);
    if (field == "points")
        return static_cast<float>(curve.count);
    if (field == "played")
        return model.curvePlayed(index) ? 1.0f : 0.0f;
    if (field.rfind("at.", 0) == 0) {
        char* end = nullptr;
        const float x = std::strtof(field.c_str() + 3, &end);
        if (end == field.c_str() + 3 || *end != '\0' || !(x >= 0.0f && x < 1.0f))
            return std::nullopt;
        return hba::dsp::evaluate(curve, static_cast<double>(x));
    }
    return std::nullopt;
}

// The preset list as the library shows it: "presets.count", "presets.in.Sirens" (how many in a category),
// "presets.named.Siren_Wash" (1 when one is listed by that name; '_' stands for a space).
std::optional<float> readPresets(const Model& model, const std::string& key) {
    if (key.rfind("presets.", 0) != 0)
        return std::nullopt;
    const auto list = model.presets();
    if (key == "presets.count")
        return static_cast<float>(list.size());
    const auto spaced = [](std::string s) {
        std::replace(s.begin(), s.end(), '_', ' ');
        return s;
    };
    for (const auto* field : {"presets.in.", "presets.named."}) {
        const std::string prefix = field;
        if (key.rfind(prefix, 0) != 0)
            continue;
        const std::string want = spaced(key.substr(prefix.size()));
        const bool byCategory = prefix == "presets.in.";
        return static_cast<float>(std::count_if(
            list.begin(), list.end(), [&](const PresetInfo& p) { return (byCategory ? p.category : p.name) == want; }));
    }
    return std::nullopt;
}

std::optional<visage::KeyCode> keyNamed(const std::string& name) {
    using K = visage::KeyCode;
    static const std::pair<const char*, K> keys[] = {
        {"F2", K::F2},         {"Delete", K::Delete}, {"Backspace", K::Backspace},
        {"Return", K::Return}, {"Escape", K::Escape}, {"Tab", K::Tab},
        {"Space", K::Space},   {"Left", K::Left},     {"Right", K::Right},
        {"Up", K::Up},         {"Down", K::Down}};
    for (const auto& [n, code] : keys)
        if (name == n)
            return code;
    return std::nullopt;
}

std::optional<float> readValue(const Model& model, const std::string& key, const ScriptHooks& hooks) {
    if (hooks.value)
        if (auto v = hooks.value(key))
            return v;
    if (auto id = findKey(model, key))
        return model.get(*id);
    if (auto v = readCurve(model, key))
        return v;
    if (auto v = readPresets(model, key))
        return v;
    if (key.rfind("route.", 0) != 0)
        return std::nullopt;
    const auto dot = key.find('.', 6);
    if (dot == std::string::npos)
        return std::nullopt;
    const std::string number = key.substr(6, dot - 6);
    if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    const int slot = std::atoi(number.c_str()) - 1;
    if (slot < 0 || slot >= model.routeSlots())
        return std::nullopt;
    const Route r = model.route(slot);
    const std::string field = key.substr(dot + 1);
    if (field == "amount")
        return r.amount;
    if (field == "source")
        return static_cast<float>(r.source);
    if (field == "dest")
        return static_cast<float>(r.dest);
    if (field == "via")
        return static_cast<float>(r.via);
    if (field == "points")
        return static_cast<float>(r.map.count);
    if (field.rfind("at.", 0) == 0) {
        char* end = nullptr;
        const float x = std::strtof(field.c_str() + 3, &end);
        if (end == field.c_str() + 3 || *end != '\0' || !(x >= 0.0f && x <= 1.0f))
            return std::nullopt;
        const bool bipolar = r.source > kNoSource && r.source < model.sourceCount() && model.source(r.source).bipolar;
        const auto map = r.map.empty() ? hba::dsp::straightMap(bipolar) : r.map;
        return hba::dsp::evaluateMap(map, x);
    }
    return std::nullopt;
}
} // namespace

int runScript(std::istream& in, Shell& shell, Model& model, const ScriptHooks& hooks) {
    using P = Shell::Pointer;
    const auto open = [&hooks] { return hooks.openGestures ? hooks.openGestures() : 0; };
    std::string line;
    bool shift = false, alt = false, right = false;
    int failures = 0;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string cmd;
        if (!(ls >> cmd) || cmd[0] == '#')
            continue;
        float x = 0.0f, y = 0.0f, d = 0.0f;
        if (cmd == "focus") {
            int f = 1, t = 0;
            ls >> f >> t;
            if (hooks.focus)
                hooks.focus(f, t);
        } else if (cmd == "type") { // the rest of the line, into the field on show
            std::string rest;
            std::getline(ls, rest);
            if (!rest.empty() && rest.front() == ' ')
                rest.erase(0, 1);
            if (!shell.typeText(rest)) {
                std::cerr << "type: no text field is showing\n";
                ++failures;
            }
        } else if (cmd == "alt" || cmd == "right") {
            int v = 0;
            ls >> v;
            (cmd == "alt" ? alt : right) = v != 0;
            shell.setPointerState(alt, right);
        } else if (cmd == "shift") {
            int v = 0;
            ls >> v;
            shift = v != 0;
        } else if (cmd == "move" && ls >> x >> y) {
            shell.pointer(P::move, x, y, shift);
        } else if (cmd == "down" && ls >> x >> y) {
            shell.pointer(P::move, x, y, shift);
            shell.pointer(P::down, x, y, shift);
        } else if (cmd == "drag" && ls >> x >> y) {
            shell.pointer(P::drag, x, y, shift);
        } else if (cmd == "up" && ls >> x >> y) {
            shell.pointer(P::up, x, y, shift);
        } else if (cmd == "dbl" && ls >> x >> y) {
            shell.pointer(P::doubleClick, x, y, shift);
            shell.pointer(P::up, x, y, shift);
        } else if (cmd == "wheel" && ls >> x >> y >> d) {
            shell.pointer(P::wheel, x, y, shift, d);
        } else if (cmd == "key") { // a key pressed on the control last clicked: "key F2", "key Delete"
            std::string name;
            ls >> name;
            const auto code = keyNamed(name);
            if (!code || !shell.key(*code)) {
                std::cerr << "key " << name << ": " << (code ? "nothing took it" : "unknown key") << "\n";
                ++failures;
            }
        } else if (cmd == "tick") {
            int n = 1;
            ls >> n;
            shell.advance(n);
        } else if (cmd == "time") { // mean cost of a ticked and drawn frame
            int n = 120;
            ls >> n;
            std::printf("frame = %.2f ms over %d frames\n", shell.measureFrame(n), n);
        } else if (cmd == "size") { // the editor at this percent of its design size, as the size menu shows it
            float percent = 100.0f;
            ls >> percent;
            shell.showAt(percent / 100.0f);
        } else if (cmd == "still") { // at rest: none of the next N frames redraws anything
            int n = 60;
            ls >> n;
            std::vector<std::string> who;
            if (const int redrawn = shell.framesRedrawn(n, &who); redrawn > 0) {
                std::cerr << "still: " << redrawn << " of " << n << " frames redrawn, by";
                for (const auto& name : who)
                    std::cerr << " [" << name << "]";
                std::cerr << "\n";
                ++failures;
            }
        } else if (cmd == "param") {
            std::string key;
            float v = 0.0f;
            ls >> key >> v;
            if (auto id = findKey(model, key); id && hooks.setParam)
                hooks.setParam(*id, v);
        } else if (cmd == "print") {
            std::string key;
            ls >> key;
            if (auto v = readValue(model, key, hooks))
                std::cout << key << " = " << *v << "  (gestures open: " << open() << ")\n";
        } else if (cmd == "expect") { // the value a parameter (or a route) must hold here
            std::string key;
            float want = 0.0f, tolerance = -1.0f;
            ls >> key >> want;
            if (!(ls >> tolerance))
                tolerance = 1.0e-3f * std::max(1.0f, std::abs(want));
            const auto value = readValue(model, key, hooks);
            const float got = value ? *value : std::nanf("");
            if (!value || !(std::abs(got - want) <= tolerance)) {
                std::cerr << "expect " << key << ": got " << got << ", wanted " << want << "\n";
                ++failures;
            }
        } else if (cmd == "note") {
            std::string state;
            ls >> state;
            if (hooks.note)
                hooks.note(state == "on");
        } else if (cmd == "wait") { // real milliseconds, for background work such as fingerprints
            int ms = 0;
            ls >> ms;
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        } else if (cmd == "shot") {
            std::string file;
            ls >> file;
            if (hooks.saveShots)
                shell.capture(file);
            else
                shell.draw();
        }
    }
    std::cout << "gestures open at end: " << open() << "\n";
    if (failures > 0)
        std::cout << "failed checks: " << failures << "\n";
    return open() != 0 ? 2 : (failures > 0 ? 3 : 0);
}

} // namespace hba::kit
