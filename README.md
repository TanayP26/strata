# Strata v2
## Performance Engineering and Market Microstructure Research

**When does more memory help?** The first experiment replays identical order flow through two C++ allocators. The second measures how much a finite ask queue changes the chance that a resting bid trades before the quote disappears. The experiments answer separate questions. The mixed trace does not calibrate the stochastic model.

[Interactive sample](Strata_v2.html) · [Experiment code](include/strata/experiment.hpp) · [Matching engine](include/strata/book.hpp) · [Queue model](include/strata/model.hpp) · [Derivation](docs/MATH.md)

## Reproduce in one command

Extract the folder separately from v1. From the directory containing CMakeLists.txt run the following with Python 3.9+, GCC supporting C++20, CMake 3.20+ and Ninja.

~~~powershell
python tools/run.py
~~~

On Linux use python3. The script accepts paths containing spaces. On Windows it prepends C:/msys64/ucrt64/bin to its process PATH when available. It builds a release executable, runs four tests, compares the example tape, measures six paired traces, evaluates the queue model and writes a fresh timestamped directory under runs. Open Strata_local_v2.html inside that directory. Local runs never replace the sample data. The checked-in Strata_v2.html shows the bundled Linux run only. The Windows runner targets MSYS2 UCRT64 but was tested on Linux only.

For manual operation after building, use these PowerShell commands.

~~~powershell
.\build-v2\strata.exe mixed 256000
.\build-v2\strata.exe depth
~~~

The first argument after mixed is the measured command count per seed, from 6,400 through 2,000,000 and divisible by 64. The depth command takes no arguments. Both emit CSV. The previous replay, study and bench commands are retained. [V1 notes](V1.md), Strata.html and results/bench.csv, study.csv and tests.txt describe the historical baseline only. Use tools/v2.py for the v2 report. No network services, financial accounts or market data are required.

## Experiment A · Does pooling help?

A 64-bit Mersenne Twister drives six reproducible streams. Each starts with 8,192 warm-up events followed by 256,000 measured commands. Buy and sell limit prices sit on opposite sides of a fixed centre. Each command switches from ordinary to burst activity with probability 0.012 or leaves a burst with probability 0.065. In a burst a side is favoured and aggressive quantity can rise to 72 units. There is no exchange timestamp model.

Nominal weights are 45% passive limit, 23% cancel, 12% amend, 10% market, 6% IOC and 4% FOK. Below 512 live orders the generator replenishes. At 4,096 it substitutes a cancel for a post. Actual counts and multi-level executions appear in [mixed.csv](results/mixed.csv). A shadow book and a dense ledger produce valid commands outside the timed region. This bounded synthetic trace cannot establish behaviour on a historical feed.

Both variants use the same indexed order arena. Only the ordered price maps and ID hash table change allocation policy. The default uses std::pmr::new_delete_resource. Its challenger uses std::pmr::unsynchronized_pool_resource owned by one writer. Allocation policy alternates first position across seeds. A fresh book is built for each timing pass. Final snapshots must agree with the generator. A rolling digest includes fills, expiries and individual trades, and must match across passes and policies. It is a regression indicator. The independent vector oracle checks correctness separately.

| Sample from GCC 14.2, Linux x86-64 | Default | Pool |
|---|---:|---:|
| Median throughput across six seeds | 6.25 M commands/s | 5.63 M commands/s |
| Faster in paired throughput measurements | 4 | 2 |

The default remains the baseline. Six traces on a shared host cannot establish which policy will win on a different machine. CPU affinity and clock speed were uncontrolled. Repeat on the same machine with quiet background load. The v1 five-command loop does less work and has different cache behaviour, so comparing the two headline speeds would be misleading.

### Timing protocol

The clock probe records 20,000 consecutive read pairs before each pair of runs. It reports zero deltas and the smallest positive delta observed in integer nanoseconds. Zero in the minimum column means no positive delta was observed. This measures the effective read behaviour under the current load, not the exact hardware resolution.

Throughput is one continuous pass including command dispatch, matching, trade output to a reused buffer and digest updates. A second pass measures consecutive non-overlapping groups of 64 commands. The timer cost is spread across the group without subtracting an assumed overhead. Sort the batch durations and divide each nearest-rank percentile by 64. The resulting p99 is the 99th percentile of batch averages. It cannot identify the slowest individual orders. Network, input generation, storage and snapshot checks are outside timing.

## Experiment B · How much depth is enough?

For each combination of 0, 2, 4 or 8 bids ahead, quiet or busy initial activity, and a 0.25, 1 or 2 second deadline, start at five asks. Compare caps 5, 6, 8, 10, 12, 16, 24, 32 and 64. Each cap suppresses births at its upper boundary. A basis point is 0.0001 in probability units.

| Cap | Maximum absolute gap to cap 64, bp |
|---|---:|
| 5 | 466.97413 |
| 8 | 3.46508 |
| 10 | 0.06454 |
| 12 | 0.00080 |
| 16 | below 0.000001 |

Cap 10 is the **smallest tested cap** satisfying a 0.1 bp tolerance across this grid. Cap 9 was not measured. The original cap 16 is conservative for these rates. See all [216 comparisons](results/depth.csv).

### Why the reference is credible

Couple both queues using the same activity state, arriving sells, buys and potential ask births. Pair the smaller queue's cancellation clocks with an equal number in the larger queue. Extra asks have their own clocks. The larger queue cannot deplete first. Holding the bid process fixed, fill probability is nondecreasing with cap. The solver checks this numerically with tolerance 1e-12.

Before the capped and unbounded models can diverge at cap 64, at least 60 arrivals must occur from an initial five asks. All ask births can be obtained by thinning a Poisson clock of rate 4/s, so a two-second horizon has dominating mean 8. For k greater than the mean m, the exponential moment bound is

$$
P(N\ge k)\le \exp(k-m+k\log(m/k)).
$$

At k=60 this is approximately 1.2013 × 10⁻³⁰, an upper bound on reference truncation due to the cap alone. It excludes numerical error and model misspecification. Poisson series truncation is recorded separately. Differences near floating-point precision should not be ranked.

## Verification and next work

Release and ASan/UBSan runs passed the four CTest cases on Linux. Leak detection was disabled under tracing. Tests include 100,000 identical differential commands per allocator, a no-birth limit, convergence and mixed-trace replays. GitHub Actions configuration is included. No remote workflow was run.

For an independent extension, predict which regime is more sensitive to replenishment, then change both ask arrival rates by a factor of two. Recompute the reference bound and threshold. The bundled dashboard text assumes the default experiment, so update its assumptions before using changed rates. Report the result even if it contradicts the hypothesis. Document the generated starting code and the changes you personally made.
