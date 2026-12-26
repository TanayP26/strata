# Strata

A C++20 limit order book simulator for studying execution priority, memory allocation and the probability of a resting bid filling before the best ask disappears.

The [matching engine](include/strata/book.hpp) keeps a FIFO queue at each price and indexes live orders by ID. Reducing an order at the same price preserves its position. Increasing its size sends it to the back of the queue. The [example session](examples/session.txt) exercises that rule, a rejected fill-or-kill order and a market order that crosses two price levels. Compare the [expected trades](examples/expected.txt) with the replay output.

## Run the experiments

Install GCC with C++20 support, CMake 3.20 or later, Ninja and Python 3.9 or later. From the repository root on Windows with MSYS2 UCRT64, run

```powershell
python tools/run.py
```

On Linux use `python3 tools/run.py`. The script builds in Release mode, runs CTest, checks the example trades and saves CSVs, compiler information and an offline dashboard under `runs/<timestamp>/`. Open `Strata_local_v2.html` from that directory for the new results.

To inspect the recorded run, download [Strata_v2.html](Strata_v2.html) and open it locally. Regenerate it from the two tracked CSVs with `python tools/v2.py`.

## Allocator benchmark

The [benchmark](include/strata/experiment.hpp) replays six seeded synthetic streams, each with 8,192 warm-up commands and 256,000 measured commands. Each pair uses the same indexed arena for orders. Only the price maps and the live-order hash table switch between `std::pmr::new_delete_resource` and `std::pmr::unsynchronized_pool_resource`. The first allocator alternates across seeds. Both runs must agree on trade digests and final order queues.

[Windows measurements](results/mixed.csv) on an Intel Core i7-14700HX with GCC 16.2.0, MSYS2 UCRT64, Release build. Each cell gives the median across six seeds.

| Metric | Default | Pool |
|---|---:|---:|
| Commands per second | 9,999,184 | 10,306,946 |
| Median batch mean (ns/command) | 101.56 | 92.97 |
| 99th percentile of batch means (ns/command) | 136.72 | 125.78 |

The pool achieved higher throughput on all six streams. The ratio of medians gives a 3.08% improvement on this machine. Six synthetic streams give limited evidence about other machines or historical market data.

Throughput includes dispatch, matching, trade recording and digest updates. Input generation, networking and storage are excluded. The smallest positive clock step observed was 100 ns. A separate pass times groups of 64 commands, so the percentiles describe batch averages. Individual order latency can vary within a batch.

## Queue-depth sensitivity

The [continuous-time Markov model](include/strata/model.hpp) estimates the probability that a tagged bid fills before ask depletion and a deadline. It uses synthetic arrival rates independent of the allocator benchmark. A finite ask queue limits the number of states but can make depletion too likely.

Starting with five asks, the [depth sweep](results/depth.csv) compares nine caps across four bid positions, two activity regimes and three deadlines. The largest gap from the cap-64 reference falls from 3.465 basis points at cap 8 to 0.06454 at cap 10. **10 was the smallest tested cap within 0.1 basis points across all 24 scenarios.** Cap 9 was skipped. The threshold depends on the rates and deadlines.

The [mathematical notes](docs/MATH.md) derive the solver, sensitivity equations and reference error bound. The [tests](tests/test.cpp) check analytical limits and simulation results, and compare the matching engine against a simpler reference implementation on 100,000 commands per allocator.
