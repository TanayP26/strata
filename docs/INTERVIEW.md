# How to make this project yours

This is an AI-generated starting implementation. Before claiming ownership, reproduce the results, make a substantive change you understand and document your contribution. Keep your own machine details and raw CSVs. Be ready to explain which parts you wrote, changed and verified.

## First walkthrough

1. Read examples/session.txt and predict the tape before opening expected.txt. Order 1 initially has priority. Increasing its size puts order 2 ahead of it. Order 4 needs 14 units but only 13 are available. Its failure must leave both levels intact.
2. Follow the execution path from submit to unlink. Draw the arena before and after cancelling a middle order. A slot can move in memory during vector growth, so the links store indices. The hash table and price maps can still allocate.
3. Reproduce the quiet 4-ahead case. With five asks the initial sell, ahead cancellation, ask depletion, ask arrival and switching rates are 3, 1.4, 5, 2 and 1.1 per second. Their sum is 12.5. The mean time to the first event is 80 ms. The probability this event advances the bid by one place is 4.4/12.5, or 35.2%. This differs from the chance of filling by one second.
4. Change only the sell scale from 1 to 1.01 and compare the computed result with the derivative approximation in MATH.md.
5. Read tests/test.cpp before optimizing. Try breaking same-price reduction priority in a throwaway copy and confirm that the oracle catches it.

## Questions worth answering at a whiteboard

**Why does the FOK check need a 64-bit total?** Multiple valid 32-bit orders can overflow a 32-bit level counter. The boundary test accumulates more than UINT32_MAX, then executes an order of exactly UINT32_MAX.

**Why a single writer?** Matching needs an explicit event order. A single writer gives deterministic replay without locks in the matching path. A concurrent feed would need a sequencer and a backpressure policy. This project does not measure a concurrent feed.

**What happens if the engine restarts?** The example command stream replays deterministically. Durable logging, snapshots with sequence numbers and exactly-once recovery would need additional design.

**Why can throughput exceed the reciprocal of reported latency?** Per-command timer reads cost time, throughput uses one timer for the batch, and a percentile is not a mean. Inspect the two loops in main.cpp.

**Why isn't a fill a profit?** No post-fill price dynamics, adverse selection costs, fees or inventory risk enter the model.

## A strong first independent extension

V2 now includes the cap sweep and a mixed workload. Extend the experiment by varying ask replenishment rates. Before running it, predict the direction of the change in the minimum qualifying cap. Explain the result with coupled queues and recompute the Poisson bound. Record your own measurements, test cases and code changes.

## Conditional CV wording

Use only after reproducing the project and adapting the statements to reflect your own work. Replace measurements with those you verify. Describe AI assistance honestly if asked.

**Strata | C++20, event-driven simulation, numerical methods**

- Validated a price-time matching engine against a vector-based reference implementation across 100,000 randomized commands, checking executions and queue state after each command.
- Evaluated a 288-state queue model against 400,000 simulated paths. The maximum fill-probability gap across eight settings was 0.211 percentage points.
- Checked analytic fill sensitivities against central finite differences across all transient states.

Only include the benchmark with the words “synthetic in-memory benchmark” and the exact workload. The more interesting claim is how you verified correctness.
