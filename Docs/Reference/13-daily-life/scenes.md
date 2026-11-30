---
title: Scenes (multi-actor activities)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [activities-and-smart-objects.md]
related-adrs: [adr-0002-statetree-editor-custom-runtime]
---

# Scenes

## Purpose

Scenes are **role-based group activities**: one plays guitar, others listen; storyteller and audience; 2–4
card players; shift handover; communal meal; drinking round; military drill.

## Responsibilities / Non-goals

**Responsibilities**: scene host coordination, role filling, shared scene clock and events, start/end rules,
graceful degradation when participants leave.

**Non-goals**: single-actor activities.

## Concepts

- **Scene host**: usually a smart object (campfire, table) running a tiny coordinator.
- **Starter role**: a participant whose start makes the scene joinable (guitarist).
- **Joinable bonus**: utility bonus for nearby agents ("music nearby", friends present).
- **Scene clock**: shared timeline with events (song start/end, story beat, card round, win/lose).

## Data

```cpp
// Sketch
struct FSceneDef {
    FName Id;
    TArray<FActivityRole> Roles;          // e.g. Player(1), Listener(0–5)
    uint8 MinParticipants;
    FName StarterRole;
    TArray<FSceneBeat> Beats;             // timed or random beats → events to role subtrees
    FFloatRange Duration;
    TArray<FSocialEffect> OnEndEffects;
};
struct FSceneInstance {
    FName Def; uint32 Host; uint64 StartTime; uint16 BeatIndex;
    TArray<FSceneParticipant> Participants; ESceneState State;   // Forming, Running, Ending
};
```

## Runtime

1. Starter claims starter slot → instance `Forming`; scene advertises joinable roles.
2. Agents choosing leisure see `SceneJoinable` consideration; claim role slots.
3. `MinParticipants` reached → `Running`; scene clock emits beats → role subtrees `WaitSceneEvent` react
   (clapping, laughter, singing, playing cards).
4. Ends on duration, participants < min, or interrupt → `Ending`; on-end effects applied; slots released.
5. Stories may reference **real episodes** from memory (ties to barks later).

### Examples

| Scene | Roles | Beats |
|---|---|---|
| Guitar | Player 1, Listeners 0–5 | Song start/end, requests, sing-along |
| Story | Storyteller 1, Audience 1–4 | Laughter beats, reactions |
| Cards | Players 2–4 | Rounds, win/lose → social effects, possible argument |
| Shift handover | Outgoing, Incoming | Greeting, report, leave |
| Communal meal | Cook 1, Diners N | Serve, eat, chat |

### Scene coordinator tick (Sketch)

```cpp
// Sketch
void FSceneCoordinator::Tick(FSceneInstance& S, uint64 Now)
{
    switch (S.State) {
    case ESceneState::Forming:
        if (S.Participants.Num() >= Def(S).MinParticipants) { S.State = ESceneState::Running; S.StartTime = Now; }
        else if (Now - S.CreatedAt > FormingTimeoutMs) EndScene(S, EEndReason::NeverFormed);
        break;
    case ESceneState::Running:
        while (S.BeatIndex < Def(S).Beats.Num() && Def(S).Beats[S.BeatIndex].At <= Now - S.StartTime)
            Broadcast(S, Def(S).Beats[S.BeatIndex++].Event);          // → WaitSceneEvent in role subtrees
        if (S.Participants.Num() < Def(S).MinParticipants || Now - S.StartTime > S.Duration)
            EndScene(S, EEndReason::Normal);
        break;
    default: break;
    }
}
```

## Interfaces

| Direction | Interface |
|---|---|
| In | Activity assignment, slot reservations, interrupts |
| Out | Scene events to role subtrees, social effects |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| `JoinableBonus` | 0.3 | 0–1 | utility |
| `FormingTimeout` | 60 | 10–300 | s |

## Budgets

- Scene coordinator ≤ 3 µs per tick per scene.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Never reaches min | `FormingTimeout` → starter continues solo variant or leaves |
| Participant interrupted | Scene continues if ≥ min, else ends gracefully |

## Debugging

- Scene panel: state, roles filled, beat timeline, participants.

## Tests & KPIs

- Scenes start only with min roles; clean end on leave; no orphaned slot reservations.
- KPI: scene formation rate, average participants.

## Modding

Scenes are data + role subtrees.

## Open questions

- Cross-faction scenes (neutral hubs) allowed?

## See also

- `activities-and-smart-objects.md`, `interrupts-and-resume.md`
