#include "strata/experiment.hpp"
#include <iostream>
#include <string>
using namespace strata;
#define CHECK(...)                                                                                 \
    do {                                                                                           \
        if (!(__VA_ARGS__))                                                                        \
            throw std::runtime_error(std::string("failed at ") + std::to_string(__LINE__) + ": " + \
                                     #__VA_ARGS__);                                                \
    } while (false)
namespace {
// Deliberately slow oracle: insertion-ordered vector, linear best-price search,
// rollback by copying for failed FOK. No shared matching algorithm or ladder.
struct Oracle {
    std::vector<Order> orders;
    std::vector<Trade> tape;
    Result submit(Order o, Tif tif) {
        auto before = orders;
        auto q = o.qty;
        auto buy = o.side == Side::buy;
        while (o.qty) {
            auto pick = orders.end();
            for (auto it = orders.begin(); it != orders.end(); ++it) {
                if (it->side == o.side || (buy ? it->price > o.price : it->price < o.price))
                    continue;
                if (pick == orders.end() ||
                    (buy ? it->price < pick->price : it->price > pick->price))
                    pick = it;
            }
            if (pick == orders.end())
                break;
            auto k = std::min(pick->qty, o.qty);
            tape.push_back({pick->id, o.id, pick->price, k});
            pick->qty -= k;
            o.qty -= k;
            if (!pick->qty)
                orders.erase(pick);
        }
        if (o.qty && tif == Tif::fok) {
            orders = std::move(before);
            tape.clear();
            return {0, 0, q};
        }
        if (o.qty && tif == Tif::gtc)
            orders.push_back(o);
        return tif == Tif::gtc ? Result{q - o.qty, o.qty, 0} : Result{q - o.qty, 0, o.qty};
    }
    std::vector<Order> sorted() const {
        auto v = orders;
        std::stable_sort(v.begin(), v.end(), [](Order a, Order b) {
            if (a.side != b.side)
                return a.side == Side::buy;
            return a.side == Side::buy ? a.price > b.price : a.price < b.price;
        });
        return v;
    }
};
void differential(int seed, std::pmr::memory_resource *resource) {
    std::mt19937 gen(seed);
    Book book(1, resource);
    Oracle ref;
    std::vector<Trade> tape;
    for (Id i = 1; i <= 25000; i++) {
        tape.clear();
        ref.tape.clear();
        Qty q = 1 + gen() % 17;
        Price p = 90 + gen() % 21;
        auto choice = gen() % 100;
        if (choice < 40 && !ref.orders.empty()) {
            auto it = ref.orders.begin() + gen() % ref.orders.size();
            auto o = *it;
            if (choice < 19) {
                CHECK(book.cancel(o.id));
                ref.orders.erase(it);
            } else {
                if (choice < 30)
                    p = o.price;
                auto result = book.amend(o.id, p, q, tape);
                if (o.price == p && o.qty >= q) {
                    it->qty = q;
                    CHECK(result == Result{0, q, 0});
                } else {
                    ref.orders.erase(it);
                    CHECK(result == ref.submit({o.id, o.side, p, q}, Tif::gtc));
                }
            }
        } else {
            Order o{i, gen() % 2 ? Side::buy : Side::sell, p, q};
            Tif t = choice < 75 ? Tif::gtc : choice < 88 ? Tif::ioc : Tif::fok;
            CHECK(book.submit(o, t, tape) == ref.submit(o, t));
        }
        CHECK(tape == ref.tape);
        CHECK(book.snapshot() == ref.sorted());
    }
}
void boundaries() {
    Book b;
    std::vector<Trade> t;
    Qty max = std::numeric_limits<Qty>::max();
    CHECK(b.market(1, Side::buy, 7, t) == Result{0, 0, 7});
    b.submit({1, Side::sell, 8, max - 1}, Tif::gtc, t);
    b.submit({2, Side::sell, 8, 5}, Tif::gtc, t);
    auto saved = b.snapshot();
    for (Order o : std::vector<Order>{{1, Side::buy, 8, 1},
                                      {0, Side::buy, 9, 1},
                                      {3, Side::sell, 0, 1},
                                      {4, Side::buy, 9, 0}}) {
        try {
            b.submit(o, Tif::gtc, t);
            CHECK(false);
        } catch (const std::invalid_argument &) {
        }
        CHECK(b.snapshot() == saved && t.empty());
    }
    CHECK(!b.cancel(777));
    CHECK(b.submit({3, Side::buy, 8, max}, Tif::fok, t) == Result{max, 0, 0});
    CHECK(t == std::vector<Trade>{{1, 3, 8, max - 1}, {2, 3, 8, 1}});
    CHECK(b.snapshot() == std::vector<Order>{{2, Side::sell, 8, 4}});
}
void analytics() {
    Model m;
    auto base = solve(m);
    double h = 1e-5;
    m.scale = 1 + h;
    auto plus = solve(m);
    m.scale = 1 - h;
    auto minus = solve(m);
    for (int i = 0; i < m.count(); ++i) {
        auto x = base.values[i];
        CHECK(std::abs(x.fill + x.ask_gone + x.timeout - 1) < 1e-12);
        CHECK(x.fill >= 0 && x.ask_gone >= 0 && x.timeout >= 0 && x.gradient >= -1e-13);
        CHECK(std::abs(x.gradient - (plus.values[i].fill - minus.values[i].fill) / (2 * h)) < 1e-8);
    }
    for (int z = 0; z < 2; z++)
        for (int b = 1; b <= m.cap; b++)
            for (int a = 1; a <= m.ahead; a++)
                CHECK(base.at(a, b, z).fill <= base.at(a - 1, b, z).fill + 1e-13);
    m.scale = 1;
    m.horizon = 0;
    CHECK(solve(m).at(1, 1).timeout == 1);
    m.horizon = 1;
    m.rates.fill({2, 3, 0, 0, 0, 0});
    CHECK(std::abs(solve(m).at(0, 1).fill - 0.4 * (1 - std::exp(-5.))) < 1e-13);
    m.rates.fill({2, 0, 0, 0, 0, 0});
    auto s = solve(m);
    double term = std::exp(-2.), cdf = 0;
    for (int a = 0; a <= m.ahead; a++) {
        cdf += term;
        CHECK(std::abs(s.at(a, 1).fill - (1 - cdf)) < 1e-13);
        CHECK(std::abs(s.at(a, 1).gradient - 2 * term) < 1e-12);
        term *= 2. / (a + 1);
    }
    m.rates.fill({0, 0, 0, 0, 0, 0});
    CHECK(solve(m).at(0, 1).timeout > 0.999999999999);
    m = Model{};
    auto mc = simulate(m, 4, 5, 0, 20000, 113);
    CHECK(mc.fills + mc.gone + mc.expired == 20000);
    CHECK(std::abs(mc.fills / 20000. - base.at(4, 5).fill) < 0.02);
}
// Block fresh PMR allocations after setup: erasing and reinserting an ID
// would require a new hash node and fail this test.
class GuardResource final : public std::pmr::memory_resource {
    void *do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (blocked)
            throw std::bad_alloc();
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }
    void do_deallocate(void *p, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource &other) const noexcept override {
        return this == &other;
    }
  public:
    bool blocked = false;
};

void same_price_priority() {
    for (auto side : {Side::buy, Side::sell}) {
        GuardResource resource;
        Book book(1, &resource);
        std::vector<Trade> tape;
        for (Id i = 1; i <= 3; ++i)
            book.submit({i, side, 100, 2}, Tif::gtc, tape);
        resource.blocked = true;
        CHECK(book.amend(2, 100, 3, tape) == Result{0, 3, 0}); // middle
        CHECK(book.snapshot() == std::vector<Order>{{1, side, 100, 2},
                                                     {3, side, 100, 2},
                                                     {2, side, 100, 3}});
        book.amend(1, 100, 4, tape); // head
        book.amend(1, 100, 5, tape); // tail
        book.amend(3, 100, 1, tape); // reduction
        book.amend(2, 100, 3, tape); // unchanged
        CHECK(tape.empty());
        CHECK(book.snapshot() == std::vector<Order>{{3, side, 100, 1},
                                                     {2, side, 100, 3},
                                                     {1, side, 100, 5}});
        auto other = side == Side::buy ? Side::sell : Side::buy;
        CHECK(book.submit({4, other, 100, 4}, Tif::fok, tape).filled == 4);
        CHECK(tape.size() == 2 && tape[0].maker == 3 && tape[1].maker == 2);
        book.amend(1, 100, 6, tape); // singleton
        CHECK(book.snapshot() == std::vector<Order>{{1, side, 100, 6}});
        CHECK(book.cancel(1) && book.snapshot().empty());
    }
}
} // namespace
int main() try {
    boundaries();
    same_price_priority();
    auto trace = lab::generate(12800, 78);
    auto other = lab::generate(12800, 78);
    CHECK(trace.final_state == other.final_state && trace.multi_level > 0);
    for (auto n : trace.counts)
        CHECK(n > 0);
    CHECK(lab::measure(trace, false).hash == lab::measure(other, true).hash);
    CHECK(lab::birth_bound(0, 1) == 0 && lab::birth_bound(8, 60) < 2e-30);
    Model depth;
    depth.cap = 5;
    auto low = solve(depth);
    depth.cap = 64;
    auto high = solve(depth);
    CHECK(high.at(4, 5).fill > low.at(4, 5).fill);
    for (auto &r : depth.rates)
        r.join_ask = 0;
    auto no_birth = solve(depth);
    depth.cap = 5;
    CHECK(std::abs(no_birth.at(4, 5).fill - solve(depth).at(4, 5).fill) < 1e-12);
    std::pmr::unsynchronized_pool_resource pool;
    for (int seed : {7, 42, 2718, 2027}) {
        differential(seed, std::pmr::new_delete_resource());
        differential(seed, &pool);
    }
    std::cout << "PASS: boundary cases and 100000 differential commands per allocator\n";
    analytics();
    std::cout << "PASS: probability mass, monotonicity, two analytic limits, 288 sensitivities, "
                 "Monte Carlo\n";
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
