// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/script.h>

#include <hba/kit/library.h>

#include <hba/core/midi_learn.h>
#include <hba/core/param_math.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace hba::kit {

namespace {

// The finger of `tap` and `pull`, which a script's own fingers, counted from 1, do not reach.
constexpr int kNamedFinger = 1000;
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
        {"F2", K::F2},         {"Delete", K::Delete}, {"Backspace", K::Backspace}, {"Return", K::Return},
        {"Escape", K::Escape}, {"Tab", K::Tab},       {"Space", K::Space},         {"Left", K::Left},
        {"Right", K::Right},   {"Up", K::Up},         {"Down", K::Down},           {"1", K::Number1},
        {"2", K::Number2},     {"3", K::Number3},     {"4", K::Number4},           {"5", K::Number5},
        {"6", K::Number6},     {"7", K::Number7},     {"8", K::Number8},           {"9", K::Number9},
        {"0", K::Number0}};
    for (const auto& [n, code] : keys)
        if (name == n)
            return code;
    // The keys that move through a list a page, or to an end, at a time.
    static const std::pair<const char*, K> paging[] = {
        {"Home", K::Home}, {"End", K::End}, {"PageUp", K::PageUp}, {"PageDown", K::PageDown}};
    for (const auto& [n, code] : paging)
        if (name == n)
            return code;
    // A letter, by its capital: "M".
    if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z')
        return static_cast<K>(name[0] - 'A' + 'a');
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

// The hover text: "tip" (1 while one shows), "tip.clear" (1 when it lies inside the editor and off the control it
// describes), "tip.KEY" (1 when it describes parameter KEY).
std::optional<float> readTip(Shell& shell, const Model& model, const std::string& key) {
    if (key != "tip" && key.rfind("tip.", 0) != 0)
        return std::nullopt;
    const auto tip = shell.tip();
    if (key == "tip")
        return tip ? 1.0f : 0.0f;
    if (!tip)
        return std::nullopt;
    if (key == "tip.clear") {
        const auto& b = tip->box;
        const auto& o = tip->owner;
        const auto& window = shell.rootFrame();
        const bool inside =
            b.x() >= 0.0f && b.y() >= 0.0f && b.right() <= window.width() && b.bottom() <= window.height();
        const bool covers = b.x() < o.right() && o.x() < b.right() && b.y() < o.bottom() && o.y() < b.bottom();
        return inside && !covers ? 1.0f : 0.0f;
    }
    const auto id = findKey(model, key.substr(4));
    if (!id)
        return std::nullopt;
    return tip->param == *id ? 1.0f : 0.0f;
}

// The picture: "contrast.X.Y.W.H", whole design pixels, is how far the brightest pixel in that box stands above its
// darkest, 0 to 255. Nothing where the box leaves the picture.
std::optional<float> readContrast(Shell& shell, const std::string& key) {
    constexpr std::string_view kKey = "contrast.";
    if (!key.starts_with(kKey))
        return std::nullopt;
    std::istringstream box(key.substr(kKey.size()));
    int x = 0, y = 0, w = 0, h = 0;
    char d1 = 0, d2 = 0, d3 = 0;
    if (!(box >> x >> d1 >> y >> d2 >> w >> d3 >> h) || !box.eof() || d1 != '.' || d2 != '.' || d3 != '.')
        return std::nullopt;
    const visage::Screenshot picture = shell.screenshot();
    const float scale = shell.context().scale * static_cast<float>(picture.width()) / shell.rootFrame().width();
    const auto pixel = [scale](int design) {
        return static_cast<int>(std::lround(static_cast<float>(design) * scale));
    };
    const int left = pixel(x), top = pixel(y), right = pixel(x + w), bottom = pixel(y + h);
    if (left < 0 || top < 0 || left >= right || top >= bottom || right > picture.width() || bottom > picture.height())
        return std::nullopt;
    int darkest = 255, brightest = 0;
    for (int row = top; row < bottom; ++row)
        for (int column = left; column < right; ++column) {
            const std::uint8_t* p = picture.data() + (static_cast<std::ptrdiff_t>(row) * picture.width() + column) * 4;
            const int level = std::max({p[0], p[1], p[2]});
            darkest = std::min(darkest, level);
            brightest = std::max(brightest, level);
        }
    return static_cast<float>(brightest - darkest);
}

// MIDI learn: "learn.waiting" (1 while a control waits for a controller), "learn.keys" (1 while that waiting holds
// the keyboard), "learn.notice" (1 while the editor says what came of it), "learn.KEY" (the controller that moves
// parameter KEY, -1 for none).
std::optional<float> readLearn(Shell& shell, const Model& model, const std::string& key) {
    const auto* table = model.midiLearn();
    if (table == nullptr || key.rfind("learn.", 0) != 0)
        return std::nullopt;
    if (key == "learn.waiting")
        return table->armed() != hba::core::MidiLearn::kNone ? 1.0f : 0.0f;
    if (key == "learn.keys")
        return shell.learnHoldsKeys() ? 1.0f : 0.0f;
    if (key == "learn.notice") {
        const auto& l = shell.context().learning;
        return !l.notice.empty() && shell.context().now < l.noticeUntil ? 1.0f : 0.0f;
    }
    const int index = table->indexOf(key.substr(6));
    if (index == hba::core::MidiLearn::kNone)
        return std::nullopt;
    return static_cast<float>(table->ccOf(index));
}

// A controller as the table takes it: learned while a control waits, else a move of what it learned, which the
// harness sets through the kit's own mapping of the parameter (the plug-in's JUCE range is the shared processor
// test's to check, hba/host/midi_learn.h being out of the harness's reach).
bool controller(Model& model, const ScriptHooks& hooks, int cc, int value) {
    auto* table = model.midiLearn();
    if (table == nullptr)
        return false;
    const auto input = table->onController(cc, value);
    const int index = input.param;
    if (index < 0)
        return true;
    if (const auto id = findKey(model, std::string(table->key(index))); id && hooks.setParam) {
        const auto& p = model.param(*id);
        const bool continuous = p.kind == Kind::continuous;
        const float current = hba::core::toNormalisedLogSkew(model.get(*id), p.min, p.max, p.def, p.skew, continuous);
        float normalised = 0.0f;
        if (!input.resolve(current, continuous ? 128 : static_cast<int>(p.max - p.min) + 1, normalised))
            return true;
        hooks.setParam(
            *id, hba::core::fromNormalisedLogSkew(normalised, p.min, p.max, p.def, p.skew, p.kind == Kind::continuous));
    }
    return true;
}
} // namespace

int runScript(std::istream& in, Shell& shell, Model& model, const ScriptHooks& hooks, const char* source) {
    using P = Shell::Pointer;
    const auto open = [&hooks] { return hooks.openGestures ? hooks.openGestures() : 0; };
    const auto read = [&](const std::string& key) {
        if (key == "gestures" && hooks.openGestures)
            return std::optional<float>(static_cast<float>(open()));
        if (auto v = readTip(shell, model, key))
            return v;
        if (auto v = readLearn(shell, model, key))
            return v;
        if (auto v = readContrast(shell, key))
            return v;
        if (key == "deck")
            return std::optional<float>(shell.context().deckHidden() ? 0.0f : 1.0f);
        if (key == "render" && model.renderQuality)
            return std::optional<float>(static_cast<float>(model.renderQuality()));
        if (key == "mpe" && model.mpe)
            return std::optional<float>(model.mpe() ? 1.0f : 0.0f);
        return readValue(model, key, hooks);
    };
    std::string line;
    bool shift = false, alt = false, right = false;
    int failures = 0;
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        std::istringstream ls(line);
        std::string cmd;
        if (!(ls >> cmd) || cmd[0] == '#')
            continue;
        const auto invalid = [&](const char* reason) {
            std::cerr << source << ":" << number << ": " << line << " — " << reason << "\n";
            return 3;
        };
        const auto done = [&] { return (ls >> std::ws).eof(); };
        const auto operand = [&](auto& value) {
            std::string token;
            if (!(ls >> token))
                return false;
            std::istringstream input(token);
            return (input >> value) && input.eof();
        };
        const auto args = [&](auto&... values) { return (operand(values) && ...) && done(); };
        const auto optional = [&](auto& value) { return done() || args(value); };
        float x = 0.0f, y = 0.0f, d = 0.0f;
        if (cmd == "focus") {
            int f = 1, t = 0;
            if (!operand(f) || !optional(t) || !hooks.focus)
                return invalid("use focus PAGE [TAB] in an editor with pages");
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
            if (!args(v) || (v != 0 && v != 1))
                return invalid("expected 0 or 1");
            (cmd == "alt" ? alt : right) = v != 0;
            shell.setPointerState(alt, right);
        } else if (cmd == "shift") {
            int v = 0;
            if (!args(v) || (v != 0 && v != 1))
                return invalid("expected 0 or 1");
            shift = v != 0;
        } else if (cmd == "move") {
            if (!args(x, y))
                return invalid("expected X Y");
            shell.pointer(P::move, x, y, shift);
        } else if (cmd == "hover") { // the pointer comes to rest there for MS of editor time
            int ms = 1000;
            if (!operand(x) || !operand(y) || !optional(ms) || ms < 0)
                return invalid("expected X Y [MS]");
            shell.pointer(P::move, x, y, shift);
            shell.advance(std::max(1, static_cast<int>(std::lround(static_cast<double>(ms) * 60.0 / 1000.0))));
        } else if (cmd == "down") {
            if (!args(x, y))
                return invalid("expected X Y");
            shell.pointer(P::move, x, y, shift);
            shell.pointer(P::down, x, y, shift);
        } else if (cmd == "drag") {
            if (!args(x, y) || !shell.pointerHeld())
                return invalid("use down X Y, drag X Y, up X Y on separate lines");
            shell.pointer(P::drag, x, y, shift);
        } else if (cmd == "cancel") {
            if (!args(x, y))
                return invalid("expected X Y");
            shell.pointer(P::cancel, x, y, shift);
        } else if (cmd == "up") {
            if (!args(x, y))
                return invalid("expected X Y");
            shell.pointer(P::up, x, y, shift);
        } else if (cmd == "dbl") {
            if (!args(x, y))
                return invalid("expected X Y");
            shell.pointer(P::doubleClick, x, y, shift);
            shell.pointer(P::up, x, y, shift);
        } else if (cmd == "finger") { // a finger on a touch screen: "finger 1 down 300 120", "finger 2 hold 810 220"
            int finger = 0;
            std::string what;
            const char* expected = "expected N down|drag|up|cancel|hold X Y, N from 1";
            if (!args(finger, what, x, y) || finger < 1)
                return invalid(expected);
            if (what == "hold") { // held still until its menu opens, then lifted
                if (shell.fingerHeld(finger))
                    return invalid("this finger is down already: lift it first");
                shell.finger(finger, P::down, x, y);
                shell.advance(static_cast<int>(std::ceil(hba::ui::TouchRouter::kHoldSeconds * 60.0)) + 1);
                shell.finger(finger, P::up, x, y);
                continue;
            }
            const std::optional<P> phase = what == "down"     ? std::optional(P::down)
                                           : what == "drag"   ? std::optional(P::drag)
                                           : what == "up"     ? std::optional(P::up)
                                           : what == "cancel" ? std::optional(P::cancel)
                                                              : std::nullopt;
            if (!phase)
                return invalid(expected);
            if (*phase == P::drag && !shell.fingerHeld(finger))
                return invalid("this finger is not down: use finger N down X Y first");
            shell.finger(finger, *phase, x, y);
        } else if (cmd == "tap" || cmd == "pull") { // a finger on the control named by the rest of the line
            const bool pull = cmd == "pull";
            float dx = 0.0f, dy = 0.0f;
            if ((pull && !(ls >> dx >> dy)) || done())
                return invalid(pull ? "expected DX DY and a control's name" : "expected a control's name");
            std::string name;
            std::getline(ls >> std::ws, name);
            std::vector<const visage::Frame*> controls;
            const auto gather = [&](auto& self, const visage::Frame& parent) -> void {
                for (const visage::Frame* child : parent.children())
                    if (child->isVisible() && child->width() > 0.0f && child->height() > 0.0f) {
                        if (shell.host().touch().isControl(*child))
                            controls.push_back(child);
                        self(self, *child);
                    }
            };
            gather(gather, shell.host().window());
            const auto found = std::find_if(controls.begin(), controls.end(), [&name](const visage::Frame* frame) {
                return frame->name().starts_with(name);
            });
            const visage::Frame* control = found == controls.end() ? nullptr : *found;
            if (control == nullptr) {
                std::cerr << cmd << " " << name << ": no control showing has that name, of";
                for (const visage::Frame* frame : controls)
                    std::cerr << " [" << frame->name() << "]";
                std::cerr << "\n";
                ++failures;
                continue;
            }
            const visage::Point corner = control->positionInWindow();
            const float scale = shell.context().scale;
            const float cx = (corner.x + 0.5f * control->width()) / scale;
            const float cy = (corner.y + 0.5f * control->height()) / scale;
            shell.finger(kNamedFinger, P::down, cx, cy);
            shell.advance(2);
            for (int move = 1; pull && move <= 4; ++move) {
                shell.finger(kNamedFinger, P::drag, cx + 0.25f * static_cast<float>(move) * dx,
                             cy + 0.25f * static_cast<float>(move) * dy);
                shell.advance(1);
            }
            shell.finger(kNamedFinger, P::up, cx + dx, cy + dy);
            shell.advance(2);
        } else if (cmd == "wheel") {
            if (!args(x, y, d))
                return invalid("expected X Y DELTA");
            shell.pointer(P::wheel, x, y, shift, d);
        } else if (cmd == "key") { // a key pressed on the control with the focus: "key F2", "key Delete"
            std::string name;
            if (!args(name))
                return invalid("expected one key name");
            const auto code = keyNamed(name);
            if (!code)
                return invalid("unknown key, use a supported key name");
            if (!shell.key(*code, shift ? visage::kModifierShift : visage::kModifierNone)) {
                std::cerr << "key " << name << ": " << "nothing took it" << "\n";
                ++failures;
            }
        } else if (cmd == "focused") { // the rest of the line: the start of the focused control's name
            if (done())
                return invalid("expected a non-empty name");
            std::string name;
            std::getline(ls, name);
            if (!name.empty() && name.front() == ' ')
                name.erase(0, 1);
            const std::string got = shell.focusedName();
            if (got.rfind(name, 0) != 0) {
                std::cerr << "focused: got '" << got << "', wanted '" << name << "'\n";
                ++failures;
            }
        } else if (cmd == "named") {
            if (!done())
                return invalid("expected no operands");
            const auto turn = shell.turnTabs();
            std::cout << "named: " << turn.names.size() << " Tab stops\n";
            for (std::size_t i = 0; i < turn.names.size(); ++i)
                if (turn.names[i].empty()) {
                    std::cerr << "named: Tab stop " << i + 1 << ", after '" << (i > 0 ? turn.names[i - 1] : "")
                              << "', has no name\n";
                    ++failures;
                }
            if (!turn.closed) {
                std::cerr << "named: "
                          << (turn.names.empty() ? std::string("Tab reaches nothing")
                              : turn.kept        ? "Tab stays on '" + turn.names.back() + "'"
                                                 : "Tab did not come back after '" + turn.names.back() + "'")
                          << "\n";
                ++failures;
            }
        } else if (cmd == "touch") { // the editor laid out for fingers, as an iPad's is, or for a pointer
            std::string state;
            if (!args(state) || (state != "on" && state != "off"))
                return invalid("expected touch on|off");
            shell.setTouch(state == "on");
        } else if (cmd == "touchTargets") { // every control a finger can press in a square of SIDE points
            float side = 0.0f;
            if (!args(side) || side <= 0.0f)
                return invalid("expected the side of the square a finger needs, in points: touchTargets 44");
            auto& host = shell.host();
            auto small = host.touch().smallTargets(side);
            if (host.isNarrow()) {
                // Nothing in a narrow window scrolls: its page is turned to every leaf in turn, and whatever a finger
                // can press there stands whole inside the window.
                small.clear();
                const auto& leaves = shell.context().leaves;
                const int count = leaves.names ? static_cast<int>(leaves.names().size()) : 1;
                const int was = leaves.shown ? leaves.shown() : 0;
                std::set<const visage::Frame*> told;
                const auto visit = [&](auto& self, const visage::Frame& parent) -> void {
                    for (const visage::Frame* child : parent.children()) {
                        if (!child->isVisible())
                            continue;
                        const visage::Point at = child->positionInWindow();
                        const bool whole = child->width() > 0.0f && child->height() > 0.0f && at.x > -0.5f &&
                                           at.y > -0.5f && at.x + child->width() < host.window().width() + 0.5f &&
                                           at.y + child->height() < host.window().height() + 0.5f;
                        if (host.touch().isControl(*child) && !whole && told.insert(child).second) {
                            std::cerr << "touchTargets: '" << child->name() << "' at " << at.x << "," << at.y << " ("
                                      << child->width() << " by " << child->height()
                                      << ") does not stand whole inside the window\n";
                            ++failures;
                        }
                        self(self, *child);
                    }
                };
                for (int leaf = 0; leaf < count; ++leaf) {
                    if (leaves.show)
                        leaves.show(leaf);
                    shell.advance(1);
                    visit(visit, host.window());
                    for (const auto& target : host.touch().smallTargets(side))
                        if (told.insert(target.control).second)
                            small.push_back(target);
                }
                if (leaves.show)
                    leaves.show(was);
                shell.advance(1);
                if (leaves.strays)
                    for (const std::string& fault : leaves.strays()) {
                        std::cerr << "touchTargets: " << fault << "\n";
                        ++failures;
                    }
            }
            std::cout << "touchTargets: " << small.size() << " under " << side << "\n";
            for (const auto& target : small) {
                const visage::Point at = target.control->positionInWindow();
                std::cerr << "touchTargets: '" << target.control->name() << "' at " << at.x << "," << at.y << " ("
                          << target.control->width() << " by " << target.control->height() << ") gives a finger "
                          << target.largest << " points square, under " << side << "\n";
                ++failures;
            }
        } else if (cmd == "choose") { // the rest of the line: the start of an option's name on the menu last opened
            if (done())
                return invalid("expected a non-empty name");
            std::string label;
            std::getline(ls, label);
            if (!label.empty() && label.front() == ' ')
                label.erase(0, 1);
            if (!shell.choose(label)) {
                std::cerr << "choose " << label << ": no such option on an open menu\n";
                ++failures;
            }
        } else if (cmd == "offers" || cmd == "greyed" || cmd == "lacks") {
            if (done())
                return invalid("expected a non-empty name");
            // The menu last opened has this option enabled, has it greyed, or has none so named.
            std::string label;
            std::getline(ls, label);
            if (!label.empty() && label.front() == ' ')
                label.erase(0, 1);
            const auto offered = shell.offers(label);
            if (cmd == "lacks" ? offered.has_value() : !offered || *offered != (cmd == "offers")) {
                const char* found = !offered ? "no such option" : *offered ? "it is enabled" : "it is greyed";
                std::cerr << cmd << " " << label << ": " << found << "\n";
                ++failures;
            }
        } else if (cmd == "marked") { // the menu last opened marks this option as the one chosen
            if (done())
                return invalid("expected a non-empty name");
            std::string label;
            std::getline(ls, label);
            if (!label.empty() && label.front() == ' ')
                label.erase(0, 1);
            const auto names = shell.marked();
            if (std::none_of(names.begin(), names.end(), [&](const auto& name) { return name.starts_with(label); })) {
                std::cerr << "marked " << label << ": the menu marks";
                for (const auto& name : names)
                    std::cerr << " [" << name << "]";
                std::cerr << (names.empty() ? " nothing\n" : "\n");
                ++failures;
            }
        } else if (cmd == "dismiss") { // closes the menu last opened without choosing
            if (!done())
                return invalid("expected no operands");
            shell.dismiss();
        } else if (cmd == "cc") { // a MIDI controller: CC VALUE (0..127)
            int cc = -1, value = 0;
            if (!args(cc, value) || cc < 0 || cc > 127 || value < 0 || value > 127)
                return invalid("expected CC VALUE, both in 0..127");
            if (!controller(model, hooks, cc, value)) {
                std::cerr << "cc: this editor has no MIDI learn\n";
                ++failures;
            }
        } else if (cmd == "tick") {
            int n = 1;
            if (!args(n) || n <= 0)
                return invalid("expected a positive frame count");
            shell.advance(n);
        } else if (cmd == "time") { // mean cost of a ticked and drawn frame
            int n = 120;
            if (!args(n) || n <= 0)
                return invalid("expected a positive frame count");
            std::printf("frame = %.2f ms over %d frames\n", shell.measureFrame(n), n);
        } else if (cmd == "deck") { // put away as an iPad app does for its keys, which fold when a page is opened
            std::string state;
            if (!args(state) || (state != "away" && state != "shown"))
                return invalid("expected deck away|shown");
            shell.onDeckWanted = [&shell] { shell.showDeck(true); };
            shell.showDeck(state == "shown");
        } else if (cmd == "window") { // the editor in a window of W by H points, an iPad's Split View for one
            int w = 0, h = 0;
            if (!args(w, h) || w <= 0 || h <= 0)
                return invalid("expected the window's width and height in points: window 590 700");
            shell.openOffscreen(w, h);
        } else if (cmd == "leaf") { // the rest of the line: the leaf of a narrow window's page whose tab names it
            if (done())
                return invalid("expected a name on a leaf's tab: leaf Shaper");
            std::string name;
            std::getline(ls >> std::ws, name);
            const auto& leaves = shell.context().leaves;
            const auto names = leaves.names ? leaves.names() : std::vector<std::string>{};
            const auto at = std::find_if(names.begin(), names.end(), [&](const auto& leaf) {
                return leaf.starts_with(name) || leaf.find(", " + name) != std::string::npos;
            });
            if (at == names.end()) {
                std::cerr << "leaf " << name << ": the page has";
                for (const auto& leaf : names)
                    std::cerr << " [" << leaf << "]";
                std::cerr << (names.empty() ? " none\n" : "\n");
                ++failures;
            } else {
                leaves.show(static_cast<int>(at - names.begin()));
            }
        } else if (cmd == "size") { // the editor at this percent of its design size, as the size menu shows it
            float percent = 100.0f;
            if (!args(percent) || percent <= 0.0f)
                return invalid("expected a positive size percentage");
            shell.showAt(percent / 100.0f);
        } else if (cmd == "still") { // at rest: none of the next N frames redraws anything
            int n = 60;
            if (!args(n) || n <= 0)
                return invalid("expected a positive frame count");
            // The library measures fingerprints on its own thread and draws each the frame after it lands: at rest
            // starts once every one has, however long the machine takes to measure them.
            for (int waited = 0; unshownPrints() > 0 && waited < 30000; waited += 5) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                shell.advance(1);
                shell.draw();
            }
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
            if (!args(key, v))
                return invalid("expected param KEY VALUE");
            const auto id = findKey(model, key);
            if (!id || !hooks.setParam)
                return invalid("use a writable parameter key");
            hooks.setParam(*id, v);
        } else if (cmd == "print") {
            std::string key;
            if (!args(key))
                return invalid("expected print KEY");
            if (auto v = read(key))
                std::cout << key << " = " << *v << "  (gestures open: " << open() << ")\n";
            else
                return invalid("unknown value key");
        } else if (cmd == "expect") { // the value a parameter (or a route) must hold here
            std::string key;
            float want = 0.0f, tolerance = -1.0f;
            if (!operand(key) || !operand(want))
                return invalid("use expect KEY VALUE [TOLERANCE]");
            tolerance = 1.0e-3f * std::max(1.0f, std::abs(want));
            if (!optional(tolerance) || tolerance < 0.0f)
                return invalid("expected one nonnegative tolerance or none");
            const auto value = read(key);
            const float got = value ? *value : std::nanf("");
            if (!value || !(std::abs(got - want) <= tolerance)) {
                std::cerr << source << ":" << number << ": expect " << key << ": got " << got << ", wanted " << want
                          << "\n";
                ++failures;
            }
        } else if (cmd == "note") {
            std::string state;
            if (!args(state) || (state != "on" && state != "off") || !hooks.note)
                return invalid("use note on or note off in an editor with playback");
            hooks.note(state == "on");
        } else if (cmd == "wait") { // real milliseconds, for background work such as fingerprints
            int ms = 0;
            if (!args(ms) || ms < 0)
                return invalid("expected nonnegative milliseconds");
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        } else if (cmd == "shot") {
            std::string file;
            if (!args(file))
                return invalid("expected shot FILE");
            if (hooks.saveShots)
                shell.capture(file);
            else
                shell.draw();
        } else if (cmd == "click") {
            return invalid("use down X Y and up X Y on separate lines");
        } else if (cmd == "assert") {
            return invalid("use expect KEY VALUE, for example expect gestures 0");
        } else {
            return invalid("unknown command, use the commands in hba/kit/script.h");
        }
    }
    std::cout << "gestures open at end: " << open() << "\n";
    if (failures > 0)
        std::cout << "failed checks: " << failures << "\n";
    return open() != 0 ? 2 : (failures > 0 ? 3 : 0);
}

} // namespace hba::kit
