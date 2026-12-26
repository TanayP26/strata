#include "strata/book.hpp"
#include <chrono>
#include <iostream>
#include <random>

using namespace strata;
namespace {
constexpr int orders = 4096, count = 262144;
struct Run {
    double ns;
    std::vector<Order> state;
};

template<bool reuse>
Run measure(const std::vector<Order>& updates) {
    Book book(orders);
    std::vector<Trade> tape;
    for (int i = 0; i < orders; ++i)
        book.submit({Id(i+1), Side::buy, 100 + i % 64, 1}, Tif::gtc, tape);

    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    for (auto o : updates) {
        if constexpr (reuse) {
            book.amend(o.id, o.price, o.qty, tape);
        } else {
            // The generator already knows the side, so this baseline skips
            // the side lookup that the original amend implementation needed.
            if (!book.cancel(o.id))
                throw std::logic_error("missing order");
            book.submit(o, Tif::gtc, tape);
        }
    }
    auto elapsed = Clock::now() - start;
    if (!tape.empty())
        throw std::logic_error("unexpected trade");
    return {std::chrono::duration<double, std::nano>(elapsed).count()/updates.size(),
            book.snapshot()};
}
} // namespace

int main() {
    std::cout << "seed,first,commands,cancel_submit_ns,amend_ns,ratio,orders_checked\n";
    for (unsigned seed = 100; seed < 112; ++seed) {
        std::mt19937 rng(seed);
        std::vector<Qty> sizes(orders, 1);
        std::vector<Order> updates;
        updates.reserve(count);
        for (int j = 0; j < count; ++j) {
            auto i = rng() % orders;
            updates.push_back({i + 1, Side::buy, 100 + Price(i % 64), ++sizes[i]});
        }
        Run baseline, fast;
        if (seed % 2) {
            fast = measure<true>(updates);
            baseline = measure<false>(updates);
        } else {
            baseline = measure<false>(updates);
            fast = measure<true>(updates);
        }
        if (baseline.state != fast.state || fast.state.size() != orders)
            throw std::logic_error("FIFO or quantity mismatch");
        std::cout << seed << ',' << (seed % 2 ? "amend" : "cancel_submit") << ','
                  << count << ',' << baseline.ns << ',' << fast.ns << ','
                  << baseline.ns / fast.ns << ',' << fast.state.size() << '\n';
    }
}
