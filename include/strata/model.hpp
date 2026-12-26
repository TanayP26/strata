#pragma once
#include "book.hpp"
#include <array>
#include <cmath>
#include <random>

namespace strata {
// All intensities per second. A single hidden regime drives both queues.
struct Rates {
    double hit_bid, lift_ask, join_ask, cancel_ahead, cancel_ask, switch_rate;
};
struct Model {
    int ahead = 8, cap = 16;
    double horizon = 1.0, scale = 1.0;
    std::array<Rates, 2> rates{{{3, 4, 2, 0.35, 0.2, 1.1}, {12, 9, 4, 0.65, 0.4, 2.0}}};
    void validate() const {
        if (ahead < 0 || ahead > 100 || cap < 1 || cap > 200 || !(horizon >= 0 && horizon <= 100) ||
            !(scale > 0 && scale <= 100))
            throw std::invalid_argument("model bounds");
        for (auto r : rates)
            for (double v :
                 {r.hit_bid, r.lift_ask, r.join_ask, r.cancel_ahead, r.cancel_ask, r.switch_rate})
                if (!(v >= 0 && v <= 1000))
                    throw std::invalid_argument("invalid rate");
    }
    int index(int a, int b, int z) const { return (z * (ahead + 1) + a) * cap + b - 1; }
    int count() const { return 2 * (ahead + 1) * cap; }
};
struct Estimate {
    double fill = 0, ask_gone = 0, timeout = 0, gradient = 0;
};
struct Solution {
    Model m;
    std::vector<Estimate> values;
    int terms;
    double tail_bound;
    Estimate at(int a, int b, int z = 0) const {
        if (a < 0 || a > m.ahead || b < 1 || b > m.cap || z < 0 || z > 1)
            throw std::out_of_range("state");
        return values.at(m.index(a, b, z));
    }
};

// Backward uniformization computes every initial state in a single pass.
// The derivative is with respect to a multiplier on both sell arrival rates.
inline Solution solve(Model m) {
    m.validate();
    struct Row {
        int down, up, exit, flip;
        double sell, join, lift, switching, slope;
    };
    std::vector<Row> rows;
    double lambda = 1;
    int n = m.count();
    for (int z = 0; z < 2; z++)
        for (int a = 0; a <= m.ahead; a++)
            for (int b = 1; b <= m.cap; b++) {
                auto r = m.rates[z];
                Row row{a ? m.index(a - 1, b, z) : n,
                        b < m.cap ? m.index(a, b + 1, z) : m.index(a, b, z),
                        b > 1 ? m.index(a, b - 1, z) : n + 1,
                        m.index(a, b, 1 - z),
                        m.scale * r.hit_bid + a * r.cancel_ahead,
                        b < m.cap ? r.join_ask : 0,
                        r.lift_ask + b * r.cancel_ask,
                        r.switch_rate,
                        r.hit_bid};
                lambda = std::max(lambda, row.sell + row.join + row.lift + row.switching);
                rows.push_back(row);
            }
    // Keep the dominating clock fixed locally when differentiating.
    lambda *= 1.05;
    double mu = lambda * m.horizon;
    if (mu > 550)
        throw std::invalid_argument("Poisson mean too large for forward recursion");
    std::vector<Estimate> v(n + 2, {0, 0, 1, 0}), next = v, sum(n);
    v[n] = next[n] = {1, 0, 0, 0};
    v[n + 1] = next[n + 1] = {0, 1, 0, 0};
    double weight = std::exp(-mu);
    for (int k = 0; k < 2000; k++) {
        for (int i = 0; i < n; i++) {
            auto &s = sum[i];
            auto &x = v[i];
            s.fill += weight * x.fill;
            s.ask_gone += weight * x.ask_gone;
            s.timeout += weight * x.timeout;
            s.gradient += weight * x.gradient;
        }
        double following = weight * mu / (k + 1);
        if (k + 2 > mu) {
            double bound = following / (1 - mu / (k + 2));
            if (bound < 1e-15)
                return {m, std::move(sum), k + 1, bound};
        }
        for (int i = 0; i < n; i++) {
            auto r = rows[i];
            auto &y = next[i];
            auto x = v[i];
            y = x;
            auto move = [&](int j, double rate) {
                double p = rate / lambda;
                y.fill += p * (v[j].fill - x.fill);
                y.ask_gone += p * (v[j].ask_gone - x.ask_gone);
                y.timeout += p * (v[j].timeout - x.timeout);
                y.gradient += p * (v[j].gradient - x.gradient);
            };
            move(r.down, r.sell);
            move(r.up, r.join);
            move(r.exit, r.lift);
            move(r.flip, r.switching);
            y.gradient += r.slope / lambda * (v[r.down].fill - x.fill);
        }
        v.swap(next);
        weight = following;
    }
    throw std::runtime_error("series failed to converge");
}

struct Trials {
    int fills = 0, gone = 0, expired = 0;
};
// Independent continuous-time event sampler. Unlike the solver, this path
// stores actual unit orders, samples cancellations by ID and inspects trades.
inline Trials simulate(const Model &m, int a0, int b0, int z0, int paths, std::uint64_t seed) {
    m.validate();
    if (a0 < 0 || a0 > m.ahead || b0 < 1 || b0 > m.cap || z0 < 0 || z0 > 1 || paths < 1)
        throw std::invalid_argument("simulation inputs");
    std::mt19937_64 gen(seed);
    auto uniform = [&]() { return (static_cast<double>(gen() >> 12) + 0.5) * 0x1p-52; };
    Trials result;
    std::vector<Trade> tape;
    for (int path = 0; path < paths; ++path) {
        Book book(m.cap + a0 + 2);
        Id id = 1;
        std::vector<Id> ahead, asks;
        auto post = [&](Side s) {
            book.submit({id, s, s == Side::buy ? 100 : 101, 1}, Tif::gtc, tape);
            return id++;
        };
        for (int i = 0; i < a0; i++)
            ahead.push_back(post(Side::buy));
        Id tag = post(Side::buy);
        for (int i = 0; i < b0; i++)
            asks.push_back(post(Side::sell));
        int z = z0;
        double t = 0;
        auto drop = [&](std::vector<Id> &ids) {
            auto i = static_cast<std::size_t>(uniform() * ids.size());
            if (!book.cancel(ids.at(i)))
                throw std::logic_error("missing cancellation");
            ids.erase(ids.begin() + i);
        };
        for (;;) {
            auto r = m.rates[z];
            double hit = m.scale * r.hit_bid, ca = r.cancel_ahead * ahead.size();
            double cb = r.cancel_ask * asks.size(),
                   join = static_cast<int>(asks.size()) < m.cap ? r.join_ask : 0;
            double total = hit + r.lift_ask + ca + cb + join + r.switch_rate;
            if (total == 0 || (t -= std::log(uniform()) / total) > m.horizon) {
                ++result.expired;
                break;
            }
            double u = uniform() * total;
            tape.clear();
            if ((u -= hit) < 0) {
                book.market(id++, Side::sell, 1, tape);
                if (tape.at(0).maker == tag) {
                    ++result.fills;
                    break;
                }
                if (tape.at(0).maker != ahead.at(0))
                    throw std::logic_error("bid priority");
                ahead.erase(ahead.begin());
            } else if ((u -= r.lift_ask) < 0) {
                book.market(id++, Side::buy, 1, tape);
                if (tape.at(0).maker != asks.at(0))
                    throw std::logic_error("ask priority");
                asks.erase(asks.begin());
            } else if ((u -= ca) < 0)
                drop(ahead);
            else if ((u -= cb) < 0)
                drop(asks);
            else if ((u -= join) < 0)
                asks.push_back(post(Side::sell));
            else
                z = 1 - z;
            if (!book.best(Side::sell)) {
                ++result.gone;
                break;
            }
        }
    }
    return result;
}
} // namespace strata
