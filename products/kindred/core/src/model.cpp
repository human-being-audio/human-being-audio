// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/model.h"
#include "kd/oneshot_gate.h"
#include "variety.h"
#include <bit>
#include <cstdint>

namespace kd {
namespace {
using namespace net;
using Note = std::array<float, 10>;

auto readWeights(std::span<const unsigned char> bytes) {
    static_assert(std::endian::native == std::endian::little);
    constexpr Index count = 3388637;
    if (bytes.size() != 8 + count * 4 || std::memcmp(bytes.data(), "KDM6", 4) != 0)
        throw std::invalid_argument("Invalid Kindred model");
    std::uint32_t n;
    std::memcpy(&n, bytes.data() + 4, 4);
    if (n != count)
        throw std::invalid_argument("Incorrect Kindred dimensions");
    std::vector<float> weights(count);
    std::memcpy(weights.data(), bytes.data() + 8, count * 4);
    for (float v : weights)
        if (!std::isfinite(v))
            throw std::invalid_argument("Nonfinite model weight");
    return weights;
}

void pool(Map m, float* dst, bool contour = false) {
    // Preserve band order within each channel. Contour tracks onset, early and late energy separately.
    const Index block = m.depth * m.rows;
    for (Index c = 0; c < m.depth; ++c)
        for (Index y = 0; y < m.rows; ++y) {
            const auto pos = c * m.rows + y;
            const float start = m.at(y, 0, c);
            float peak = start, early = 0, tail = 0;
            for (Index x = 1; x < m.columns; ++x) {
                const auto v = m.at(y, x, c);
                (x < 4 ? early : tail) += v;
                peak = std::max(peak, v);
            }
            if (contour) {
                dst[pos] = start;
                dst[block + pos] = early / 3.f;
                dst[2 * block + pos] = tail / static_cast<float>(m.columns - 4);
                dst[3 * block + pos] = peak;
            } else {
                dst[pos] = (start + early + tail) / static_cast<float>(m.columns);
                dst[block + pos] = peak;
                if (m.columns == 13) {
                    dst[2 * block + pos] = start;
                    dst[3 * block + pos] = early / 3.f;
                }
            }
        }
}

void timing(Map m, float* dst, bool includePeak) {
    for (Index c = 0; c < m.depth; ++c)
        for (Index x = 0; x < m.columns; ++x) {
            float sum = 0, peak = m.at(0, x, c);
            for (Index y = 0; y < m.rows; ++y) {
                const float v = m.at(y, x, c);
                sum += v;
                peak = std::max(peak, v);
            }
            dst[c * m.columns + x] = sum / static_cast<float>(m.rows);
            if (includePeak)
                dst[(c + m.depth) * m.columns + x] = peak;
        }
}

using Raw = std::array<float, 18>;
Scores adjusted(Raw raw, float temperature) {
    center(std::span<float>(raw).subspan(16), raw[3]);
    Scores result;
    for (Index i = 0; i < result.size(); ++i)
        result[i] = raw[i < 3 ? i : i <= 4 ? i + 13 : i - 1] / temperature;
    return result;
}

Stack treeStack(Values& v) {
    return {{{v, 2, 12, 2, 2},
             {v, 12, 12, 1, 1},
             {v, 12, 24, 2, 2},
             {v, 24, 24, 1, 1},
             {v, 24, 40, 2, 1},
             {v, 40, 40, 1, 1},
             {v, 40, 56, 2, 2},
             {v, 56, 56, 1, 1}}};
}

struct Contour {
    Stack stack;
    Head role, state;
    Linear project;
    explicit Contour(Values& v)
        : stack{{{v, 2, 12, 2, 1},
                 {v, 12, 12, 1, 2},
                 {v, 12, 20, 2, 1},
                 {v, 20, 20, 1, 2},
                 {v, 20, 36, 2, 1},
                 {v, 36, 36, 1, 1},
                 {v, 36, 56, 2, 2},
                 {v, 56, 56, 1, 1}}},
          role(v, 1344, 176, 16), state(v, 1456, 48, 2), project(v, 1344, 128) {}
    Scores predict(Map m, float* peer) const {
        Raw raw;
        std::array<float, 1456> buf;
        pool(m, buf.data(), true);
        role.compute(buf.data(), raw.data());
        project.compute(buf.data(), peer);
        timing(m, buf.data(), true);
        state.compute(buf.data(), raw.data() + 16);
        return adjusted(raw, 1.3327573109f);
    }
};

template <Index N> struct Standardize {
    Values mean, scale;
    explicit Standardize(Values& v) : mean(take(v, N)), scale(take(v, N)) {
        for (float x : scale)
            if (!(x > 0.f))
                throw std::invalid_argument("Invalid Kindred normalization");
    }
    std::array<float, N> operator()(const std::array<float, N>& input) const {
        std::array<float, N> result;
        for (Index i = 0; i < N; ++i)
            result[i] = std::clamp((input[i] - mean[i]) / scale[i], -6.f, 6.f);
        return result;
    }
};

// Timbre's last activation also classifies the sound. Its projection is reserved for retrieval.
struct Recognition {
    Standardize<2072> standardize;
    Head readout;
    explicit Recognition(Values& v) : standardize(v), readout(v, 2072, 128, 17) {}
    Scores predict(const std::array<float, 2072>& inputs) const {
        Scores scores;
        readout.compute(standardize(inputs).data(), scores.data());
        return scores;
    }
};

// Restrict each conditional decision to its own roles so it cannot change the total drum mass.
// Offline research classifier. Shared immutable storage. No new FFT or file I/O.
struct Contact {
    Values remaining;
    Standardize<2699> stats{remaining};
    Head experts[3]{{remaining, 2699, 96, 1}, {remaining, 2699, 96, 1}, {remaining, 2699, 96, 1}};
    float offset = take(remaining, 1)[0];
    Values forest = take(remaining, 525 * 76);
    explicit Contact(Values& values) : remaining(take(values, 823190)) {
        if (!remaining.empty())
            throw std::invalid_argument("Unused contact weights");
        for (Index i = 0; i < forest.size(); i += 76)
            for (Index j = 0; j < 6; ++j)
                if (!(forest[i + j] >= 0 && forest[i + j] < 627 && forest[i + j] == std::floor(forest[i + j])))
                    throw std::invalid_argument("Motion index outside input");
    }
    void refine(const std::array<float, 2072>& timbre, const Features& f, Scores& z) const {
        std::array<float, 2699> x;
        auto pos = std::copy(f.motion.begin(), f.motion.end(), x.begin());
        std::copy(timbre.begin(), timbre.end(), pos);
        auto normalized = stats(x);
        float a = offset, b = 0.f;
        for (Index t = 0; t < forest.size(); t += 76) {
            Index id = 0;
            for (Index j = 0; j < 6; ++j)
                id |= static_cast<Index>(x[static_cast<Index>(forest[t + j])] > forest[t + 6 + j]) << j;
            a += forest[t + 12 + id];
        }
        const bool candidate = a < 0.f && z[2] > z[1];
        const float limit = std::log(3.f);
        if (!candidate && std::abs(a) < limit)
            return;
        bool unanimous = candidate;
        for (const auto& model : experts) {
            float t;
            model.compute(normalized.data(), &t);
            unanimous = unanimous && t < 0.f;
            b += t;
        }
        if (!unanimous && (a * b <= 0.f || std::min(std::abs(a), std::abs(b)) < limit))
            return;
        const auto gap = std::clamp(z[2] - z[1], std::min(a, b), std::max(a, b));
        const auto peak = std::max(z[1], z[2]);
        z[1] = peak - std::max(gap, 0.f);
        z[2] = peak + std::min(gap, 0.f);
    }
};
struct Instrument {
    Standardize<2072> norm;
    Linear projection;
    explicit Instrument(Values& v) : norm(v), projection(v, 2072, 96) {}
    void compute(const std::array<float, 2072>& v, std::array<float, 96>& result) const {
        projection.compute(norm(v).data(), result.data());
        normalize(result);
    }
};

// Three source-balanced motion networks. Reconcile one pair of competing
// drum roles per hit. Classification is separate from the map and its search.
struct DrumRoles {
    Standardize<627> standardize;
    Head members[3];
    explicit DrumRoles(Values& v) : standardize(v), members{{v, 627, 96, 7}, {v, 627, 96, 7}, {v, 627, 96, 7}} {}

    void refine(const Features& features, Scores& scores) const {
        constexpr Index kick = 0, snare = 1, clap = 2, closed = 3, open = 4, tom = 5, other = 6;
        const auto winner = [](const auto& row) {
            return static_cast<Index>(std::max_element(row.begin(), row.end()) - row.begin());
        };
        const Index role = winner(scores);
        if (role > other)
            return;
        const auto& f = features.motion;
        const auto input = standardize(f);
        std::array<float, 7> motion{};
        for (const auto& member : members) {
            std::array<float, 7> logits;
            member.compute(input.data(), logits.data());
            for (Index j = 0; j < motion.size(); ++j)
                motion[j] += logits[j];
        }
        const Index vote = winner(motion);
        const float attack = f[534], body = f[537];
        const auto evidence = [&](Index alt) { return scores[role] - scores[alt] + motion[alt] - motion[role]; };
        // Keep the highest drum logit and every pitched logit unchanged.
        const auto promote = [&](Index alt, float amount) {
            if (amount <= 0.f)
                return;
            const float excess = std::max(0.f, scores[alt] + amount - scores[role]);
            scores[alt] += amount;
            for (Index i = 0; i < motion.size(); ++i)
                scores[i] -= excess;
        };
        constexpr float octave = 0.69314718056f; // double the odds
        if (role == kick) {
            // Stable, ringing low shell. Follow the low peak from the first
            // frame to 60 ms and compare its level again at 180 ms.
            const bool ringing = attack >= 65.4f && attack < 131.f && f[596] < .125f * attack && body >= 65.4f &&
                                 body <= attack && f[558] > f[549] - .5f;
            if (ringing && motion[kick] - motion[tom] < 3 * octave)
                promote(tom, 5 * octave);
        } else if (role == snare) {
            if (vote == kick)
                promote(kick, (2.f / 3) * evidence(kick));
            else if (attack >= 330.f)
                promote(clap, octave);
        } else if (role == tom && vote == snare && attack >= 156.f) {
            promote(snare, (2.f / 3) * evidence(snare));
        } else if (role == clap && attack < 330.f) {
            promote(snare, octave + std::max(motion[snare] - motion[clap], 0.f));
        } else if (role == other || ((role == closed || role == open) && vote == snare)) {
            promote(snare, .5f * evidence(snare) + (role == other ? 3 * octave : 0.f));
        }
    }
};

struct Dynamics {
    Standardize<2699> standardize;
    Linear attack, resonance, role;
    Standardize<627> motion;
    Head low;
    explicit Dynamics(Values& v)
        : standardize(v), attack(v, 2699, 160), resonance(v, 160, 72), role(v, 72, 7), motion(v), low(v, 627, 96, 1) {}
    void refine(const std::array<float, 2072>& timbre, const Features& f, Scores& scores) const {
        std::array<float, 2699> input;
        auto tail = std::copy(timbre.begin(), timbre.end(), input.begin());
        std::copy(f.motion.begin(), f.motion.end(), tail);
        std::array<float, 160> a;
        std::array<float, 72> b;
        std::array<float, 7> logits;
        attack.compute(standardize(input).data(), a.data());
        for (float& v : a)
            v /= 1.f + std::exp(-v);
        resonance.compute(a.data(), b.data());
        for (float& v : b)
            v /= 1.f + std::exp(-v);
        role.compute(b.data(), logits.data());
        auto drums = std::span<float>(scores).first(7);
        const auto family = sumLog(drums);
        for (Index i = 0; i < logits.size(); ++i)
            drums[i] = .5f * (drums[i] + logits[i]);
        center(drums, family);

        // Low toms can decay through the same frequencies as kicks. Compare their
        // early movement independently of the image, then average the log odds.
        float contrast;
        low.compute(motion(f.motion).data(), &contrast);
        const float odds = .5f * (drums[5] - drums[0] + contrast);
        const float mass = sumLog(std::array<float, 2>{drums[0], drums[5]});
        drums[0] = mass - std::log1p(std::exp(odds));
        drums[5] = mass - std::log1p(std::exp(-odds));
    }
};

// Complement the pitch CNNs with the spectral trajectory that distinguished electric and synth bass.
std::array<float, 302> trajectory(const Features& f) {
    std::array<float, 302> values;
    std::array<float, 1200> high, colour;
    std::array<float, 100> env;
    env.fill(-1.f);
    high.fill(-1.f);
    for (Index i = 0; i < 9600; ++i) {
        float& band = high[(i / 800) * 100 + i % 100];
        band = std::max(band, f.views[i]);
        env[i % 100] = std::max(env[i % 100], band);
    }
    for (Index i = 0; i < high.size(); ++i)
        colour[i] = high[i] - env[i % 100];
    auto add = [p = values.data()](const float* a, Index n, Index stride, Index len, int mode) mutable {
        for (Index j = 0; j < n; ++j, a += stride) {
            if (mode == 0) {
                *p++ = *std::max_element(a, a + len);
                continue;
            }
            const float avg = std::accumulate(a, a + len, 0.f) / static_cast<float>(len);
            if (mode == 1) {
                *p++ = avg;
                continue;
            }
            float ss = 0;
            for (Index t = 0; t < len; ++t)
                ss += (a[t] - avg) * (a[t] - avg);
            *p++ = std::sqrt(ss / static_cast<float>(len));
        }
    };
    add(high.data(), 12, 100, 100, 0);
    add(env.data(), 20, 5, 5, 1);
    add(env.data(), 10, 10, 10, 2);
    Index left = 0;
    for (Index right : std::array<Index, 5>{3, 10, 26, 50, 100}) {
        add(high.data() + left, 12, 100, right - left, 1);
        add(colour.data() + left, 12, 100, right - left, 1);
        add(colour.data() + left, 12, 100, right - left, 2);
        left = right;
    }
    add(f.views.data() + 9600, 40, 100, 100, 0);
    add(f.views.data() + 9600, 40, 100, 100, 2);
    return values;
}

struct Pitched {
    Stack wide;
    Head a;
    Stack context;
    Head b;
    Values mean, scale, weight;
    float bias;
    explicit Pitched(Values& v)
        : wide{{{v, 2, 20, 1, 1},
                {v, 20, 20, 2, 2},
                {v, 20, 36, 1, 1},
                {v, 36, 36, 2, 2},
                {v, 36, 64, 1, 1},
                {v, 64, 64, 2, 2},
                {v, 64, 96, 1, 1},
                {v, 96, 96, 2, 2}}},
          a(v, 1152, 128, 10), context{{{v, 2, 16, 2, 2, 5},
                                        {v, 16, 16, 1, 1},
                                        {v, 16, 28, 2, 2, 5},
                                        {v, 28, 28, 1, 1},
                                        {v, 28, 48, 2, 2},
                                        {v, 48, 48, 1, 1},
                                        {v, 48, 64, 2, 2},
                                        {v, 64, 64, 1, 1}}},
          b(v, 768, 128, 10), mean(take(v, 302)), scale(take(v, 302)), weight(take(v, 302)), bias(take(v, 1).front()) {}

    void refine(Workspace& work, const Features& f, Scores& z) const {
        auto notes = std::span<float>(z).subspan(7);
        const float family = sumLog(notes);
        // All ten pitched roles share this mass. When none can win, retain the joint
        // encoders' ranking for these roles. The seven drum probabilities are invariant.
        if (*std::max_element(z.begin(), z.begin() + 7) > family + 1.e-5f)
            return;
        std::array<float, 1152> buf;
        Note p, q;
        pool(work.run(f, wide), buf.data());
        a.compute(buf.data(), p.data(), false);
        pool(work.run(f, context), buf.data());
        b.compute(buf.data(), q.data(), false);
        for (Index i = 0; i < p.size(); ++i)
            p[i] = (p[i] + q[i]) * .5f;
        const auto curve = trajectory(f);
        float change = bias;
        for (Index i = 0; i < curve.size(); ++i)
            change += weight[i] * std::clamp((curve[i] - mean[i]) / scale[i], -6.f, 6.f);
        const float odds = (p[8] - p[0] + change) * .5f;
        const float bass = sumLog(std::array<float, 2>{p[0], p[8]});
        p[8] = bass - std::log1p(std::exp(-odds));
        p[0] = bass - std::log1p(std::exp(odds));
        for (Index i = 0; i < p.size(); ++i)
            notes[i] = .4f * notes[i] + (.6f / .936593786f) * p[i];
        center(notes, family);
    }
};

void represent(Analysis& result, const Features& f) {
    const auto& p = result.probability;
    const float d = std::clamp(std::accumulate(p.begin(), p.begin() + 7, 0.f), 0.f, 1.f);
    auto* at = result.overall.data();
    auto append = [&](Values data, float power) {
        const float w = std::sqrt(power);
        for (float v : data)
            *at++ = v * w;
    };
    append(result.tone, .5f - .084f * d);
    Scores role;
    for (Index i = 0; i < p.size(); ++i)
        role[i] = std::sqrt(p[i]);
    append(role, .104f * d);
    append(f.fingerprint, .48f * d);
    append(f.profile.cepstrum, .5f * (1 - d));
    result.character = f.character;
    result.profile = f.profile;
}
} // namespace

struct Model::Weights {
    std::vector<float> storage;
    Values remaining;
    Contour contour;
    Stack timbre;
    Linear project;
    Pitched pitched;
    Variety variety;
    Recognition recognition;
    Dynamics dynamics;
    Contact contact;
    Instrument instrument;
    DrumRoles roles;
    explicit Weights(std::span<const unsigned char> bytes)
        : storage(readWeights(bytes)), remaining(storage), contour(remaining), timbre(treeStack(remaining)),
          project(remaining, 1344, 128), pitched(remaining), variety(remaining), recognition(remaining),
          dynamics(remaining), contact(remaining), instrument(remaining), roles(remaining) {
        if (!remaining.empty())
            throw std::invalid_argument("Unexpected network layer");
    }
};
Model::Model(std::span<const unsigned char> bytes) : weights(std::make_shared<Weights>(bytes)) {}

bool Model::vary(std::span<const Analysis> items, Index pin, std::span<Neighbor> hits, const Cancel& cancel) const {
    if (hits.size() > 32)
        throw std::invalid_argument("Invalid neighbor count");
    // Each candidate has an upper bound until compared with all earlier picks.
    // Evaluate only a live contender, and stop at eight. No global pair matrix.
    std::array<float, 32> score{}, factor{};
    std::array<Index, 32> seen{};
    std::array<Neighbor, 8> out{};
    factor.fill(1.f);
    for (Index i = 0; i < hits.size(); ++i) {
        if (cancel && cancel())
            return false;
        score[i] = weights->variety.similarity(items[pin], items[hits[i].index], 1.f - hits[i].distance, i);
    }
    const auto n = std::min(hits.size(), out.size());
    for (Index slot = 0; slot < n;) {
        if (cancel && cancel())
            return false;
        Index best = 0;
        for (Index i = 1; i < hits.size(); ++i)
            if (score[i] * factor[i] > score[best] * factor[best])
                best = i;
        if (seen[best] == slot) {
            out[slot++] = {hits[best].index, 1.f - score[best] * factor[best]};
            score[best] = -1.f;
            factor[best] = 1.f;
            continue;
        }
        const auto& a = items[out[seen[best]++].index];
        const auto& b = items[hits[best].index];
        const float sim = std::inner_product(a.overall.begin(), a.overall.end(), b.overall.begin(), 0.f);
        const float repeat = weights->variety.repeat(a, b, sim);
        if (repeat > .5f)
            factor[best] = std::min(factor[best], 1.f - repeat);
    }
    std::copy_n(out.begin(), n, hits.begin());
    return true;
}

struct Analyzer::Impl {
    FeatureExtractor extractor;
    Features features;
    Workspace work;
    std::shared_ptr<const Model::Weights> model;
    explicit Impl(const Model& m) : model(m.weights) {}
};
Analyzer::Analyzer(const Model& model) : impl(std::make_unique<Impl>(model)) {}
Analyzer::~Analyzer() = default;

Analysis Analyzer::analyze(std::span<const float> mono, int sampleRate) {
    auto& f = impl->features;
    impl->extractor.extract(mono, sampleRate, f);
    const auto& m = *impl->model;
    auto& work = impl->work;
    Analysis result;
    result.oneShot = evaluateOneShotGate(mono, sampleRate);
    const auto representation = work.run(f, m.timbre);
    std::array<float, 2072> buf;
    pool(representation, buf.data());
    timing(representation, buf.data() + 1344, false);
    m.project.compute(buf.data(), result.tone.data());
    normalize(result.tone);
    m.instrument.compute(buf, result.instrument);
    auto& p = result.probability;
    p = m.recognition.predict(buf);
    const auto alternate = m.contour.predict(work.run(f, m.contour.stack), result.peers.data());
    std::copy(result.tone.begin(), result.tone.end(), result.peers.begin() + 128);
    normalize(std::span<float>(result.peers).first(128), std::sqrt(.5f));
    normalize(std::span<float>(result.peers).subspan(128), std::sqrt(.5f));
    for (Index i = 0; i < p.size(); ++i)
        p[i] = .5f * (p[i] + alternate[i]);
    m.dynamics.refine(buf, f, p);
    m.pitched.refine(work, f, p);
    result.category = p;
    m.contact.refine(buf, f, result.category);
    m.roles.refine(f, result.category);
    center(result.category);
    for (auto& v : result.category)
        v = std::exp(v);
    center(p);
    for (auto& t : p)
        t = std::exp(t);
    represent(result, f);
    return result;
}
} // namespace kd
