---
title: Technical Description of the AI System
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [architecture-overview.md, principles.md, glossary.md]
related-adrs: [ADR-0001, ADR-0002, ADR-0003, ADR-0004, ADR-0005, ADR-0006, ADR-0007, ADR-0008, ADR-0009, ADR-0010, ADR-0011, ADR-0012]
---

# Technical Description of the AI System

This is the single engineering description of the whole AI layer: modules, threads, data, algorithms, contracts,
budgets and the toolchain. Each section summarizes one subsystem and links to its detailed documents.
Code is illustrative; see [C++ examples](../19-cpp-examples/cpp-examples.md) for fuller sketches.

---

## 1. System context

| External system | Role for AI | Contract |
|---|---|---|
| **Flecs** (ECS) | Owns bodies: transforms, velocities, health, inventory, weapons, stance, animation state | Snapshot (read), command queue (write), add/remove components per LOD tier — [ecs-contract](../01-core-runtime/ecs-contract.md) |
| **Box3D** | Collision and physics queries | Batched rays/sweeps/overlaps through `IPhysicsQuery`, executed in the physics query phase, answered by tickets |
| **Recast** (custom integration) | Path provider only | `INavQuery`: paths/corridors, nearest poly, raycast, bounded Dijkstra; AI supplies area/cost profiles — [ADR-0012](decisions/adr-0012-recast-as-path-provider.md) |
| **Animation framework** | Presents movement and actions | Intents in, readiness/completion flags and eye/head/muzzle poses out — [08-movement-animation](../08-movement-animation/) |
| **Custom replication** | Replicates bodies only | AI pools are server-only, never replicated |
| **Weapons / inventory / ballistics** | Same systems as the player | Commands (`FireBurst`, `UseItem`, `Reload`), state via snapshot |
| **UE editor** | Authoring | StateTree (custom schema), data assets, custom editors, cooker |

## 2. Module layout (suggested UE modules)

| Module | Type | Contents | Depends on |
|---|---|---|---|
| `AICore` | Runtime, no UObjects | Ports interfaces, tickets, snapshot, commands, scheduler, blackboard, condition VM, reservations, RNG, trace | — |
| `AIPerception` | Runtime | Stimulus intake, hearing, vision, smell, attention, reflexes | AICore |
| `AIBeliefs` | Runtime | Tracks, particle filter, association, memory, facts, learning | AICore, AIPerception |
| `AIDecision` | Runtime | Utility, HFSM runtime, verbs, squad/platoon HTN, job board | AICore, AIBeliefs |
| `AISpatial` | Runtime | Tactical data, terrain analysis, influence maps, viewsheds, TQS | AICore |
| `AIDomains` | Runtime | Combat, psychology, creatures, environment, daily life verbs/sensors | all above |
| `AIALife` | Runtime | World graph, records, discrete events, encounters, tiers | AICore, AIDecision |
| `AIPortsUE` | Runtime | Default port implementations on UE world/navmesh/actors | AICore, Engine |
| `AIPortsGame` | Runtime | Box3D / Recast / Flecs port implementations, snapshot builder, command drain systems | AICore, game modules |
| `AIScripting` | Runtime | Sandboxed script host (Lua/WASM) for mod hooks | AICore |
| `AIEditor` | Editor | Schemas, asset types, editors, cooker, previews | all runtime modules |
| `AITests` | Test | Headless sim, mock ports, scenario DSL, property tests, arenas | all runtime modules |

The brain modules (`AICore` … `AIALife`) must not include Engine/Flecs/Box3D headers — enforced by module rules
(this is also the main truth-leak guard: perception receives truth through the stimulus contract only).

## 3. Threading model

```
Core 0      Flecs pipeline / game thread
Core 1      AI thread — fixed 60 Hz tick, orchestrates and runs per-agent logic
Workers     Shared job system — rays, foliage march, TQS stages, Dijkstra, influence maps, particles, sound math
```

**Sync points (only three):**

1. **Snapshot publish** — Flecs end-of-frame system writes the back buffer (per LOD tier, rows sorted by entity ID),
   then atomically swaps. AI acquires the latest front buffer at tick start.
2. **Command drain** — AI writes per-worker command buffers, merges them by agent ID into the command queue; a Flecs
   system drains it at a fixed pipeline point before movement/weapons.
3. **Ticket completion** — port jobs complete tickets (atomic state + result slab) and push agent IDs to an MPSC wake
   queue. The AI processes completions sorted by ticket ID.

→ [threading-and-frame-timeline](../01-core-runtime/threading-and-frame-timeline.md),
[snapshot-and-commands](../01-core-runtime/snapshot-and-commands.md), [tickets](../01-core-runtime/tickets.md)

**Dedicated server:** same code; the AI thread becomes an orchestrator and per-agent phases run as parallel-for jobs
over agent groups (deterministic merge). Up to 4 player bubbles × 100 near.
→ [dedicated-server](../16-performance/dedicated-server.md)

## 4. Core runtime

### 4.1 Ports
Abstract interfaces with two implementations (UE default, game). All queries return tickets.

```cpp
// Sketch
struct FAIPorts {
    IPhysicsQuery*  Physics;    IVisibilityQuery* Visibility; // rays + foliage/smoke transmittance
    INavQuery*      Nav;        ITacticalQuery*   Tactical;   // TQS service
    IWorldQuery*    World;      IHazardQuery*     Hazards;
    IMovementSink*  Movement;   IWeaponPort*      Weapon;
    IInventoryPort* Inventory;  ISoundEvents*     Sounds;
};
```
→ [ports-and-contracts](../01-core-runtime/ports-and-contracts.md)

### 4.2 Tickets
`FTicket{Index, Generation}`; slot state `Free → Pending → Ready → Free`; results in a slab; wake queue for sleeping
agents; cancellation on verb `Exit`. Emergency priority lane for hazard queries.

### 4.3 Snapshot and commands
Snapshot = SoA rows per tier (near: full pose/stance/weapon/readiness; far: reduced). Commands carry `IntentId`
echoed back in the snapshot so verbs know when their request was applied/completed.

### 4.4 Blackboard and facts
`UAIBlackboardLayout` assets define keys; the cooker assigns aligned offsets and a layout hash. Every system
(perception facts, squad HTN, utility, HFSM, TQS contexts) reads/writes through cooked offsets.
→ [blackboard-layout](../01-core-runtime/blackboard-layout.md), [derived-facts](../03-memory-beliefs/derived-facts.md)

### 4.5 Condition VM
Small stack bytecode shared by HFSM transitions, HTN preconditions, utility inputs, TQS tests and dialogue/activity
conditions. **Explain mode** records leaf values for focused agents (powers "why false").
→ [condition-vm](../01-core-runtime/condition-vm.md)

### 4.6 Reservations and leases
Lock-free table (CAS) for cover points, jobs, slots, nav links, doors, shelters, escape points; every claim has a
lease and heartbeat; verbs release on `Exit`; expiry is the backstop.
→ [reservations-and-leases](../01-core-runtime/reservations-and-leases.md)

### 4.7 Scheduler and budgets
Per-system rates, staggering by agent ID, time slicing, relevance priority, overload degradation order.
→ [scheduler-and-budgets](../01-core-runtime/scheduler-and-budgets.md), [caps-and-degradation](../16-performance/caps-and-degradation.md)

### 4.8 Determinism
Seeded RNG per agent/squad/event, stable orders, no wall clock; decision hash per tick for CI replay checks.
→ [determinism-and-rng](../01-core-runtime/determinism-and-rng.md)

## 5. Perception

**Pipeline:** stimulus bus → propagation → reception → delay buffer → reflex path (100–250 ms) and cognitive path
(300–1000 ms) → beliefs. Runs at 30 Hz, half the agents per AI tick.

| Sense | Model | Key data |
|---|---|---|
| **Hearing** | dB attenuation `L1m − 20log10(r) − absorption(band)·r − occlusion`; outdoor occlusion O(1) via terrain horizon; indoor via precomputed **room/portal tables** (perceived direction = last portal); arrival time `d/343 m/s`; supersonic crack vs muzzle thump | `FSoundEvent` (coalesced), noise floor, inbox ≤ 16 |
| **Masking** | Per-listener noise floor from ambient, recent loud sounds, own actions, weather | Footsteps vanish in firefights |
| **Localization** | Azimuth σ, front/back flips, elevation σ, log-normal distance, misclassification → wedge → hypotheses | Seeded per (listener, event) |
| **Attention** | Arousal, focus spotlight, cognitive load, habituation, "explained" (expected friendly) sounds; reflex bands: startle override / orient / notice / ignore | Idle guard spins at a shot; focused soldier doesn't |
| **Vision** | Candidates (spatial hash, FOV zones, horizon & portal prefilters) → **ray scheduler** (global budget, refresh by stage/relevance, fairness floor) → **VisPair** per (observer, target) with per-body-point transmittance → detection accumulator (Glimpse → Noticed → Identified → Recognized) | 1,500 rays/frame min spec |
| **Foliage/smoke/fog** | Transmittance `exp(−Σσ·dl)` marched through an analytic foliage volume grid (σ baked from real leaf geometry), plus smoke/gas/fog fields | Replaces "bush spheres" |
| **Smell** | Wind field; airborne puffs advected by wind; ground trails stamped on nav polygons; cast-and-surge tracking | Creatures, dogs |
| **Special** | Psi sense (through walls, readable), tremor (burrowers), thermal | Species profiles |

Stimulus contract: events stamped with simulation time, coalesced once, delivered lock-free, deterministic order,
truth fields readable only by perception.
→ [02-perception](../02-perception/)

## 6. Memory and beliefs

- **Tracks** per entity: kind, believed identity/descriptor, faction guess, state (Visible/Recent/Lost/Stale),
  Gaussian or **navmesh particle** position belief, velocity, confidence, threat, flags, provenance.
- **Particle filter** (32–64 particles per important track): predict along nav graph with behaviour priors (including
  learned player profile), update with sound wedges/vision/callouts, **negative evidence** from squad viewsheds,
  resample, reinject on collapse; output ≤ 4 modes and **expected reappearance points**.
- **Data association** with gating + identity cues; merges/splits; deliberate fallibility (decoys work).
- **Squad knowledge** via callouts (lossy wedges, delay, masking) → squad picture (triangulation) → faction intel;
  provenance prevents echo chambers.
- **Episodic, spatial, social memory:** episodes, danger/cleared/viewshed maps, relations (recognition-gated).
- **Derived facts** written to the blackboard — the only interface decisions use.
- **Learning & adaptation:** explicit decaying statistics at fight, individual and faction scope → tendencies with
  confidence → bounded hooks into priors, TQS weights, HTN scores, utility, A-Life placement, loadouts.
→ [03-memory-beliefs](../03-memory-beliefs/)

## 7. Decision layer

### 7.1 Dual utility (individual)
Ranked buckets (Emergency > Combat > Squad job > Needs > Idle; creatures: Survival > Combat > Pack > Needs > Idle),
options with enter conditions (constraints) and 2–5 considerations (input → normalize → 64-sample LUT), product with
compensation, weight × personality × seeded jitter, commitment bonus, switch margin, min duration, cooldowns, pruning
by upper bound, target generators for per-target options. Evaluated 5–10 Hz staggered + on interrupt events.
Weights are fitted from **decision fixtures** (log-space linear constraints) and verified by scenarios.
→ [utility-ai](../04-decision/utility/utility-ai.md), [weight-fitting](../04-decision/utility/weight-fitting.md)

### 7.2 HFSM runtime (execution)
Authored in the **UE StateTree editor** with a custom schema (only AI descriptor structs, no BP tasks); **cooked** to
flat arrays (states, transitions, tasks, considerations, bytecode, param blobs, memory offsets with sibling unions).
Semantics: all states on the active path tick; transitions collected along the path (priority, tie → shallower);
completion bubbles; cooldowns. Tasks are **verbs** (native vtables: Enter/Tick/Exit, param layout, memory size;
registry hash). Agents waiting on tickets are skipped.
→ [hfsm-runtime](../04-decision/hfsm/hfsm-runtime.md), [statetree-authoring](../04-decision/hfsm/statetree-authoring.md),
[verbs](../04-decision/hfsm/verbs.md)

### 7.3 Squad and platoon HTN
Planner over a compact squad world state (flags + values), iterative DFS with copy-on-write state, decomposition
budget, method trace for commitment, utility scoring among valid methods, faction **doctrine** layers.
Primitives are **orders** (assign role, post job, move element via TQS, wait-until sync, callout, shift/lift fire).
Plans are phases with sync points. Replans on triggers and invariant violations.
→ [squad-htn](../04-decision/htn/squad-htn.md), [domains](../04-decision/htn/domains/)

### 7.4 Job board, claims, tokens
Single-writer allocator per squad/POI; jobs with `maxClaimants`, leases, heartbeats; attack tokens cap simultaneous
attackers; target allocation spreads fire. Same board for combat, daily-life duties and creature packs.
→ [job-board-and-claims](../05-squads-factions/job-board-and-claims.md)

## 8. Spatial reasoning

- **Per-tile generation on stream-in (workers):** cover points (16-direction cover masks, height class, peek flags,
  protection material), terrain horizon grid (16 angles per cell), crests/military crests, tree lines, covered lines,
  danger areas, key terrain, foliage volumes, room/portal graph and sound tables, nav links (vault, climb, door,
  window, jump, ladder, drop).
- **Runtime layers:** influence maps (threat, danger memory, control), squad viewsheds and **estimated enemy
  viewsheds**, hazard fields.
- **Path cost profiles** handed to Recast: exposure, danger, concealment, water, hazards (forecast windows).
- **TQS:** generators → cheap filters/scores → nav stage (one bounded Dijkstra per context) → branch-and-bound prune
  → top-K ray tests → selection (Best, TopN, WeightedRandomTopN, DistinctSpaced). Batched across agents, squad cache,
  query LOD variants, emergency lane. Authored in the EQS editor with descriptor classes (or own asset), cooked.
→ [06-spatial-reasoning](../06-spatial-reasoning/)

## 9. Combat

- **Engagement decision:** aimed / snap / suppressive / recon by fire / covering / blind / wallbang / warning / hold;
  ROE, friendly-fire lanes, value vs exposure.
- **Aim model:** a dynamic controller — acquisition (Fitts + exponential convergence), error floor (stance, support,
  weapon, fatigue, wounds, stress), tracking penalty, Ornstein–Uhlenbeck wander, recoil (same pattern as player)
  with partial compensation, suppression flinch; aim points only from visible VisPair points; lead and holdover with
  range-estimation error; bullets go where the barrel points.
- **Trigger control:** fire when projected self-error < acceptable error × urgency; bursts; cadence by recoil recovery.
- **Hands arbitration:** one hands channel; verbs declare requirements; `EnsureHands` inserted automatically.
- **Open-terrain tactics:** tactical picture (fire superiority, range band, force ratio, exposure, covered approach,
  terrain class, stalemate), fix-and-flank, bounding, counter-sniper, break contact, defend, ambush, platoon ops;
  hard rule: no open-ground crossing in contact without smoke or fire superiority; desired band 30–150 m.
→ [07-combat](../07-combat/)

## 10. Movement and animation coupling

Intents (move/aim/look/lean/stance/traverse) as separate body channels with limits; capsule-driven locomotion with
human kinematics (same component as player), ORCA avoidance on a Flecs-owned movement grid, formations, arrival poses;
root motion + warping only for discrete actions (cover entry, traversal, stumble); cover = position + stance + lean
(no sticky cover); generated nav links with reservations; perception and ballistics use animated eye/muzzle;
footsteps from animation events become sound stimuli.
→ [08-movement-animation](../08-movement-animation/)

## 11. Psychology

Traits → long-term state (hardening, trauma, grudges, bravado, substances) → short-term (stress ≠ morale, fear, anger,
pain) → squad state (squad morale, cohesion, leadership). State machine Steady → Shaken → Pinned / Wavering → Broken
with hysteresis; breakdown outcome by personality × situation (rout, surrender, panic, berserk, play dead); contagion
via perception; rally; compliance with orders; voice commands with compliance checks; surrender/prisoner flows
(player and AI vs AI, real jail POIs); fake surrender only with deceit + weapon + opportunity + tells.
→ [10-psychology](../10-psychology/)

## 12. Creatures

Same core; drive-based utility (hunger, fear, aggression, curiosity, pack bond, pain) and courage-vs-threat;
pack HTN with roles and rotating attack tokens; archetypes with readable tells; melee with real hit volumes,
predicted lunges, committed charges, **grabs** (harsh but telegraphed, pile-on allowed, always escapable in
principle); psi (phantom stimuli fool AI beliefs, NPC control, player control that can harm teammates);
smart hazards (sensor + rule HFSM); locomotion (quadrupeds/jumps, climbers on surface graphs, fliers on altitude
layers/SVO, burrowers, phasing); ecology with **population records**, lairs, food chain, migration; procedural +
emergent legends; taming anything via data; swarms with one brain, flow fields and density beyond budget.
→ [11-creatures](../11-creatures/)

## 13. Environment

One `HazardDef` for everything (footprint, time profile, drift, effects, counters, signatures, knowledge rule,
responses). Awareness via perception, knowledge or instinct → **hazard tracks** → urgency tiers (critical → reflex +
Emergency bucket; tactical → costs/TQS/HTN; strategic → A-Life). Key input `TimeToEffect / TimeToEscape`.
Grenades (signatures, rest/fuse prediction, escape/prone/throw-back), fire cells with wind spread and forecasts,
anomalies (detectors, bolt probing), radiation, gas drift, emissions with shelter reservations, ambient modifiers
(light, rain noise floor, fog opacity, wind, thunder masking).
→ [12-environment](../12-environment/)

## 14. Daily life

Activities (HFSM subtrees) advertised by smart objects with slots; POI duty rosters post duties on the job board;
free-time utility over needs (physical, psychological, economic, agenda); role-based scenes with a scene clock;
layered interrupts with resume; signatures (music raises noise floor, campfire light); covert agendas planned with
"unobserved" beliefs; schedules by faction culture; abstract at very far tier.
→ [13-daily-life](../13-daily-life/)

## 15. A-Life and LOD

World graph generated from the world seed (regions, POIs, activity slots, travel network); agent/squad records with
intent as the tier bridge; very-far **discrete-event** simulation (arrivals, activity ends, need thresholds,
encounters, combat rounds); statistical combat calibrated against near-tier arenas; inflow-driven population with
species floors and faction destruction with re-emergence events (ADR-0013); economy; far tier as light ECS with sampled shots; promotion with catch-up, invisible placement via
TQS, mid-fight joins; relevance with hysteresis and budgets; squad as the unit of LOD.
→ [09-alife-lod](../09-alife-lod/)

## 16. Toolchain

| Tool | Purpose |
|---|---|
| Cooker | Assets → validated flat binaries (LUTs, bytecode, offsets, hashes), dependency graph for CI |
| Editors | Blackboard layout, utility profiles (+ fixtures and solver), HTN domains (+ plan preview), TQS (+ viewport preview), perception/species profiles, activities & smart objects, doctrines |
| Debugging | Trace system (levels, ring buffers), in-game overlay, inspectors, timeline & `.aitrace`, deterministic replay, editor live debug, A-Life map, anomaly detectors |
| Testing | Headless sim, mock ports, property/fuzz tests, scenario DSL with temporal assertions, statistical arenas, sensitivity sweeps, KPI regression, perf ladders |
→ [14-tools](../14-tools/), [15-testing-quality](../15-testing-quality/)

## 17. Performance (min spec, 60 fps)

| Budget | Avg | Peak |
|---|---|---|
| AI thread | ≤ 8 ms | ≤ 11 ms |
| Shared workers (core-time) | ≤ 4 ms | ≤ 6.5 ms |
| Flecs-side AI work | ≤ 0.8 ms | ≤ 1.2 ms |
| Near human / far agent | ≤ 45 µs / ≤ 2 µs | ≤ 120 µs / ≤ 4 µs |
| Rays per frame | 1,500 (fairness floor always on) | — |
| Memory (shipping) | ~35 MB | — |
→ [16-performance](../16-performance/)

## 18. Modding

Data layering by ID with method injection and merge order; validation by the same cooker (hashes for verb/operator/
test registries and blackboard layouts); sandboxed scripts (Lua/WASM) through narrow low-rate hooks with time budgets,
belief-only API.
→ [17-modding](../17-modding/)

## 19. Lifecycle of one decision (example)

```
t=0     ECS weapon system emits FSoundEvent(Gunshot) → stimulus bus (coalesced)
+0.35s  arrives at listener (speed of sound) → reception (SNR vs noise floor) → inbox
+0.55s  reflex path: startle/orient → LookIntent command
+0.9s   cognitive path: percept wedge → track/particles → facts (UnexplainedGunfireNear, ThreatDirection)
+0.9s   squad sensors → HTN replan → PostJob(Overwatch), PostJob(Suppress) → allocator assigns
+1.0s   individual utility: TakeCover (0.71) vs DoJob(Suppress) (0.44) → HFSM Reselect
+1.0s   verb MoveToTacticalPoint: TQS ticket → reserve point → nav ticket → MoveAlong command (IntentId)
+1.1s   Flecs drains command → movement → animation → snapshot echoes IntentId progress
...     every step written to the trace with reasons
```

## 20. Glossary and decisions

Terms: [glossary](glossary.md). Decisions: [decisions/](decisions/).
