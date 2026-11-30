---
title: HFSM runtime
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../../01-core-runtime/tickets.md, ../../01-core-runtime/condition-vm.md, statetree-authoring.md, verbs.md]
related-adrs: [adr-0002]
---

# HFSM runtime

## Purpose

The custom execution runtime for behaviour programs authored in the UE StateTree editor and cooked to a flat binary. It runs on the AI thread at 60 Hz, without UObjects, batched by program, and integrates natively with async port tickets.

## Responsibilities / Non-goals

- **Responsible for:** state/transition semantics, task (verb) ticking, memory layout, event handling, utility-driven child selection, completion bubbling, Exit guarantees, trace.
- **Not responsible for:** deciding the squad plan (HTN), scoring (utility), physical execution (ECS).

## Concepts

- **Program:** cooked tree (states, transitions, tasks, considerations, bytecode, params).
- **Active path:** root → leaf states currently active (max depth 8).
- **Task:** instance of a **verb** with cooked params and per-agent memory.
- **Event bits:** `Damaged`, `HeardGunfire`, `UnderFire`, `GrenadeNear`, `JobAssigned`, `TicketReady`, `Reselect`, ...

### Semantics (designer contract)

1. **All states on the active path tick their tasks**, parent first. A parent's `AimAtThreat` keeps running while children choose movement.
2. **Transitions are collected along the whole active path.** Highest priority wins; tie → shallowest state (parent interrupts preempt children).
3. **Completion:** a state completes when its tasks complete (policy Any/All). `OnSucceeded` / `OnFailed` bubble up until a transition handles them.
4. **State change:** exit from leaf up to the common ancestor (calls verb `Exit`), then enter from that ancestor down to the target, then **select** a leaf (FirstValid / Utility / WeightedRandom).
5. **Exit always runs** — releases tickets, reservations, props, restores hands and stance policy.
6. **Cooldowns** on transitions prevent A↔B oscillation.
7. An agent **waiting on a ticket** with no pending events is skipped (near-zero cost).

## Data

```cpp
// Sketch — cooked format (see 14-tools/cooker-and-binary-formats.md)
struct FHfsmState {
    uint16 Parent, FirstChild, NumChildren;
    uint16 FirstTask, NumTasks;
    uint16 FirstTransition, NumTransitions;
    uint16 FirstConsideration, NumConsiderations;
    uint32 EnterCondition;          // bytecode offset
    uint8  Selection;               // FirstValid | Utility | WeightedRandom
    uint8  Completion;              // AnyTask | AllTasks
    uint16 Depth;
    uint32 MemoryOffset;
};
struct FHfsmTransition {
    uint8  Trigger;                 // OnTick | OnEvent | OnSucceeded | OnFailed | OnCompleted
    uint8  Priority;
    uint32 EventMask, Condition;
    uint16 Target;                  // state | Succeeded | Failed | Parent
    uint16 CooldownTicks;
};
struct FHfsmTask { uint16 VerbId, ParamSize; uint32 ParamOffset, MemoryOffset; };

struct FHfsmAgentState {            // per agent, SoA pool grouped by program
    uint16  ActivePath[8]; uint8 Depth;
    uint32  PendingEvents;
    uint32  CompletionFlags;
    FTicket WaitTicket;
    uint64  TaskDoneMask;
    uint8*  TaskMemory;             // AgentMemorySize bytes
    uint16  CooldownUntil[NumCooledTransitions];
};
```

**Memory layout:** a state's task memory follows its parent's. Siblings share (union) because only one path is active. `AgentMemorySize = max path memory`; the cooker fails if over budget.

## Runtime

```cpp
// Sketch
void FHfsmRuntime::TickGroup(const FHfsmProgram& Prog, TArrayView<uint32> Agents, FTickEnv& Env)
{
    for (uint32 A : Agents) {
        FHfsmAgentState& S = State(A);
        FVerbCtx C = Env.MakeCtx(A);
        if (S.WaitTicket.IsValid() && !Env.Tickets.IsReady(S.WaitTicket) && S.PendingEvents == 0) continue;
        S.WaitTicket = {};

        // 1) best transition along active path
        const FHfsmTransition* Best = nullptr; int BestDepth = 0;
        for (int d = 0; d < S.Depth; ++d)
            for (const FHfsmTransition& T : Prog.TransitionsOf(S.ActivePath[d])) {
                if (!TriggerMatches(T, S, d) || S.OnCooldown(T)) continue;
                if (T.Condition && !Vm.EvalBool(Prog, T.Condition, C)) continue;
                if (!Best || T.Priority > Best->Priority) { Best = &T; BestDepth = d; }
            }
        S.PendingEvents = 0; S.CompletionFlags = 0;

        // 2) exit to common ancestor, enter + select
        if (Best) {
            const uint16 Target = ResolveTarget(Prog, *Best, S, BestDepth);
            const int Common = CommonAncestorDepth(Prog, S, Target);
            ExitTo(Prog, S, C, Common, EExitReason::Transition);
            EnterAndSelect(Prog, S, C, Target);
            S.StartCooldown(*Best);
            C.Trace.Transition(*Best, Target);
        }

        // 3) tick tasks along path
        for (int d = 0; d < S.Depth; ++d) {
            const FHfsmState& St = Prog.States[S.ActivePath[d]];
            bool AllDone = St.NumTasks > 0, AnyDone = false, AnyFail = false;
            for (int t = 0; t < St.NumTasks; ++t) {
                if (S.TaskDone(d, t)) { AnyDone = true; continue; }
                const FHfsmTask& Tk = Prog.Tasks[St.FirstTask + t];
                const EVerbStatus R = Verbs[Tk.VerbId].Tick(C, Prog.Param(Tk), S.Mem(St, Tk));
                if (R == EVerbStatus::Running) AllDone = false;
                else { S.MarkTaskDone(d, t); AnyDone = true; AnyFail |= (R == EVerbStatus::Failed); }
            }
            if (AnyFail) S.CompletionFlags |= Failed(d);
            else if (St.Completion == AllTasks ? AllDone : AnyDone) S.CompletionFlags |= Succeeded(d);
        }
    }
}
```

### Utility selection

Parents with `Selection = Utility` select children via the utility evaluator (`../utility/utility-ai.md`). An internal `OnTick(Reselect)` transition fires every N ticks (staggered) or on interrupt events; a different winner triggers the normal exit/enter.

### Tick grouping and threading

- Agents running the same program tick together (cache-friendly).
- Groups can run in parallel-for on the server (deterministic merge of command buffers by agent ID).
- Far tier runs a separate smaller program with coarse verbs.

### LOD and intent mapping

The persisted brain state is **intent** (goal, job, plan step), not the active path. On promotion the runtime enters the program at the state mapped from intent (cooked `IntentStateMap`).

## Interfaces

| In | Out |
|---|---|
| Event bits, blackboard, ticket results, utility choices | Commands, ticket submissions, reservations, trace records |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Max active depth | 8 | 4–12 |
| Reselect interval | 0.15 s (≈7 Hz) | 0.1–0.5 s |
| Default transition cooldown | 0 | 0–120 ticks |
| Agent memory budget | 2 KB | 0.5–8 KB |

## Budgets

≤ 12 µs per near agent per tick average (≈1.2 ms for 100 near agents).

## Failure modes & fallbacks

| Problem | Handling |
|---|---|
| Unknown verb at load | Program rejected (verb registry hash mismatch) |
| Leaf without tasks | Cook error |
| Uncooled A↔B cycle | Cook warning; oscillation detector at runtime |
| Verb throws/asserts | Dev: break + trace; shipping: verb Failed |
| Stale entity handle in params/blackboard | Verb fails gracefully, OnFailed transition |

## Debugging

- Active path, transitions with reason (condition explain mode), verb statuses, pending tickets with age.
- Live highlight in StateTree editor via cooked debug table (state index → editor GUID).
- Trace records: `Transition`, `VerbStatus`, `TicketSubmit/Done`.

## Tests & KPIs

- Property: Enter/Exit balanced; open tickets = 0 after random event streams and interruptions; reservations released.
- Golden: transition priority and tie-break order; completion bubbling.
- KPI: transitions per minute, oscillation detector count, average agent memory.

## Modding

Mods author subtrees from existing verbs and conditions; program cooked and validated against verb registry hash.

## Open questions

- Should leaf completion bubbling use explicit "Completed" transitions only (current) or implicit return to parent selection.

## See also

`statetree-authoring.md`, `verbs.md`, `verb-catalogue.md`, `../utility/utility-ai.md`, `../../01-core-runtime/tickets.md`
