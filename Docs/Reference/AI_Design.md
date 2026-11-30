# AI System Design — Open-World Realistic FPS

Target: sandbox open-world, procedurally generated, STALKER / GAMMA / Tarkov-style realism.
Engine: Unreal Engine with custom physics (Box3D), custom navigation (Recast-based), custom ECS (Flecs),
custom movement, weapons, inventory, replication, animation.

Status: design draft. UE API names (StateTree editor internals) are approximate for UE 5.4–5.6 and must be verified per engine version.

---

## Contents

1. [Core principle: brain separated from body](#1-core-principle-brain-separated-from-body)
2. [Decision architecture](#2-decision-architecture)
3. [Squads, factions and coordination](#3-squads-factions-and-coordination)
4. [Perception](#4-perception)
5. [Spatial reasoning and Tactical Query System (cover)](#5-spatial-reasoning-and-tactical-query-system)
6. [Understanding players / anti-exploit](#6-understanding-players--anti-exploit)
7. [Simulation LOD: near / far / very far](#7-simulation-lod-near--far--very-far)
8. [HFSM: authoring in StateTree editor, custom runtime](#8-hfsm-authoring-in-statetree-editor-custom-runtime)
9. [Threading and frame timeline](#9-threading-and-frame-timeline)
10. [Assets, cooking, modding, tuning tools](#10-assets-cooking-modding-tuning-tools)
11. [Pitfalls and mitigations](#11-pitfalls-and-mitigations)
12. [Build order](#12-build-order)

---

## 1. Core principle: brain separated from body

The AI core **never touches UE, Box3D, Recast or Flecs directly**. It reads a snapshot and writes commands. All world access goes through **ports**.

```
┌──────────── AI THREAD (fixed 60 Hz) ─────────────┐
│ Strategic (faction / A-Life)      ~0.1–1 Hz      │
│ Squad planner (HTN)               ~1–2 Hz        │
│ Individual selection (Utility)    ~5–10 Hz       │
│ Execution (HFSM)                  60 Hz          │
│ Perception + Memory               30 Hz          │
└──────┬─────────────────────────────────▲─────────┘
       │ Commands (lock-free queue)      │ Snapshot + async query results (tickets)
┌──────▼─────────────────────────────────┴─────────┐
│ PORTS: IPhysicsQuery  INavQuery  IWorldQuery     │
│        IMovementSink  IInventoryPort  IWeaponPort│
│        ITacticalQuery IAnimHints  ISoundEvents   │
└──────┬───────────────────────────────────────────┘
  Default impl: UE world traces / NavMesh / Actors / AIMoveTo
  Game impl:    Box3D / custom Recast / Flecs systems
```

### 1.1 Rules

- **All queries are async, batched, ticketed.** `FTicket SubmitRays(span<FRayReq>)`; results are read on a later tick.
  - Box3D queries cannot race the physics step; batches run in a fixed phase (after step).
  - The 1–2 frame latency is absorbed by the human reaction-time model (100–250 ms) — latency is a feature.
- **AI reads a double-buffered snapshot** written by ECS at end of frame: positions, velocities, stance, health, weapon, team, frame events (noise, shots, visuals). No locks.
- **AI outputs intents, not motions:** `MoveAlong(path, gait, stance)`, `AimAt(target, errorProfile)`, `FireBurst(n)`, `UseItem(slot, target)`, `Shout(callout)`.
  Path following, local avoidance, animation and firing run in ECS systems.

### 1.2 Ports

```cpp
struct FAIPorts {
    IPhysicsQuery*  Physics;   // SubmitRays / SubmitSweeps / SubmitOverlap -> ticket
    INavQuery*      Nav;       // FindPath(costProfile), BoundedDijkstra, Raycast, NearestPoly, AreaInfo
    IWorldQuery*    World;     // snapshot access, spatial hash queries
    ITacticalQuery* Tactical;  // Tactical Query System (section 5)
    IMovementSink*  Movement;  // push intents
    IInventoryPort* Inventory; // query (snapshot) + commands (UseItem, Reload, Transfer)
    IWeaponPort*    Weapon;
    ISoundEvents*   Sounds;    // AI-produced noises/callouts -> world
};
```

`FindPath` takes a **cost profile** (exposure-aware pathfinding, section 5.5) — a key reason for custom Recast.

---

## 2. Decision architecture

FEAR's GOAP worked in small hand-authored arenas with hand-placed cover nodes. It struggled in open spaces because it lacked **spatial reasoning** and a real **squad layer**, not because of the planner type.

| Layer | Technique | Why |
|---|---|---|
| Faction / world | Goal system + A-Life graph | Cheap, thousands of agents |
| Squad | **HTN** | Combat tactics are known recipes; authorable, predictable, tunable |
| Individual "what do I want" | **Utility** (considerations + curves) | Smooth, tunable, personality via weights |
| Individual sandbox life (optional) | GOAP | "Hungry, no money → sell loot → go to trader" — long horizon, non-combat |
| Execution | **HFSM** (StateTree model, custom runtime) | Deterministic, interruptible, cheap at 60 Hz |

### 2.1 Utility rules

- **Commitment bonus** for the active option (anti-flicker).
- **Interrupt classes:** hit, grenade nearby, weapon lost → immediate re-evaluation; everything else waits for its slot.
- **Squad role is an input to utility.** Squad assigns a role/job; the individual decides *how* given personal state (wounded, low ammo).

---

## 3. Squads, factions and coordination

### 3.1 Job board with claims (fixes "two medics heal one guy")

1. Events create **jobs** on the squad blackboard: `Heal(X)`, `Suppress(T)`, `Cover(sector)`, `Revive(X)`, `ClearRoom(R)`, `Loot(body)`, `Flank(side)`.
2. Members score jobs via utility (distance, skill, load, personality).
3. A **single-writer allocator** (squad tick) assigns jobs — auction / greedy match, `maxClaimants` per job.
4. Each claim is a **lease** with heartbeat; if the claimant dies or is pinned, the lease expires and the job returns to the board.

The same reservation mechanism is used for:

- **Cover point reservations** — no two agents in one spot.
- **Attack tokens** — only N agents may push/shoot one target at once (difficulty knob, prevents mob rush).
- **Target assignment** — spread fire.
- **Fire lanes** — friendly-fire check + lane reservation while firing.

### 3.2 Knowledge levels

| Level | Source | Latency |
|---|---|---|
| Individual memory | Own perception | Reaction delay |
| Squad knowledge | **Callouts** (emit audible sound events — player hears "contact left!") | 0.5–1.5 s |
| Faction intel | Radio, A-Life rumours | Slow, coarse |

### 3.3 Player squad

- Same squad object; player is a member whose brain is a human.
- AI cannot assign jobs to the player; it **infers player intent** (move dir, view dir, shooting/reloading) and fills complementary roles.
- Player commands become pinned high-priority jobs.

### 3.4 Inter-squad relations

- Faction relation matrix (base) + per-squad attitude + temporary modifiers ("they shot near us", "common enemy → truce").
- **Wary** state between neutral and hostile: weapons low but ready, keep distance, warning shouts.

---

## 4. Perception

Runs at 30 Hz, staggered (half the agents per AI tick).

```
Stimulus gather → Delay buffer → Detection accumulator → Recognition → Memory / Belief
```

- **Gather:** candidates from spatial hash (cone + peripheral). Visibility rays via physics port, **global ray budget per frame**, prioritized by threat/relevance. Multiple rays per target (head/torso/limbs) → partial visibility. Foliage material = partial occlusion (concealment, not cover).
- **Delay buffer:** `rt = base(100–250 ms) × f(alertness, fatigue, stress, skill, peripheral angle)`.
- **Detection accumulator:** gain rate from distance, light, movement, stance, sky silhouette, suppressor, camo, vision falloff. States: unaware → suspicious → investigating → confirmed.
- **Hearing:** world sound events (shots, footsteps by surface, reloads, doors, callouts). Indoors attenuation uses **nav path distance** (through doors, not walls); outdoors straight distance + terrain occlusion. Direction error grows with distance and indoor reflections.
- **Memory = beliefs:** `{lastSeenPos, lastSeenTime, velocity, confidence, hypotheses}`; uncertainty grows over time (section 6).

---

## 5. Spatial reasoning and Tactical Query System

Procedural world → no hand-placed cover. Tactical data is **generated when a tile streams in** (worker thread) and queried at runtime with an **EQS-like Tactical Query System (TQS)**.

UE EQS itself is not used at runtime (UObjects, game thread, world traces). TQS keeps the EQS model (generators → tests → scored results) but is cooked, batched, async and port-based.

### 5.1 What "cover" means — data per cover point

Generated per tile from Box3D geometry + navmesh:

```cpp
struct FCoverPoint {
    FVector3f Pos;            // on navmesh
    FVector3f Normal;         // facing away from the obstacle
    uint32    NavPoly;
    uint16    RoomId;         // 0 = outdoors (CQB graph)
    uint16    CoveredDirMask; // 16 directions (22.5° each): blocked at relevant height?
    uint8     HeightClass;    // Low (crouch, ~0.9 m) | High (stand, ~1.7 m)
    uint8     PeekFlags;      // PeekLeft | PeekRight | PeekOver
    uint8     Protection;     // ballistic class of material: Foliage(0, concealment only) .. Concrete(max)
    uint8     Flags;          // Corner, Window, Door, Vantage, Destructible
    uint32    SourceBodyId;   // Box3D body; invalidation when destroyed/moved
};
```

**Generation (per tile, worker thread):**

1. Walk navmesh **boundary edges adjacent to obstacles** (not to drop-offs); sample points every ~0.75 m.
2. At each sample, cast short rays toward the obstacle at crouch and stand heights → `HeightClass`.
3. Cast a **fan of 16 rays** outward at chest height (lengths ~5–15 m, or "hits within X m" logic) → `CoveredDirMask`.
4. Check lateral clearance at the edge ends → `PeekLeft/PeekRight` (corners); low cover → `PeekOver`.
5. Read Box3D material of the hit body → `Protection` (wood vs concrete vs foliage). Foliage = **concealment** (affects perception) not **cover** (ballistics).
6. Doors/windows from portal markers and nav regions → `Door`, `Window` flags; heightfield crests → `Vantage`.
7. Store in a per-tile spatial hash; register `SourceBodyId` for invalidation.

**Dynamic world:** destruction, moved vehicles or props raise a physics event → regenerate cover points in the affected cells only.

### 5.2 Terrain cover (open fields: dead ground, reverse slopes)

Open terrain has little object cover; most cover is **terrain itself**.

- Per tile, from the heightfield, compute a coarse grid (e.g. 4 m cells) storing **horizon angles in 16 directions**.
- "Is point P hidden from threat at T?" ≈ compare elevation angle P→T with P's horizon angle in that direction — O(1), approximate.
- Confirm only top candidates with real rays.
- Also store per cell: concealment density (foliage), slope, "crest" flag → reverse-slope positions for HTN methods.

### 5.3 Query model

```
Context  → Generators → Cheap filters → Cheap scores → Top-K → Expensive tests (batched rays / nav) → Result
```

**Contexts** (cooked as blackboard/snapshot reads): `Querier`, `PrimaryThreat`, `ThreatHypotheses` (weighted set), `SquadLeader`, `SquadMembers`, `Objective`, `AssignedSector`.

**Generators:**

| Generator | Output |
|---|---|
| `CoverPoints(radius)` | Cover points from spatial hash |
| `TerrainSamples(radius, spacing)` | Grid cells with horizon data |
| `NavRing(center, rMin, rMax)` | Points on navmesh |
| `PortalPoints(room)` | Doors/windows/corners (CQB) |
| `PathPoints(path)` | Points along a route (bounding overwatch) |

**Tests (filter and/or score):**

| Test | Cost | Notes |
|---|---|---|
| `NotReserved` | ~0 | Reservation table |
| `CoversFrom(ctx)` | ~0 | `CoveredDirMask` bit for direction to threat; for hypotheses, weighted sum |
| `TerrainHidden(ctx)` | ~0 | Horizon angle test |
| `Distance(ctx, curve)` | ~0 | |
| `WeaponRange(ctx)` | ~0 | Score against own weapon's effective range |
| `SquadSpacing` | low | Distance from teammates (no grenade clustering) |
| `InfluenceMap(layer, curve)` | low | Threat / danger memory / control |
| `NavDistance(querier)` | med | **One bounded Dijkstra** from querier, not N path queries |
| `PathExposure(querier)` | med | Exposure cost along that Dijkstra tree |
| `LineOfSight(ctx, pose)` | high | Batched rays: threat eye → agent head/chest at cover pose |
| `CanFireFrom(ctx)` | high | Rays from peek pose to threat (firing position exists) |

**Expensive tests run only on the Top-K** after cheap scoring (lazy evaluation). Rays go through the physics port as one batch → result arrives in 1–3 ticks via ticket.

### 5.4 Example query: `FindCoverFromThreat`

```
Generators:  CoverPoints(25 m) + TerrainSamples(25 m, 4 m)
Filters:     NotReserved, CoversFrom(ThreatHypotheses) >= 0.6, NavDistance <= 30 m
Scores:      CoversFrom          ×1.0 (curve: linear)
             Protection          ×0.6
             WeaponRange(Threat) ×0.5
             NavDistance         ×0.7 (curve: closer is better)
             PathExposure        ×0.8 (curve: less is better)
             SquadSpacing        ×0.4
             InfluenceMap(DangerMemory) ×0.8 (curve: avoid)
Top-K = 8:   LineOfSight(Threat, crouch pose) must be blocked
             CanFireFrom(Threat) as score ×0.5 (optional for "hide" variant)
```

Variants share generators and tests with different weights: `FindFiringPosition`, `FindOverwatch`, `FindFlankPoint`, `FindRetreatPoint`, `FindSearchPoint`, `FindAmbushPoint`.

**Important:** cover is evaluated against **beliefs** (`ThreatHypotheses`), never the true player position — otherwise the AI cheats.

### 5.5 Exposure-aware pathfinding

Custom Recast path cost:

```
cost = distance
     + wThreat     × threat exposure (influence map)
     + wOpen       × open ground (no concealment)
     − wConcealment× foliage density
     + wDanger     × danger memory (where friendlies died)
```

Flanking = "path to target minimizing exposure" — not scripted. Cost profiles: `Assault`, `Sneak`, `Retreat`, `Bounding`, `MinExposure`.

### 5.6 Influence maps

Coarse grid per active area, updated at low rate:

- **Threat:** known/estimated enemy positions × weapon range × LOS approximation.
- **Danger memory:** where friendlies were hit/killed (decays) — key anti-funnel feature.
- **Control:** squad territory.

### 5.7 CQB mode

Activated by navmesh area tags (indoor, RoomId). Rooms + portals form a graph. HTN methods: stack-up at door, slice the pie, frag-and-clear, hold corridor, ambush likely player entry.

### 5.8 TQS asset and runtime

```cpp
UCLASS() class UAITacticalQuery : public UDataAsset {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, meta=(BaseStruct="/Script/AI.AITqsGeneratorDesc")) TArray<FInstancedStruct> Generators;
    UPROPERTY(EditAnywhere, meta=(BaseStruct="/Script/AI.AITqsTestDesc"))      TArray<FInstancedStruct> Tests;
    UPROPERTY(EditAnywhere) int32 TopK = 8;
    UPROPERTY(EditAnywhere) int32 MaxResults = 4;
};
```

- Details-panel editing (list of generators/tests), no graph needed.
- Cooked like the HFSM: tests → IDs + param blobs, curves → LUTs.
- Runtime is a staged job: stage 1 (cheap, same tick) → stage 2 (nav, ticket) → stage 3 (rays, ticket) → result ticket.
- **Squad cache:** results keyed by (query, threat direction bucket, area cell) reused for ~0.5 s across squad members.
- Debug draw: candidates colored by score, filtered-out reasons, rays.

---

## 6. Understanding players / anti-exploit

1. **Hypothesis search** instead of "magnet to last known position": spread probability over nav polygons reachable from the last seen point at plausible player speed; prune by what the squad currently sees. Squad searches high-probability areas and covers exits.
2. **Kill-zone learning:** danger memory makes the next agent avoid the doorway where two died; squad switches method — siege, grenade, flank via another portal, call reinforcements.
3. **Player profile** (squad/faction level, decaying): peek side, camper vs roamer, preferred range, grenade use, reaction to suppression → feeds utility and HTN method choice.
4. **Unreachable / cheese positions:** visible but nav-unreachable → reposition for an angle, retreat out of LOS, or wait. Hysteresis and cooldowns on tactics — never oscillate.
5. **Timing windows:** AI hears reloads, heals, weapon swaps and pushes on them (gated by attack tokens).
6. **Imperfect aim model:** error converges over time, grows with target motion, own suppression/stress, distance; scaled by skill.

---

## 7. Simulation LOD: near / far / very far

**One persistent agent record, three executors.** Persisted brain state = *intent* (goal, plan step, squad job, beliefs), not HFSM internals.

| Tier | Brain | Perception | Combat | Movement |
|---|---|---|---|---|
| **Near** | Full stack | Rays, delay, meters | Real ballistics | Full ECS movement + animation |
| **Far** | Utility + squad HTN at 1–5 Hz, reduced HFSM program | Spatial hash + coarse visibility, few rays | Low-rate simplified hitscan via Box3D, or statistical | Path corridor, no anim, no avoidance |
| **Very far** (A-Life) | Goal + travel | Encounter checks | Statistical resolution (strength, gear, terrain) | Road/region graph with ETA |

- Far tier still **emits world events**: audible distant firefights, tracers, radio reports.
- **Promotion:** spawn on plausible navmesh position **outside player view**; restore beliefs and job; enter near program at the state matching the intent.
- **Hysteresis:** e.g. promote at 250 m, demote at 320 m, minimum time per tier.
- **Relevance scheduler:** tier + update rate from distance, visibility to player, combat state, player's squad; hard ms budget per tick with time slicing.
- **Seeded RNG** for statistical resolution → reproducible world for debugging.

---

## 8. HFSM: authoring in StateTree editor, custom runtime

### 8.1 Decision

- **Keep:** StateTree mental model and **editor** (states, prioritized transitions, concurrent tasks along active path, utility selection).
- **Replace:** the runtime. Stock StateTree runtime assumes UObject owners, per-instance memory, reflection-based bindings, game thread.
- **Phase 1:** stock StateTree on game thread for near agents, same task structs (adapter calls native verb code).
- **Phase 2:** cooker → own binary → own runtime on the AI thread.
- **Fallback:** if editor-data churn across engine versions gets too costly, replace the front-end with an own graph editor; binary format and runtime stay unchanged.

```
StateTree editor (UE)  ──cook──►  AIHFSM binary  ──►  Custom runtime on AI thread
  custom Schema                     flat arrays,          batch tick, SoA,
  own Task/Condition structs        resolved offsets      port tickets
```

### 8.2 Authoring types

**Own parameter type instead of StateTree property bindings** (keeps cooker independent of Epic's binding internals):

```cpp
UENUM() enum class EAIParamSource : uint8 { Literal, Blackboard, Snapshot };

USTRUCT() struct FAIParamFloat {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) EAIParamSource Source = EAIParamSource::Literal;
    UPROPERTY(EditAnywhere) float Literal = 0.f;
    UPROPERTY(EditAnywhere) FName Key;   // dropdown from UAIBlackboardLayout (details customization)
};
// Same pattern: FAIParamVec, FAIParamEntity, FAIParamTag, FAIParamBool ...
```

**Blackboard layout = ABI between systems** (squad HTN, perception, HFSM all use the same cooked offsets):

```cpp
UCLASS() class UAIBlackboardLayout : public UDataAsset {
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere) TArray<FAIBlackboardKeyDef> Keys;  // Name, Type, Default, Category
};
```

**Schema and descriptors:**

```cpp
UCLASS() class UAIHfsmSchema : public UStateTreeSchema {
    GENERATED_BODY()
    virtual bool IsStructAllowed(const UScriptStruct* S) const override {
        return S->IsChildOf(FAITaskDesc::StaticStruct())
            || S->IsChildOf(FAIConditionDesc::StaticStruct())
            || S->IsChildOf(FAIConsiderationDesc::StaticStruct());
    }
    virtual bool IsClassAllowed(const UClass*) const override { return false; }   // no BP tasks
    virtual bool IsExternalItemAllowed(const UStruct&) const override { return false; }
    UPROPERTY(EditAnywhere) TObjectPtr<UAIBlackboardLayout> Blackboard;
};

USTRUCT(meta=(Hidden)) struct FAITaskDesc : public FStateTreeTaskCommonBase {
    GENERATED_BODY()
    virtual FName GetVerb() const PURE_VIRTUAL(, return NAME_None;);
    // Phase-1 adapter: runs native verb code under stock StateTree.
    virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext&, const FStateTreeTransitionResult&) const override;
};

USTRUCT(meta=(DisplayName="Move To Tactical Point")) struct FAITask_MoveToTacticalPoint : public FAITaskDesc {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) TObjectPtr<UAITacticalQuery> Query;
    UPROPERTY(EditAnywhere) EAIGait Gait = EAIGait::Run;
    UPROPERTY(EditAnywhere) EAIStance Stance = EAIStance::Crouch;
    UPROPERTY(EditAnywhere) EAIPathCostProfile CostProfile = EAIPathCostProfile::MinExposure;
    UPROPERTY(EditAnywhere) FAIParamFloat AcceptRadius;
    virtual FName GetVerb() const override { return "MoveToTacticalPoint"; }
};
```

### 8.3 Binary format

```cpp
struct FHfsmHeader {
    uint32 Magic = 'AIHF';
    uint16 FormatVersion;
    uint32 VerbRegistryHash;      // mismatch => refuse to load (mod built for another game version)
    uint32 BlackboardLayoutHash;
    uint32 AgentMemorySize;       // max verb memory along any root→leaf path
    uint32 NumStates, NumTransitions, NumTasks, NumConsiderations;
    uint32 ParamsSize, BytecodeSize, LutCount;
};

struct FHfsmState {
    uint16 Parent;                // 0xFFFF = root
    uint16 FirstChild, NumChildren;
    uint16 FirstTask, NumTasks;
    uint16 FirstTransition, NumTransitions;
    uint16 FirstConsideration, NumConsiderations;
    uint32 EnterCondition;        // bytecode offset, 0 = always
    uint8  Selection;             // FirstValid | Utility | WeightedRandom
    uint8  Completion;            // AnyTask | AllTasks
    uint16 Depth;
    uint32 MemoryOffset;          // task memory start in agent blob
};

struct FHfsmTransition {
    uint8  Trigger;               // OnTick | OnEvent | OnSucceeded | OnFailed | OnCompleted
    uint8  Priority;              // higher wins; tie -> shallower state wins
    uint32 EventMask;
    uint32 Condition;             // bytecode offset
    uint16 Target;                // state index or Succeeded/Failed/Parent
    uint16 CooldownTicks;         // anti-oscillation
};

struct FHfsmTask { uint16 VerbId; uint16 ParamSize; uint32 ParamOffset; uint32 MemoryOffset; };

struct FHfsmConsideration { uint32 InputBytecode; uint16 LutIndex; float Weight; };

struct FHfsmDebugEntry { FGuid EditorId; uint32 NameOffset; };   // optional in shipping
```

### 8.4 Cooker

```cpp
bool FHfsmCooker::Cook(const UStateTree& Tree, const UAIHfsmSchema& Schema, FHfsmBinary& Out, FCookLog& Log)
{
    const UStateTreeEditorData* Ed = CastChecked<UStateTreeEditorData>(Tree.EditorData);
    Layout = BuildBlackboardLayout(*Schema.Blackboard);              // name -> {offset, type}

    // 1) Flatten states BFS per parent (children contiguous).
    TArray<const UStateTreeState*> Order;
    TMap<FGuid, uint16> StateIndex;
    FlattenBFS(Ed->SubTrees, Order, StateIndex);                     // linked subtrees: inline or error

    // 2) States, tasks, considerations, enter conditions.
    for (int32 i = 0; i < Order.Num(); ++i) {
        const UStateTreeState& S = *Order[i];
        FHfsmState& Dst = Out.States.AddDefaulted_GetRef();
        Dst.Parent    = S.Parent ? StateIndex[S.Parent->ID] : 0xFFFF;
        Dst.Selection = MapSelection(S.SelectionBehavior);
        Dst.EnterCondition = CompileConditionList(S.EnterConditions, Log);

        Dst.FirstTask = Out.Tasks.Num();
        uint32 Mem = 0;
        for (const FStateTreeEditorNode& N : S.Tasks)
            if (!EmitTask(N, Out, Mem, Log)) return false;
        Dst.NumTasks = Out.Tasks.Num() - Dst.FirstTask;
        StateLocalMem[i] = Mem;

        EmitConsiderations(S, Out, Log);
        EmitDebug(S, Out);
    }

    // 3) Transitions (all targets known).
    for (int32 i = 0; i < Order.Num(); ++i)
        for (const FStateTreeTransition& T : Order[i]->Transitions)
            EmitTransition(T, StateIndex, Out, Log);

    // 4) Memory: child after parent; siblings share memory (only one path active).
    AssignMemoryOffsets(Out, StateLocalMem);
    Out.Header.AgentMemorySize = MaxPathMemory(Out);

    // 5) Validate: unreachable states, self/cycle transitions without cooldown,
    //    leaves without tasks, utility parents with children lacking considerations, memory budget.
    return Validate(Out, Log);
}

bool FHfsmCooker::EmitTask(const FStateTreeEditorNode& N, FHfsmBinary& Out, uint32& Mem, FCookLog& Log)
{
    const FAITaskDesc* Desc = N.Node.GetPtr<FAITaskDesc>();
    const FVerbInfo* Verb = VerbRegistry.Find(Desc->GetVerb());
    if (!Verb) { Log.Error(N.ID, "Unknown verb %s", Desc->GetVerb()); return false; }

    FParamWriter W(Out.Params, Verb->ParamLayout);
    for (const FVerbParamField& F : Verb->ParamLayout.Fields) {
        const FProperty* P = N.Node.GetScriptStruct()->FindPropertyByName(F.Name);
        const void* Src = P->ContainerPtrToValuePtr<void>(N.Node.GetMemory());
        if (!WriteField(W, F, P, Src, Layout, Log)) return false;   // FAIParam* -> {source, literal|offset}
    }

    FHfsmTask& T = Out.Tasks.AddDefaulted_GetRef();
    T.VerbId = Verb->Id; T.ParamOffset = W.Begin(); T.ParamSize = W.Size();
    T.MemoryOffset = Align(Mem, Verb->MemAlign);
    Mem = T.MemoryOffset + Verb->MemSize;
    return true;
}
```

**Condition VM** (shared with considerations and TQS):

```
LOAD_BB_F32 off      ; push blackboard float
LOAD_SNAP_F32 field  ; push snapshot field
PUSH_F32 c
CMP_LT / CMP_GT / CMP_EQ ...
EVENT_SET mask       ; push (PendingEvents & mask) != 0
CALL_PRED id         ; native predicate: HasLineOfFireTo(threat), JobIsMine(...)
AND / OR / NOT
RET
```

Considerations: input bytecode → clamp → 64-sample LUT baked from `FRuntimeFloatCurve`.

### 8.5 Verb registry (contract between cooker and runtime)

```cpp
struct FVerbVTable {
    const char* Name;
    uint16 MemSize, MemAlign;
    FParamLayout Layout;
    void        (*Enter)(FVerbCtx&, const void* P, void* M);
    EVerbStatus (*Tick) (FVerbCtx&, const void* P, void* M);
    void        (*Exit) (FVerbCtx&, const void* P, void* M, EExitReason);
};

#define AI_VERB(Name, ParamsT, MemT) \
    static FVerbAutoReg Reg_##Name(#Name, sizeof(MemT), alignof(MemT), \
        ParamsT::Layout(), &Name##_Enter, &Name##_Tick, &Name##_Exit)
```

`VerbRegistryHash` = hash of names + layouts → mods cooked against another verb set fail at load with a readable error.

Typical verbs: `MoveToTacticalPoint`, `AimAt`, `FireBurst`, `ClaimJob`, `Callout`, `UseItem`, `Reload`, `WaitTicket`, `PlayGesture`; far tier: `TravelCorridor`, `ResolveSkirmish`.

### 8.6 Tickets

```cpp
struct FTicket { uint32 Index; uint32 Gen; };

class FTicketPool {
    struct Slot { std::atomic<uint8> State; uint32 Gen; uint32 Agent; uint32 ResultOffset; };
    // Free -> Pending -> Ready -> consumed -> Free
public:
    FTicket Alloc(uint32 Agent);                                  // AI thread
    void    Complete(FTicket, const void* Data, uint32 Size);     // port thread: State=Ready, WakeQueue.Push(Agent)
    bool    IsReady(FTicket) const;
    template<class T> const T* Result(FTicket) const;
    void    Release(FTicket);                                     // AI thread
    TMpscQueue<uint32> WakeQueue;
};
```

Ports never call back into AI; they complete tickets.

### 8.7 Verb context

```cpp
struct FVerbCtx {
    uint32 Agent;
    float  Dt;
    const FWorldSnapshot& Snap;
    uint8* Blackboard;
    FAIPorts& Ports;
    FTicketPool& Tickets;
    FCommandBuffer& Cmds;               // per worker, flushed at sync point
    FReservationTable& Reservations;
    FWhyTrace& Trace;

    template<class T> T Read(const FAIParamCooked<T>& P) const;
    void WaitOn(FTicket T);
};
```

### 8.8 Example verb: MoveToTacticalPoint

```cpp
struct FMoveTP_Params { FTacticalQueryId Query; EAIGait Gait; EAIStance Stance;
                        EAIPathCostProfile Cost; FAIParamCooked<float> AcceptRadius; };

struct FMoveTP_Mem {
    enum class Phase : uint8 { Query, Path, Moving } Ph;
    FTicket Ticket; FVector3f Goal; FReservation Res; float Stuck;
};

static void MoveToTacticalPoint_Enter(FVerbCtx& C, const void* P_, void* M_) {
    auto& P = *(const FMoveTP_Params*)P_; auto& M = *(FMoveTP_Mem*)M_;
    M = {};
    M.Ticket = C.Ports.Tactical->Submit(C.Agent, P.Query, C.Blackboard);
    M.Ph = FMoveTP_Mem::Phase::Query;
    C.WaitOn(M.Ticket);
}

static EVerbStatus MoveToTacticalPoint_Tick(FVerbCtx& C, const void* P_, void* M_) {
    auto& P = *(const FMoveTP_Params*)P_; auto& M = *(FMoveTP_Mem*)M_;
    switch (M.Ph) {
    case FMoveTP_Mem::Phase::Query: {
        if (!C.Tickets.IsReady(M.Ticket)) return EVerbStatus::Running;
        auto* R = C.Tickets.Result<FTacticalQueryResult>(M.Ticket);
        C.Tickets.Release(M.Ticket);
        for (const auto& Cand : R->Ranked)
            if (C.Reservations.TryClaim(Cand.PointId, C.Agent, /*leaseTicks*/ 120, M.Res)) { M.Goal = Cand.Pos; break; }
        if (!M.Res.IsValid()) { C.Trace.Fail("no reservable point"); return EVerbStatus::Failed; }
        M.Ticket = C.Ports.Nav->FindPath(C.Agent, C.Snap.Pos(C.Agent), M.Goal, P.Cost);
        M.Ph = FMoveTP_Mem::Phase::Path; C.WaitOn(M.Ticket);
        return EVerbStatus::Running;
    }
    case FMoveTP_Mem::Phase::Path: {
        if (!C.Tickets.IsReady(M.Ticket)) return EVerbStatus::Running;
        auto* Path = C.Tickets.Result<FNavPathResult>(M.Ticket);
        if (!Path->bFound) { C.Tickets.Release(M.Ticket); return EVerbStatus::Failed; }
        C.Cmds.MoveAlong(C.Agent, Path->Handle, P.Gait, P.Stance);
        C.Tickets.Release(M.Ticket);
        M.Ph = FMoveTP_Mem::Phase::Moving;
        return EVerbStatus::Running;
    }
    case FMoveTP_Mem::Phase::Moving: {
        C.Reservations.Renew(M.Res);
        const float D2 = FVector3f::DistSquared(C.Snap.Pos(C.Agent), M.Goal);
        if (D2 < FMath::Square(C.Read(P.AcceptRadius))) return EVerbStatus::Succeeded;
        M.Stuck = C.Snap.Speed(C.Agent) < 0.2f ? M.Stuck + C.Dt : 0.f;
        return M.Stuck > 2.f ? EVerbStatus::Failed : EVerbStatus::Running;
    }}
    return EVerbStatus::Failed;
}

static void MoveToTacticalPoint_Exit(FVerbCtx& C, const void*, void* M_, EExitReason) {
    auto& M = *(FMoveTP_Mem*)M_;
    if (M.Ticket.Index) C.Tickets.Release(M.Ticket);   // cancelled mid-wait
    C.Reservations.Release(M.Res);
    C.Cmds.StopMove(C.Agent);
}
AI_VERB(MoveToTacticalPoint, FMoveTP_Params, FMoveTP_Mem);
```

`Exit` always releases tickets and reservations — prevents leaked claims (root of "two medics" class of bugs).

### 8.9 Runtime semantics

- **All states on the active path tick their tasks**, parent first (parent `AimAtThreat` runs while children choose movement).
- **Transitions are collected along the whole path**; highest priority wins; tie → shallowest state (parent interrupts preempt children).
- **Leaf completion** (Any/All tasks) raises `OnSucceeded`/`OnFailed`, bubbling up until handled.
- Agent waiting on a ticket with no pending events is skipped (near-zero cost).

```cpp
void FHfsmRuntime::TickGroup(const FHfsmProgram& Prog, TArrayView<uint32> Agents, FTickEnv& Env)
{
    for (uint32 A : Agents) {
        FHfsmAgentState& S = State(A);
        FVerbCtx C = Env.MakeCtx(A);

        if (S.WaitTicket.Index && !Env.Tickets.IsReady(S.WaitTicket) && S.PendingEvents == 0) continue;
        S.WaitTicket = {};

        // 1) Best transition along the active path.
        const FHfsmTransition* Best = nullptr; int BestDepth = 0;
        for (int d = 0; d < S.Depth; ++d) {
            const FHfsmState& St = Prog.States[S.ActivePath[d]];
            for (int t = 0; t < St.NumTransitions; ++t) {
                const FHfsmTransition& T = Prog.Transitions[St.FirstTransition + t];
                if (!TriggerMatches(T, S, d) || S.OnCooldown(T)) continue;
                if (T.Condition && !Vm.EvalBool(Prog, T.Condition, C)) continue;
                if (!Best || T.Priority > Best->Priority) { Best = &T; BestDepth = d; }
            }
        }
        S.PendingEvents = 0; S.CompletionFlags = 0;

        // 2) Exit to common ancestor, enter + select leaf.
        if (Best) {
            const uint16 Target = ResolveTarget(Prog, *Best, S, BestDepth);
            const int Common = CommonAncestorDepth(Prog, S, Target);
            ExitTo(Prog, S, C, Common, EExitReason::Transition);
            EnterAndSelect(Prog, S, C, Target);
            S.StartCooldown(*Best);
            C.Trace.Transition(*Best, Target);
        }

        // 3) Tick tasks along the active path.
        for (int d = 0; d < S.Depth; ++d) {
            const FHfsmState& St = Prog.States[S.ActivePath[d]];
            bool AllDone = St.NumTasks > 0, AnyDone = false, AnyFail = false;
            for (int t = 0; t < St.NumTasks; ++t) {
                const FHfsmTask& Tk = Prog.Tasks[St.FirstTask + t];
                if (S.TaskDone(d, t)) { AnyDone = true; continue; }
                const EVerbStatus R = Verbs[Tk.VerbId].Tick(C, Prog.Param(Tk), S.Mem(St, Tk));
                if (R == EVerbStatus::Running) AllDone = false;
                else { S.MarkTaskDone(d, t); AnyDone = true; AnyFail |= R == EVerbStatus::Failed; }
            }
            if (AnyFail) S.CompletionFlags |= Failed(d);
            else if (St.Completion == AllTasks ? AllDone : AnyDone) S.CompletionFlags |= Succeeded(d);
        }
    }
}
```

### 8.10 Utility selection

```cpp
uint16 SelectChild(const FHfsmProgram& Prog, const FHfsmState& Parent, FVerbCtx& C, uint16 CurrentChild) {
    float BestScore = -1.f; uint16 Best = 0xFFFF;
    for (int i = 0; i < Parent.NumChildren; ++i) {
        const uint16 Ci = Parent.FirstChild + i;
        const FHfsmState& Ch = Prog.States[Ci];
        if (Ch.EnterCondition && !Vm.EvalBool(Prog, Ch.EnterCondition, C)) continue;
        float Score = 1.f;
        for (int k = 0; k < Ch.NumConsiderations; ++k) {
            const auto& Cn = Prog.Considerations[Ch.FirstConsideration + k];
            Score *= Prog.Lut(Cn.LutIndex).Sample(Vm.EvalFloat(Prog, Cn.InputBytecode, C)) * Cn.Weight;
        }
        Score = CompensateProduct(Score, Ch.NumConsiderations);
        if (Ci == CurrentChild) Score *= 1.f + C.Personality().Commitment;   // momentum
        C.Trace.Score(Ci, Score);
        if (Score > BestScore) { BestScore = Score; Best = Ci; }
    }
    return Best;
}
```

Re-selection runs every N ticks staggered per agent (5–10 Hz) via an internal `OnTick(Reselect)` transition, or immediately on interrupt events.

### 8.11 Integration

- Squad HTN writes `AssignedJob` / `Role` into the blackboard; HFSM reads via cooked offsets. Neither knows the other's internals.
- Far tier runs a smaller program with coarse verbs; promotion enters the near program at the state matching the persisted intent.

---

## 9. Threading and frame timeline

```
Game thread / ECS frame N                         AI thread (fixed 60 Hz)
─────────────────────────────                     ─────────────────────────────────
1. Apply AI command buffers (AI tick k-1)    ◄─┐
2. ECS: movement, weapons, inventory           │  a. Acquire latest snapshot (atomic swap)
3. Box3D step                                  │  b. Drain WakeQueue
4. Run batched AI queries (rays, sweeps)       │  c. Perception (30 Hz, half the agents)
   → Tickets.Complete(...)  ─────────────────► │  d. Squad HTN slices (1–2 Hz, budgeted)
5. Nav path / TQS jobs complete → tickets      │  e. HFSM TickGroup per program (parallel-for)
6. Write snapshot buffer, publish              │  f. Publish command buffers ───────────┘
```

- Queries run while physics is idle → no race with Box3D step.
- Ticket latency 1–2 frames, absorbed by the perception delay model.
- Parallel groups: agents touch only own memory + reservation table (lock-free CAS) + per-worker command buffers. Squad state is written only in step d (single writer).

---

## 10. Assets, cooking, modding, tuning tools

### 10.1 Authoring assets

`UtilityProfile`, `HTNDomain`, `ActionSet` (GOAP), `BehaviorHFSM` (StateTree + schema), `UAITacticalQuery`, `PerceptionProfile`, `Personality/Skill` archetypes, `FactionRelations`, `UAIBlackboardLayout`.

### 10.2 Cooking

- Curves → LUTs; considerations/conditions → bytecode over a fixed **input vocabulary** (`HealthPct`, `DistToThreat`, `AmmoInMag`, `SquadCasualties`…), evaluated SoA.
- HTN domains → indexed method tables; HFSM → state/transition arrays; TQS → generator/test IDs + params.
- Runtime never sees a UObject.

### 10.3 Modding

- Mods add/override assets by ID with **layered merge order**.
- New behaviour = composition of verbs, predicates, tests, considerations.
- Rare custom logic: sandboxed script (Lua/WASM) **outside the hot loop** (e.g. HTN conditions at 1 Hz).
- Versioned vocabulary and verb registry; cook validates and fails loudly.

### 10.4 Tuning tools (build from day one)

- **"Why?" trace** per agent: utility breakdown, HTN decomposition, job claims, transitions, perception events. In-game overlay + timeline.
- Live highlight of active path in the StateTree editor via cooked debug table (index → GUID).
- **TQS debug draw:** candidates, scores, filter reasons, rays.
- **Deterministic replay** of the AI thread from recorded snapshots + ticket results.
- **Bot-vs-bot arenas**, soak tests; telemetry: time-to-kill, deaths per doorway (funnel), oscillation counts, stuck detection.
- **Hot reload** of cooked assets at runtime.

---

## 11. Pitfalls and mitigations

| Risk | Mitigation |
|---|---|
| StateTree editor data changes on engine upgrade | Cooker reads only states/tasks/transitions/conditions as `FInstancedStruct`; own param types; reference-asset cooker tests |
| Verb memory grows | Sibling memory union; cook fails over budget |
| Leaked reservations/tickets | Release in `Exit` always; lease expiry backstop |
| Oscillation | Transition cooldowns, utility commitment, cook warning on uncooled cycles |
| AI cheats via true positions | TQS and utility read **beliefs** only |
| Ray budget explosion | Global per-frame budget, Top-K lazy tests, squad query cache |
| Stale cover after destruction | Physics events → local cover regeneration |
| "Just one custom thing" from designers | New verb/predicate in C++; mods compose; scripts at low rate only |

---

## 12. Build order

1. Ports, snapshot, command queue, tickets, default UE implementations — one dumb agent.
2. Perception with delay + belief model.
3. Utility + HFSM (stock StateTree, phase 1) — single-agent cover combat.
4. Cover point + terrain horizon generation per tile; TQS v1; exposure-aware nav costs.
5. Squad job board, claims, attack tokens, callouts.
6. Squad HTN: bounding, flank, suppress, retreat, hypothesis search.
7. CQB room/portal graph and methods.
8. LOD tiers + A-Life, promotion/demotion.
9. Cooker, custom runtime on AI thread, custom editors, mod layering.

**References to study:** SPT mods **SAIN** (layered decisions, squad logic, hearing) and **QuestingBots** (objectives across the map).
