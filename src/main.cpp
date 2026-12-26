#include "strata/experiment.hpp"
#include "strata/model.hpp"
#include <chrono>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
using namespace strata;
namespace {
using Clock = std::chrono::steady_clock;
void study(int paths) {
    Model m;
    std::cout << "seconds,ahead,ask,regime,fill,ask_gone,timeout,d_fill_d_scale,paths,seed,mc_fill,"
                 "mc_ask_gone,mc_timeout,ci_low,ci_high,terms,tail_bound\n";
    std::cout << std::setprecision(12);
    int seed = 202700;
    for (double t : {0.25, 1., 2.}) {
        m.horizon = t;
        auto solution = solve(m);
        for (int z : {0, 1})
            for (int a : {0, 2, 4, 8})
                for (int b : {2, 5, 10}) {
                    auto p = solution.at(a, b, z);
                    ++seed;
                    std::cout << t << ',' << a << ',' << b << ',' << z << ',' << p.fill << ','
                              << p.ask_gone << ',' << p.timeout << ',' << p.gradient << ',';
                    if (t == 1 && b == 5) {
                        auto s = simulate(m, a, b, z, paths, seed);
                        double n = paths, f = s.fills / n, k = 1.95996398454, w = k * k / n;
                        double center = (f + w / 2) / (1 + w),
                               radius = k * std::sqrt((f * (1 - f) + w / 4) / n) / (1 + w);
                        std::cout << paths << ',' << seed << ',' << f << ',' << s.gone / n << ','
                                  << s.expired / n << ',' << center - radius << ','
                                  << center + radius;
                    } else
                        std::cout << "0,,,,,,";
                    std::cout << ',' << solution.terms << ',' << solution.tail_bound << '\n';
                }
    }
}
void benchmark(int count) {
    // Construct a bounded stationary workload. Each cycle posts two orders,
    // reduces one, cancels the other and takes the remaining unit.
    std::cout << "trial,commands,commands_per_second,p50_ns,p95_ns,p99_ns,p999_ns,checksum\n";
    std::vector<long long> lat(count);
    for (int trial = 0; trial < 5; trial++) {
        Book book(4096);
        std::vector<Trade> tape;
        tape.reserve(8);
        for (int i = 1; i <= 1024; i++)
            book.submit({Id(i), Side::sell, 10000 + i, 1}, Tif::gtc, tape);
        for (int i = 1; i <= 1024; i++)
            book.submit({Id(i + 1024), Side::buy, 9600 - i, 1}, Tif::gtc, tape);
        std::uint64_t checksum = 0;
        auto one = [&](int i) {
            Id id = 3000 + Id(i / 5) * 3;
            Price p = 9900 - (i / 5) % 128;
            switch (i % 5) {
            case 0:
                book.submit({id, Side::buy, p, 2}, Tif::gtc, tape);
                break;
            case 1:
                book.submit({id + 1, Side::buy, p, 1}, Tif::gtc, tape);
                break;
            case 2:
                book.amend(id, p, 1, tape);
                break;
            case 3:
                book.cancel(id + 1);
                break;
            default:
                tape.clear();
                book.market(id + 2, Side::sell, 1, tape);
                checksum += tape.at(0).maker;
            }
        };
        for (int i = 0; i < 10000; i++)
            one(i);
        auto start = Clock::now();
        for (int i = 0; i < count; i++)
            one(i);
        double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        for (int i = 0; i < count; i++) {
            auto t = Clock::now();
            one(i);
            lat[i] = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count();
        }
        if (book.snapshot().size() != 2048)
            throw std::logic_error("benchmark drift");
        std::sort(lat.begin(), lat.end());
        auto pct = [&](double p) { return lat[std::size_t(std::ceil(p * count)) - 1]; };
        std::cout << trial + 1 << ',' << std::fixed << std::setprecision(0) << count << ','
                  << count / elapsed << ',' << pct(.5) << ',' << pct(.95) << ',' << pct(.99) << ','
                  << pct(.999) << ',' << checksum << '\n';
    }
}
void replay() {
    Book b;
    std::vector<Trade> tape;
    std::string line;
    int number = 0;
    while (std::getline(std::cin, line)) {
        ++number;
        std::istringstream in(line);
        std::string op, junk, side, tif;
        if (!(in >> op) || op.starts_with('#'))
            continue;
        auto require = [&](bool ok) {
            if (!ok)
                throw std::invalid_argument("invalid command at line " + std::to_string(number));
        };
        long long id = 0, q = 0, p = 0;
        require(bool(in >> id) && id > 0);
        tape.clear();
        Result result;
        if (op == "CANCEL") {
            require(!(in >> junk) && b.cancel(id));
            std::cout << "CANCELLED " << id << '\n';
            continue;
        }
        if (op == "AMEND")
            require(bool(in >> p >> q));
        else {
            require(bool(in >> side) && (side == "B" || side == "S"));
            if (op == "MARKET")
                require(bool(in >> q));
            else
                require(op == "LIMIT" && bool(in >> p >> q >> tif) &&
                        (tif == "GTC" || tif == "IOC" || tif == "FOK"));
        }
        require(q > 0 && q <= std::numeric_limits<Qty>::max() && !(in >> junk));
        auto s = side == "B" ? Side::buy : Side::sell;
        if (op == "AMEND")
            result = b.amend(id, p, Qty(q), tape);
        else if (op == "MARKET")
            result = b.market(id, s, Qty(q), tape);
        else
            result = b.submit({Id(id), s, p, Qty(q)},
                              tif == "GTC"   ? Tif::gtc
                              : tif == "IOC" ? Tif::ioc
                                             : Tif::fok,
                              tape);
        for (auto r : tape)
            std::cout << "TRADE " << r.maker << ' ' << r.taker << ' ' << r.price << ' ' << r.qty
                      << '\n';
        std::cout << "RESULT " << id << ' ' << result.filled << ' ' << result.resting << ' '
                  << result.expired << '\n';
    }
    for (auto o : b.snapshot())
        std::cout << "OPEN " << o.id << ' ' << (o.side == Side::buy ? "B" : "S") << ' ' << o.price
                  << ' ' << o.qty << '\n';
}
} // namespace
int main(int argc, char **argv) try {
    std::string mode = argc > 1 ? argv[1] : "";
    if (argc > 3)
        throw std::invalid_argument("too many arguments");
    int n = mode == "study" ? 50000 : 500000;
    if (argc == 3) {
        std::size_t used;
        n = std::stoi(argv[2], &used);
        if (used != std::string(argv[2]).size() || n < 1 || n > 10000000)
            throw std::invalid_argument("count outside 1..10000000");
    }
    if (mode == "mixed")
        lab::mixed(std::cout, argc == 3 ? n : 256000);
    else if (mode == "depth" && argc == 2)
        lab::convergence(std::cout);
    else if (mode == "replay" && argc == 2)
        replay();
    else if (mode == "study")
        study(n);
    else if (mode == "bench" && n % 5 == 0)
        benchmark(n);
    else
        throw std::invalid_argument("usage: strata mixed [multiple of 64] | depth | replay | study "
                                    "[paths] | bench [multiple of 5]");
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
