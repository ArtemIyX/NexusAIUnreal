---
title: Unit, Property-Based and Fuzz Tests (L0)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 15-testing-quality/test-strategy.md
  - 01-core-runtime/condition-vm.md
  - 01-core-runtime/reservations-and-leases.md
  - 01-core-runtime/tickets.md
related-adrs: []
---

# Unit, Property-Based and Fuzz Tests (L0)

## Purpose

Prove that the building blocks of the AI layer are correct for **all** inputs in their declared domain, not only hand-picked examples. L0 is the cheapest, fastest and most important level: if invariants hold here, higher levels can focus on behaviour.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Unit tests for pure functions | Behaviour quality (L2/L3) |
| Property tests for invariants with random generators | Performance (L4 / perf gates) |
| Fuzzing of cooked binaries, mod data, event streams | |

## Concepts

### Unit tests (examples)

| Area | What is tested |
|---|---|
| Condition VM | Every opcode, stack underflow protection, explain mode output |
| LUT curves | Sampling, clamping, monotonic curves stay monotonic after baking |
| Sound | dB attenuation, portal table lookups, speed-of-sound arrival time |
| Terrain horizon | Hidden/visible classification vs brute-force reference |
| Particle filter | Predict along nav graph, likelihood updates, resampling, reinjection |
| Aim model | Convergence curve, OU wander statistics, recoil compensation |
| HFSM runtime | Transition priority, enter/exit order, completion bubbling, cooldowns |
| HTN planner | Decomposition order, backtracking, method commitment comparison |
| Utility | Compensation formula, bucket selection, inertia/switch margin |
| TQS | Each test function on known candidate buffers |

### Property-based tests

Random generators produce programs, world states, event streams and operation sequences; the test asserts an **invariant** for every sample. On failure the framework **shrinks** the input to a minimal counterexample and prints the seed.

```cpp
// Sketch
PROPERTY_TEST(Reservations_NeverDoubleClaimed, (FRandomOps Ops /* claim/renew/release/expire from N threads */))
{
    FReservationTable T;
    RunConcurrently(Ops, T);
    for (auto& Slot : T.Slots()) CHECK(Slot.ClaimantCount() <= Slot.MaxClaimants());
    CHECK(T.LeakedClaims(/*owners alive*/) == 0);
}

PROPERTY_TEST(Hfsm_ExitAlwaysBalancesEnter, (FRandomProgram P, FRandomEventStream Ev))
{
    FHfsmHarness H(P);  H.Run(Ev, /*ticks*/ 5000);
    CHECK(H.EnterCount() == H.ExitCount() + H.ActiveTaskCount());
    CHECK(H.OpenTickets() == 0 && H.OpenReservations() == H.ActiveReservationsExpected());
}

PROPERTY_TEST(Utility_ScoresBounded, (FRandomBlackboard BB, FCookedProfile Prof))
{
    for (auto S : EvaluateAll(Prof, BB)) CHECK(S >= 0.f && S <= 1.f && FMath::IsFinite(S));
}

PROPERTY_TEST(Htn_TerminatesWithinBudget, (FRandomWorldState WS, FCookedDomain D))
{
    auto R = Plan(D, WS);
    CHECK(R.Steps <= D.Budget);  CHECK(R.Plan.IsValid() || R.UsedFallback);
}
```

### Core invariant catalogue

| Invariant | System |
|---|---|
| No reservation over capacity; no leaked claim after owner death/exit | Reservations |
| Every allocated ticket is released exactly once; generation guards stale access | Tickets |
| Enter/Exit balanced; Exit releases tickets, reservations, hands, lean | HFSM + verbs |
| Utility scores finite and in [0,1]; selection always returns an option (fallback) | Utility |
| Planner terminates within budget; fallback used when nothing applies | HTN |
| Hard constraints never violated for any weights in declared ranges | Utility/TQS/HTN |
| Aimed fire only with a visible point tested within window | Aim |
| Particle weights finite, normalized; reinjection on collapse | Beliefs |
| Brain code never reads truth fields | Belief API (compile-time + runtime guard) |
| Merge order of command buffers deterministic | Commands |
| Snapshot rows sorted by entity id | Snapshot |
| Escape query returns within 2 ticks or fallback | TQS emergency |
| Total adaptation modifiers ≤ budget | Learning |

### Fuzzing

| Target | Input | Expectation |
|---|---|---|
| Cooked binary loader | Mutated `.aihfsm`, `.aihtn`, `.aitqs`, `.aiutility` | Rejected with error or loaded safely; never crash/UB |
| Mod data layering | Random override/injection sets | Validation errors, never partial corrupted state |
| Condition VM | Random bytecode | Verifier rejects invalid; valid runs bounded |
| Stimulus intake | Random event streams (bursts, NaNs, extreme dB) | Clamped, coalesced, bounded inbox |
| Script sandbox | Random/hostile scripts | Time/memory limits enforced, no escape from API |

Fuzzers run nightly with sanitizers (ASan, UBSan, TSan for concurrent structures).

## Data

- Generators: `FRandomProgram`, `FRandomDomain`, `FRandomWorldState`, `FRandomBlackboard`, `FRandomEventStream`, `FRandomOps`.
- Generators respect **declared ranges** from cooked schemas, plus an "out of range" mode for validation tests.
- Corpus for fuzzers stored in repo; crashes minimized and added as regression tests.

## Runtime

- Property tests: 1,000 samples on MR, 100,000 nightly.
- Shrinking enabled; failing seeds logged.

## Interfaces

- Test framework: in-house macros over a standard C++ test runner (no UE dependency for `AICore` tests).
- Generators are reusable by sensitivity sweeps.

## Parameters

| Parameter | MR | Nightly |
|---|---|---|
| Property samples | 1,000 | 100,000 |
| Fuzz time per target | — | 10 min |
| Sanitizers | ASan | ASan, UBSan, TSan |

## Budgets

L0 total < 2 minutes on MR.

## Failure modes & fallbacks

Failures produce seed + minimal counterexample; fixing requires adding the counterexample as a permanent unit test.

## Debugging

Shrunk counterexamples print as readable fixtures (e.g. HFSM program in text form).

## Tests & KPIs

Coverage of invariant catalogue (target 100% of listed invariants have a property test); fuzz crash count (target 0 open).

## Modding

Mod validation uses the same verifier and loaders that are fuzzed.

## Open questions

- Choice of property testing library vs in-house (in-house likely for UE build integration).

## See also

- [test-strategy.md](test-strategy.md), [headless-sim-and-mock-ports.md](headless-sim-and-mock-ports.md)
