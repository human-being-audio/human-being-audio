// SPDX-License-Identifier: AGPL-3.0-or-later
#include "stretch.h"
#include <signalsmith-stretch/signalsmith-stretch.h>

namespace kd::detail {
namespace {
using Planar = std::array<std::vector<float>, 2>;
float peak(Frame f) { return std::max(std::abs(f.left), std::abs(f.right)); }

struct Attack {
    std::size_t first, to;
};
// A strike and its very early reflections form one event. The body follows
// the time ratio, but the first eight milliseconds keep their natural spacing.
float smooth(float x) { return x * x * (3 - 2 * x); }
std::vector<Attack> splitAttacks(const std::vector<Frame>& input, std::vector<float>& body, double rate, double speed) {
    std::vector<Attack> events;
    float maximum = 0;
    for (const auto f : input)
        maximum = std::max(maximum, peak(f));
    if (maximum == 0)
        return events;
    const auto hop = static_cast<std::size_t>(std::round(rate * .0005));
    std::array<float, 40> history{};
    for (std::size_t start = 0; start < input.size(); start += hop) {
        const auto end = std::min(input.size(), start + hop);
        float now = 0;
        for (auto j = start; j < end; ++j)
            now = std::max(now, peak(input[j]));
        const auto prior = *std::max_element(history.begin(), history.end());
        history[(start / hop) % history.size()] = now;
        if (now < maximum * .075f || now < prior * 5)
            continue;
        auto first = start;
        while (first < end && peak(input[first]) < now * .03f)
            ++first;
        const auto to = static_cast<std::size_t>(std::round(static_cast<double>(first) / speed));
        if (!events.empty() && first - events.back().first < hop * 20)
            continue;
        events.push_back({first, to});
        // Exclude the attack from the spectral frames themselves. Painting
        // the dry onset over an already stretched copy can leave a second hit.
        const auto before = std::min(first, hop * 2);
        for (std::size_t j = 0; j < before; ++j)
            body[first - before + j] = 1 - smooth(static_cast<float>(j + 1) / static_cast<float>(before));
        const auto until = std::min(first + 20 * hop, input.size());
        for (auto j = first; j < until; ++j)
            body[j] = j < first + 16 * hop
                          ? 0.f
                          : smooth(static_cast<float>(j - first - 16 * hop) / static_cast<float>(4 * hop));
    }
    return events;
}
void restoreAttacks(const std::vector<Attack>& events, const std::vector<Frame>& input, std::vector<Frame>& output,
                    double rate, double speed) {
    const auto hop = static_cast<std::size_t>(std::round(rate * .0005));
    for (std::size_t event = 0; event < events.size(); ++event) {
        const auto [first, to] = events[event];
        if (to >= output.size())
            continue;
        const auto next = event + 1 < events.size() ? events[event + 1].first : input.size();
        const auto room = std::min(next - first, output.size() - to);
        const auto resume = static_cast<std::size_t>(std::round(static_cast<double>(20 * hop) / speed));
        const auto keep = std::min(std::max(hop * 16, resume), room);
        const auto fade = std::min(hop * 24, room - keep);
        const auto before = event ? events[event - 1].to + hop * 16 : 0;
        const auto pre = std::min({to > before ? to - before : 0, first, hop * 28});
        auto blend = [&](std::size_t dst, std::size_t src, float x) {
            const float t = smooth(x);
            auto& o = output[dst];
            o.left = std::lerp(o.left, input[src].left, t);
            o.right = std::lerp(o.right, input[src].right, t);
        };
        for (std::size_t i = 0; i < pre; ++i)
            blend(to - pre + i, first - pre + i, static_cast<float>(i + 1) / static_cast<float>(pre));
        for (std::size_t i = 0; i < keep; ++i)
            output[to + i] = input[first + i];
        // A noise burst usually decorrelates, a tuned tail may already align.
        // Normalize the overlap power using one stereo correlation estimate.
        double xy = 0, xx = 0, yy = 0;
        for (std::size_t i = 0; i < fade; ++i) {
            auto x = input[first + keep + i], y = output[to + keep + i];
            xy += x.left * y.left + x.right * y.right;
            xx += x.left * x.left + x.right * x.right;
            yy += y.left * y.left + y.right * y.right;
        }
        const float correlation = static_cast<float>(std::clamp(xy / std::sqrt(xx * yy + 1.e-30), -.8, 1.));
        for (std::size_t i = 0; i < fade; ++i) {
            const float x = 1 - static_cast<float>(i + 1) / static_cast<float>(fade);
            blend(to + keep + i, first + keep + i, x);
            const float weight = smooth(x);
            const float gain = 1 / std::sqrt(1 - 2 * weight * (1 - weight) * (1 - correlation));
            auto& y = output[to + keep + i];
            y.left *= gain;
            y.right *= gain;
        }
    }
}
} // namespace
bool stretch(std::vector<Frame>& audio, int frames, double rate, const std::function<bool()>& current) {
    if (static_cast<std::size_t>(frames) == audio.size())
        return current();
    const auto original = audio.size();
    const auto length = static_cast<std::size_t>(frames);
    const double speed = static_cast<double>(original) / frames;
    std::vector<float> body(original, 1.f);
    const auto events = splitAttacks(audio, body, rate, speed);
    signalsmith::stretch::SignalsmithStretch<float> engine(117);
    // Dense overlap improves time resolution while retaining enough cycles to resolve low fundamentals.
    const int hop = std::max(8, static_cast<int>(std::round(rate * .005)));
    engine.configure(2, 16 * hop, hop);
    const int seek = engine.outputSeekLength(static_cast<float>(speed));
    const int block = hop * 8;
    const auto capacity = static_cast<std::size_t>(std::max(seek, static_cast<int>(std::ceil(block * speed)) + 1));
    Planar in, out;
    for (auto& channel : in)
        channel.resize(capacity);
    for (auto& channel : out)
        channel.resize(static_cast<std::size_t>(block));
    auto read = [&](std::size_t from, int count) {
        for (int i = 0; i < count; ++i) {
            const auto n = static_cast<std::size_t>(i);
            const auto f = from + n < original ? audio[from + n] : Frame{};
            const auto gain = from + n < original ? body[from + n] : 0.f;
            in[0][n] = f.left * gain;
            in[1][n] = f.right * gain;
        }
    };
    read(0, seek);
    engine.outputSeek(in, seek);
    std::vector<Frame> rendered(length);
    std::size_t consumed = 0;
    for (int pos = 0; pos < frames;) {
        if (!current())
            return false;
        const int count = std::min(block, frames - pos);
        const auto next = static_cast<std::size_t>(std::round((pos + count) * speed));
        const auto n = static_cast<int>(next - consumed);
        read(static_cast<std::size_t>(seek) + consumed, n);
        engine.process(in, n, out, count);
        for (int i = 0; i < count; ++i) {
            const auto j = static_cast<std::size_t>(i);
            auto& f = rendered[static_cast<std::size_t>(pos + i)];
            f = {out[0][j], out[1][j]};
            if (!std::isfinite(f.left) || !std::isfinite(f.right))
                return false;
        }
        consumed = next;
        pos += count;
    }
    restoreAttacks(events, audio, rendered, rate, speed);
    audio.swap(rendered);
    return current();
}
} // namespace kd::detail
