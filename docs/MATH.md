# Probability of a fill before quote depletion

## 1. Specify the race

At time zero, post one buy unit behind $a$ unit bids at the best bid. There are $b$ units at the best ask. Stop when the tagged order fills, the ask queue first empties, or time $T$ elapses. Ask depletion ends the experiment even if a new ask would arrive immediately. No process for prices after that point is specified.

A common activity state $z$ switches in continuous time. Conditional on the current state, independent exponential clocks compete. Because the two sides share $z$, multiplying two unconditional survival probabilities would generally give a wrong answer.

| State | Sell market $s$ | Buy market $u$ | Ask birth $j$ | Each bid ahead cancels $c$ | Each ask cancels $d$ | Regime flip $f$ |
|---|---:|---:|---:|---:|---:|---:|
| Quiet | 3 | 4 | 2 | 0.35 | 0.2 | 1.1 |
| Busy | 12 | 9 | 4 | 0.65 | 0.4 | 2 |

All rates are per second. $a$ ranges from 0 to 8, $b$ from 1 to 16. There are 288 transient states and two absorbing outcomes F and D. Timeout is the remaining transient mass. Cancellations never target the tagged bid. New bids at this tick join behind it, so they cannot change the race under the assumed intensities. Improved quotes and multi-unit flow are excluded.

## 2. Construct the generator

For each state, assign the following transitions using rates from its current regime. The dimensionless scale $x$ defaults to 1.

| Destination | Rate | Boundary |
|---|---|---|
| $(a-1,b,z)$ | $x s + a c$ | When $a=0$ the sell hits F. No ahead cancellation is possible. |
| $(a,b-1,z)$ | $u + b d$ | When $b=1$ transition to D |
| $(a,b+1,z)$ | $j$ | Suppress this transition at the depth cap |
| $(a,b,1-z)$ | $f$ | Both directions use their own rate |

Set each diagonal to the negative sum of departure rates. Absorbing rows of $Q$ are zero. The cap is a modelling assumption. It suppresses replenishment and can bias fill probability downward relative to an uncapped queue. A convergence check should raise the cap before using this model for deeper queues.

## 3. Solve for every starting position

Let $g$ be the column vector with value one at F and zero elsewhere. Conditioning on the first short interval yields $v'(t)=Qv(t)$ and $v(0)=g$. Thus $v(T)=\exp(TQ)g$. Choose a constant $L$ greater than the largest exit rate, and put $P=I+Q/L$. Since $Q=L(P-I)$ and $P$ commutes with $I$,

$$
v(T)=e^{-LT}\sum_{k=0}^{\infty}\frac{(LT)^k}{k!}P^k g.
$$

Each step is a backward expectation. Read the old values of at most four neighbours and the current state. Two buffers prevent updates leaking between rows. The same recurrence propagates the D indicator and the transient indicator. For $N$ states and $K$ terms, this costs $O(KN)$ time and $O(N)$ space.

Write $w_k$ for the Poisson weights and $m=LT$. After including term $k$, all remaining weight ratios are at most $m/(k+2)$. When this is below one the omitted mass is bounded by

$$
\sum_{j>k}w_j \leq \frac{w_{k+1}}{1-m/(k+2)}.
$$

Since each probability iterate lies in [0,1], the same bound applies to probability truncation error in exact arithmetic. The implementation stops below $10^{-15}$. This does not bound floating-point roundoff, gradient error or error from the depth cap. For $m>550$ the solver refuses the input to avoid fragile forward Poisson recursion. Larger problems could use interval splitting.

## 4. Compute sensitivity without re-running the solver

Hold $L$ fixed locally. The 5% margin allows small perturbations. For $v_k=P^k g$, differentiate the recurrence using the product rule.

$$
h_0=0,\qquad h_{k+1}=Ph_k+(\partial_x P)v_k.
$$

Only the sell transition and its compensating diagonal change. If $r$ is the state reached by a sell, the source term for state $i$ is $s_z(v_k[r]-v_k[i])/L$. The same Poisson weights combine the tangent vectors. The solver checks this derivative against a centred difference with step $10^{-5}$ at all 288 transient states.

For $a=4,b=5,z=0,T=1$, $v=0.4831582$ and $\partial_x v=0.5203835$. Increasing both sell intensities by 1% changes the predicted probability by approximately $0.01(0.5203835)$, or **0.5204 percentage points**. A local derivative does not justify extrapolation to a large shock.

## 5. Independent checks

* With $a=0,b=1$ and only two market clocks, the probability of a sell arriving first by time $T$ is $s(1-e^{-(s+u)T})/(s+u)$. This follows by integrating $s e^{-(s+u)t}$.
* With only sell arrivals, a fill requires at least $a+1$ arrivals. The Poisson tail is $1-e^{-sT}\sum_{k=0}^a(sT)^k/k!$. At scale one its derivative is $sT$ times the probability of exactly $a$ arrivals.
* The simulation draws a holding time $-\log U/R$ for total rate $R$, then picks an event with probability proportional to each clock. Market orders hit the actual FIFO. Cancellations select a live ID uniformly on the chosen side. The sampler uses neither generator rows nor Poisson-series weights.
* Wilson intervals are marginal 95% binomial intervals. For observed proportion $p$, sample size $n$ and $z=1.95996$, use $(p+z^2/(2n)\pm z\sqrt{p(1-p)/n+z^2/(4n^2)})/(1+z^2/n)$. Each interval applies to one scenario. Coverage across all eight scenarios requires a separate analysis.
* Queue monotonicity follows by coupling extra orders ahead to the same stream of market arrivals and independent lifetimes. Every original order has the same cancellation clock in both systems. An extra order can consume a sell or disappear, but cannot advance the tagged bid relative to the shorter queue.

## 6. Error from limiting the ask queue

Couple both queues using the same activity state, arriving sells, buys and potential ask births. Pair the smaller queue's cancellation clocks with an equal number in the larger queue. Extra asks have their own clocks. The larger queue cannot deplete first. Holding the bid process fixed, fill probability is nondecreasing with cap. The solver checks this numerically with tolerance 1e-12.

Before the capped and unbounded models can diverge at cap 64, at least 60 arrivals must occur from an initial five asks. All ask births can be obtained by thinning a Poisson clock of rate 4/s, so a two-second horizon has dominating mean 8. For k greater than the mean m, the exponential moment bound is

$$
P(N\ge k)\le \exp(k-m+k\log(m/k)).
$$

At k=60 this is approximately 1.2013 × 10⁻³⁰, an upper bound on reference truncation due to the cap alone. It excludes numerical error and model misspecification. Poisson series truncation is recorded separately. Differences near floating-point precision should not be ranked.

