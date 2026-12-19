// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/search.h"
#include <algorithm>
#include <future>
#include <barrier>
#include <atomic>
#include <cmath>
#include <thread>
#include <mutex>
#include <limits>
#include <numeric>
#include <stdexcept>
#if defined(__APPLE__)
#include <Accelerate/Accelerate.h>
#endif

namespace kd {
namespace {
using Row = std::vector<Neighbor>;
using Items = std::span<const Analysis>;
using Vector = std::span<const float>;
using Index = std::size_t;

bool before(Neighbor a, Neighbor b) { return a.distance != b.distance ? a.distance < b.distance : a.index < b.index; }

template <class Less = decltype(&before)>
void offer(Row& row, Index k, Index i, float similarity, Less earlier = before) {
    const Neighbor hit{static_cast<std::uint32_t>(i), std::clamp(1.f - similarity, 0.f, 2.f)};
    if (row.size() < k) {
        row.push_back(hit);
        std::push_heap(row.begin(), row.end(), earlier);
    } else if (earlier(hit, row.front())) {
        std::pop_heap(row.begin(), row.end(), earlier);
        row.back() = hit;
        std::push_heap(row.begin(), row.end(), earlier);
    }
}

float dot(Vector a, Vector b) {
#if defined(__APPLE__)
    float result;
    vDSP_dotpr(a.data(), 1, b.data(), 1, &result, a.size());
    return result;
#else
    return std::inner_product(a.begin(), a.end(), b.begin(), 0.f);
#endif
}

float score(const Analysis& x, const Analysis& y, Match match) {
    if (match == Match::instrument) {
        auto mass = [](const Analysis& a) {
            const float p =
                std::clamp(std::accumulate(a.probability.begin(), a.probability.begin() + 7, 0.f), 0.f, 1.f);
            return p * p;
        };
        const auto a = mass(x), b = mass(y);
        const auto d = std::sqrt(a * b), t = std::sqrt((1.f - a) * (1.f - b));
        const auto peak = [](const Analysis& u) { return Vector(u.overall).subspan(145, 1100); };
        const auto px = peak(x), py = peak(y);
        const float length = std::sqrt(dot(px, px) * dot(py, py));
        if (d > 0.f && !(length > 0.f))
            throw std::invalid_argument("Missing fingerprint");
        float role = 0;
        for (Index j = 0; j < x.probability.size(); ++j)
            role += std::sqrt(x.probability[j] * y.probability[j]);
        return std::sqrt((.25f + .166f * a) * (.25f + .166f * b)) * dot(x.tone, y.tone) + .104f * d * role +
               (d > 0.f ? .48f * d * dot(px, py) / length : 0.f) +
               t * (.25f * dot(x.profile.cepstrum, y.profile.cepstrum) + .5f * dot(x.instrument, y.instrument));
    }
    if (match == Match::overall)
        return dot(x.overall, y.overall);
    const Index phase = static_cast<Index>(match) - 1;
    float roles = 0;
    for (Index i = 0; i < x.probability.size(); ++i)
        roles += std::sqrt(x.probability[i] * y.probability[i]);
    return .27f * dot(x.tone, y.tone) + .10f * roles + .63f * dot(x.character[phase], y.character[phase]);
}

Vector features(const Analysis& item, Metric metric) {
    if (metric == Metric::peers)
        return item.peers;
    return item.overall;
}

// One symmetric block at a time. Never form the complete n by n similarity matrix.
constexpr Index block = 256;
struct Tile {
    std::vector<float> data;
    Index count{}, width{};
    void pack(Items items, Metric metric) {
        count = items.size();
        width = features(items[0], metric).size();
        data.resize(count * width);
        auto* p = data.data();
        for (const auto& v : items) {
            auto row = features(v, metric);
            std::copy(row.begin(), row.end(), p);
            p += width;
        }
    }
};

void compare(const Tile& x, const Tile& y, float* out) {
#if defined(__APPLE__)
    const auto k = static_cast<int>(x.width);
    cblas_sgemm(CblasRowMajor, CblasNoTrans, CblasTrans, static_cast<int>(x.count), static_cast<int>(y.count), k, 1.f,
                x.data.data(), k, y.data.data(), k, 0.f, out, static_cast<int>(y.count));
#else
    for (Index i = 0; i < x.count; ++i)
        for (Index j = 0; j < y.count; ++j)
            out[i * y.count + j] = dot({x.data.data() + i * x.width, x.width}, {y.data.data() + j * y.width, y.width});
#endif
}
} // namespace

std::vector<Neighbor> Model::nearby(Items items, Index pin, Match match, std::span<const std::uint8_t> filter,
                                    const Cancel& cancel, const TieBreak& tie) const {
    if (pin >= items.size() || (!filter.empty() && filter.size() != items.size()) || match < Match::overall ||
        match > Match::instrument)
        throw std::invalid_argument("Invalid Kindred query");
    const auto earlier = [&](Neighbor a, Neighbor b) {
        if (tie && a.distance == b.distance)
            return tie(a.index, b.index);
        return before(a, b);
    };
    Row row;
    const bool variety = match == Match::variety;
    const Index k = variety ? 32 : 8;
    row.reserve(k);
    // Compute a large, unfiltered overall search in four contiguous
    // ranges. Keep the ordered heap, tie-break and cancellation on the caller.
    if (items.size() >= 32768 && filter.empty() && (match == Match::overall || variety)) {
        std::vector<float> scores(items.size());
        std::atomic<bool> stop{};
        std::array<std::future<void>, 3> workers;
        auto part = [&](Index lane) {
            const auto end = items.size() * (lane + 1) / 4;
            for (Index i = items.size() * lane / 4; i < end; ++i) {
                if (i % block == 0) {
                    if (lane == 3 && cancel && cancel())
                        stop.store(true, std::memory_order_relaxed);
                    if (stop.load(std::memory_order_relaxed))
                        return;
                }
                scores[i] = dot(items[pin].overall, items[i].overall);
            }
        };
        if (cancel && cancel())
            return {};
        for (Index i = 0; i < workers.size(); ++i)
            workers[i] = std::async(std::launch::async, part, i);
        part(3);
        for (auto& worker : workers)
            worker.get();
        if (stop.load())
            return {};
        for (Index i = 0; i < items.size(); ++i) {
            if (i % block == 0 && cancel && cancel())
                return {};
            if (i != pin)
                offer(row, k, i, scores[i], earlier);
        }
    } else {
        for (Index i = 0; i < items.size(); ++i) {
            if ((i % block) == 0 && cancel && cancel())
                return {};
            if (i == pin || (!filter.empty() && !filter[i]))
                continue;
            offer(row, k, i, score(items[pin], items[i], variety ? Match::overall : match), earlier);
        }
    }
    std::sort_heap(row.begin(), row.end(), earlier);
    if (variety && !row.empty()) {
        if (!vary(items, pin, row, cancel))
            return {};
        if (row.size() > 8)
            row.resize(8);
    }
    return row;
}

Neighbors neighbors(Items items, Metric metric, const Cancel& cancel) {
    if (items.size() > std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("Too many sounds");
    const Index k = metric == Metric::peers ? 8 : 48;
    Neighbors rows(items.size());
    for (auto& row : rows)
        row.reserve(k);
    if (items.empty())
        return rows;
    float maxSquare = 0.f;
    for (const auto& item : items) {
        const auto v = features(item, metric);
        const float square = dot(v, v);
        if (!std::isfinite(square))
            throw std::invalid_argument("Non-finite feature in Kindred index");
        maxSquare = std::max(square, maxSquare);
    }
    // A matrix product and a single dot can sum in different orders. Screen only
    // clearly worse hits. For either inner product the error is bounded by gamma_n
    // times sum |a_i b_i|, at most gamma_n times the largest squared norm here.
    const auto width = static_cast<float>(features(items.front(), metric).size());
    const float margin = 4.f * (width + 1.f) * std::numeric_limits<float>::epsilon() * maxSquare;

    // A round-robin tournament assigns each pair of tiles exactly once. The odd
    // tile count has a bye. A lane owns both heaps in a pair until the barrier.
    const Index tiles = (items.size() + block - 1) / block;
    const Index n = tiles + (tiles & 1u);
    const Index games = n / 2;
    const Index lanes = std::min<Index>({std::max(1u, std::thread::hardware_concurrency() / 2), 6, games});
    std::barrier sync(static_cast<std::ptrdiff_t>(lanes));
    std::atomic<bool> stop{};
    std::mutex failureLock;
    std::exception_ptr failure;
    auto run = [&](Index lane) {
        try {
            Tile left, right;
            std::vector<float> products(block * block);
            auto merge = [&](Index a, Index b) {
                if (a >= tiles || b >= tiles)
                    return;
                const auto i = std::min(a, b) * block;
                const auto j = std::max(a, b) * block;
                left.pack(items.subspan(i, std::min(block, items.size() - i)), metric);
                if (j != i)
                    right.pack(items.subspan(j, std::min(block, items.size() - j)), metric);
                const auto& other = i == j ? left : right;
                compare(left, other, products.data());
                for (Index x = 0; x < left.count; ++x) {
                    const auto* values = products.data() + x * other.count;
                    auto& first = rows[i + x];
                    for (Index y = i == j ? x + 1 : 0; y < other.count; ++y) {
                        const float lower = std::clamp(1.f - values[y] - margin, 0.f, 2.f);
                        auto& second = rows[j + y];
                        if (first.size() == k && second.size() == k &&
                            lower > std::max(first.front().distance, second.front().distance))
                            continue;
                        const float value = dot(features(items[i + x], metric), features(items[j + y], metric));
                        offer(first, k, j + y, value);
                        offer(second, k, i + x, value);
                    }
                }
            };
            // Only the caller evaluates the cancellation predicate. Workers can
            // leave on any round without stranding the other participants.
            for (Index round = 0; round < n; ++round) {
                const auto count = round ? games : tiles;
                for (Index game = lane; game < count; game += lanes) {
                    if (!lane && cancel && cancel())
                        stop = true;
                    if (stop.load()) {
                        sync.arrive_and_drop();
                        return;
                    }
                    if (!round)
                        merge(game, game);
                    else
                        merge((round - 1 + game) % (n - 1), game ? (round - 1 + n - 1 - game) % (n - 1) : n - 1);
                }
                sync.arrive_and_wait();
            }
        } catch (...) {
            stop = true;
            sync.arrive_and_drop();
            std::lock_guard lock(failureLock);
            if (!failure)
                failure = std::current_exception();
        }
    };
    {
        std::vector<std::jthread> pool;
        pool.reserve(lanes - 1);
        try {
            for (Index i = 1; i < lanes; ++i)
                pool.emplace_back(run, i);
        } catch (...) {
            stop = true;
            for (Index missing = pool.size(); missing < lanes; ++missing)
                sync.arrive_and_drop();
            throw;
        }
        run(0);
    }
    if (failure)
        std::rethrow_exception(failure);
    if (stop)
        return {};
    for (auto& row : rows)
        std::sort_heap(row.begin(), row.end(), before);
    return rows;
}

std::vector<Scores> classify(Items items, const Cancel& cancel) {
    const auto graph = neighbors(items, Metric::peers, cancel);
    std::vector<Scores> result(graph.size());
    // Up to 40% reciprocal rank evidence. Missing or non-mutual slots keep their weight on this sound.
    constexpr float share = .40f / (1.f + 1.f / 2 + 1.f / 3 + 1.f / 4 + 1.f / 5 + 1.f / 6 + 1.f / 7 + 1.f / 8);
    for (Index i = 0; i < graph.size(); ++i) {
        if (i % block == 0 && cancel && cancel())
            return {};
        const auto& base = items[i].category;
        auto& scores = result[i];
        scores = base;
        for (Index rank = 0; rank < graph[i].size(); ++rank) {
            const Index j = graph[i][rank].index;
            const auto& other = graph[j];
            if (std::none_of(other.begin(), other.end(), [i](auto hit) { return hit.index == i; }))
                continue;
            const float weight = share / static_cast<float>(rank + 1);
            for (Index c = 0; c < scores.size(); ++c)
                scores[c] += weight * (items[j].category[c] - base[c]);
        }
    }
    return result;
}
} // namespace kd
