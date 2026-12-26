#pragma once
#include "model.hpp"
#include <chrono>
#include <iomanip>
#include <ostream>
#include <string>
namespace strata::lab {
enum class Op { post, cancel, amend, market, ioc, fok };
struct Event {
    Op op;
    Order order;
};
inline Result apply(Book &book, const Event &e, std::vector<Trade> &trades) {
    trades.clear();
    auto o = e.order;
    switch (e.op) {
    case Op::cancel:
        if (!book.cancel(o.id))
            throw std::logic_error("invalid cancel in trace");
        return {};
    case Op::market:
        return book.market(o.id, o.side, o.qty, trades);
    case Op::amend:
        return book.amend(o.id, o.price, o.qty, trades);
    default:
        return book.submit(o,
                           e.op == Op::post  ? Tif::gtc
                           : e.op == Op::ioc ? Tif::ioc
                                             : Tif::fok,
                           trades);
    }
}
constexpr int warmup = 8192;
constexpr int batch = 64;
struct Trace {
    std::vector<Event> events;
    std::vector<Order> final_state;
    std::array<int, 6> counts{};
    int multi_level = 0;
};
// Prepare commands before timing. Keep a dense ID array to sample live orders
// without bias toward either end of a queue. Only passive posts can rest.
inline Trace generate(int count, unsigned seed) {
    Trace trace;
    Book shadow(4096);
    std::vector<Trade> tape;
    std::vector<Order> active;
    std::vector<std::size_t> slot(count + warmup + 1);
    std::mt19937_64 rng(seed);
    auto remove = [&](Id id) {
        auto i = slot.at(id);
        active.at(i) = active.back();
        slot[active[i].id] = i;
        active.pop_back();
    };
    auto passive = [&](Side side) {
        return Price(10000) + (side == Side::buy ? -1 : 1) * Price(1 + rng() % 128);
    };
    bool burst = false;
    Side flow = Side::buy;
    for (int i = 0; i < count + warmup; i++) {
        if (rng() % 1000 < (burst ? 65u : 12u)) {
            burst = !burst;
            flow = rng() % 2 ? Side::buy : Side::sell;
        }
        Side side = burst && rng() % 10 < 8 ? flow : (rng() % 2 ? Side::buy : Side::sell);
        unsigned pick = rng() % 100;
        Op op = pick < 45   ? Op::post
                : pick < 68 ? Op::cancel
                : pick < 80 ? Op::amend
                : pick < 90 ? Op::market
                : pick < 96 ? Op::ioc
                            : Op::fok;
        if (active.size() < 512)
            op = Op::post;
        if (active.size() >= 4096 && op == Op::post)
            op = Op::cancel;
        Order o{Id(i + 1), side, passive(side), Qty(1 + rng() % 20)};
        if (op == Op::amend || op == Op::cancel) {
            o = active[rng() % active.size()];
            if (op == Op::amend) {
                if (rng() % 2)
                    o.price = passive(o.side);
                o.qty = Qty(1 + rng() % 20);
            }
        } else if (op != Op::post) {
            o.price = 10000 + (side == Side::buy ? 1 : -1) * Price(1 + rng() % 24);
            o.qty = Qty(1 + rng() % (burst ? 72 : 20));
        }
        trace.events.push_back({op, o});
        apply(shadow, trace.events.back(), tape);
        for (auto t : tape) {
            auto &maker = active.at(slot.at(t.maker));
            if (maker.id != t.maker || maker.qty < t.qty)
                throw std::logic_error("trace ledger");
            maker.qty -= t.qty;
            if (!maker.qty)
                remove(t.maker);
        }
        if (op == Op::post) {
            slot[o.id] = active.size();
            active.push_back(o);
        }
        if (op == Op::cancel)
            remove(o.id);
        if (op == Op::amend)
            active.at(slot[o.id]) = o;
        if (i >= warmup) {
            ++trace.counts[int(op)];
            if (tape.size() > 1 && tape.front().price != tape.back().price)
                ++trace.multi_level;
        }
    }
    trace.final_state = shadow.snapshot();
    if (active.size() != trace.final_state.size())
        throw std::logic_error("ledger size");
    for (auto o : trace.final_state)
        if (active.at(slot.at(o.id)) != o)
            throw std::logic_error("ledger contents");
    return trace;
}
using Timer = std::chrono::steady_clock;
inline auto ticks(Timer::time_point a, Timer::time_point b) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count();
}
struct Probe {
    long long minimum = 0;
    int zero = 0;
};
inline Probe probe() {
    Probe r;
    for (int i = 0; i < 20000; i++) {
        auto a = Timer::now();
        auto d = ticks(a, Timer::now());
        if (!d)
            ++r.zero;
        else if (!r.minimum || d < r.minimum)
            r.minimum = d;
    }
    return r;
}
struct Run {
    double speed, p50, p99;
    std::uint64_t hash;
};
inline Run measure(const Trace &trace, bool pooled) {
    const auto n = trace.events.size() - warmup;
    if (!n || n % batch)
        throw std::invalid_argument("need complete batches");
    std::vector<long long> samples(n / batch);
    auto pass = [&](bool timed) {
        std::pmr::unsynchronized_pool_resource pool;
        Book book(4096, pooled ? &pool : std::pmr::new_delete_resource());
        std::vector<Trade> tape;
        tape.reserve(128);
        std::uint64_t h = 0;
        auto mix = [&](std::uint64_t x) { h = (h ^ x) * 1099511628211ULL; };
        auto step = [&](std::size_t i) {
            auto out = apply(book, trace.events[i], tape);
            mix(out.filled);
            mix(out.resting);
            mix(out.expired);
            for (auto t : tape) {
                mix(t.maker);
                mix(t.taker);
                mix(t.price);
                mix(t.qty);
            }
        };
        for (int i = 0; i < warmup; i++)
            step(i);
        const auto start = Timer::now();
        if (!timed) {
            for (std::size_t i = warmup; i < trace.events.size(); i++)
                step(i);
        } else
            for (std::size_t b = 0; b < samples.size(); b++) {
                auto t = Timer::now();
                for (int j = 0; j < batch; j++)
                    step(warmup + b * batch + j);
                samples[b] = ticks(t, Timer::now());
            }
        auto elapsed = ticks(start, Timer::now());
        if (elapsed <= 0 || book.snapshot() != trace.final_state)
            throw std::logic_error("replay diverged or clock stalled");
        return std::pair{h, 1e9 * n / elapsed};
    };
    auto [h, speed] = pass(false);
    if (pass(true).first != h)
        throw std::logic_error("non-reproducible replay");
    std::sort(samples.begin(), samples.end());
    auto pct = [&](double p) {
        return samples[std::size_t(std::ceil(p * samples.size())) - 1] / double(batch);
    };
    return {speed, pct(.5), pct(.99), h};
}
inline void mixed(std::ostream &out, int n) {
    if (n < 6400 || n % batch || n > 2000000)
        throw std::invalid_argument("mixed expects 6400..2000000 commands divisible by 64");
    out << "seed,allocator,commands,commands_per_second,batch_size,median_batch_mean_ns,p99_batch_"
           "mean_ns,min_positive_delta_ns,zero_pairs_of_20000,posts,cancels,amends,markets,iocs,"
           "foks,multilevel_sweeps,digest\n";
    for (unsigned i = 0; i < 6; i++) {
        unsigned seed = 271828 + i;
        auto trace = generate(n, seed);
        auto clock = probe();
        std::uint64_t first = 0;
        for (unsigned j = 0; j < 2; j++) {
            bool pool = (i + j) % 2;
            auto run = measure(trace, pool);
            if (j && run.hash != first)
                throw std::logic_error("allocator mismatch");
            first = run.hash;
            out << seed << ',' << (pool ? "pool" : "default") << ',' << n << ',' << std::fixed
                << std::setprecision(0) << run.speed << ',' << batch << ',' << std::setprecision(4)
                << run.p50 << ',' << run.p99 << ',' << clock.minimum << ',' << clock.zero;
            for (int v : trace.counts)
                out << ',' << v;
            out << ',' << trace.multi_level << ',' << run.hash << '\n';
        }
    }
}
// Coupling: reference and unbounded queues agree until a birth is suppressed.
// A rate-max(j) Poisson process dominates all births through time T.
inline double birth_bound(double mean, int k) {
    if (mean == 0)
        return 0;
    if (k <= mean)
        return 1;
    return std::exp(k - mean + k * std::log(mean / k));
}
inline void convergence(std::ostream &out) {
    out << "seconds,regime,ahead,ask,cap,fill,reference_64,gap_basis_points,reference_overflow_"
           "bound,poisson_tail_bound\n"
        << std::setprecision(16);
    for (double t : {.25, 1., 2.}) {
        Model m;
        m.horizon = t;
        m.cap = 64;
        auto ref = solve(m);
        std::vector<double> previous(m.count(), 0);
        for (int cap : {5, 6, 8, 10, 12, 16, 24, 32, 64}) {
            m.cap = cap;
            auto s = solve(m);
            for (int z : {0, 1})
                for (int a : {0, 2, 4, 8}) {
                    double p = s.at(a, 5, z).fill, target = ref.at(a, 5, z).fill;
                    auto &prev = previous[ref.m.index(a, 5, z)];
                    if (p + 1e-12 < prev || p > target + 1e-12)
                        throw std::logic_error("cap monotonicity");
                    prev = p;
                    double bound = birth_bound(
                        t * std::max(m.rates[0].join_ask, m.rates[1].join_ask), 64 - 5 + 1);
                    out << t << ',' << z << ',' << a << ",5," << cap << ',' << p << ',' << target
                        << ',' << std::max(0., target - p) * 10000 << ',' << bound << ','
                        << s.tail_bound << '\n';
                }
        }
    }
}
} // namespace strata::lab
