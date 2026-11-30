---
title: Vision and Goals
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: []
---

# Vision and Goals

## The one-sentence vision

**AI that behaves like people and animals who live in the Zone — who perceive imperfectly, remember, coordinate,
fear, adapt and act through the same body and rules as the player — at the scale of an open, procedurally generated
world, and built so designers and modders can shape it safely.**

## What the player should feel

| Moment | Feeling | What makes it happen |
|---|---|---|
| Approaching a camp at night | "They're singing, I can sneak up" — then a guard's head turns at a snapped branch | Daily life, music masking noise floor, attention model, reflex head turn |
| Sniping a patrol at 350 m | "They vanished into dead ground… where will they come from?" | Counter-sniper drill, terrain analysis, patient flank via dead ground |
| Holding a house | "They didn't walk into my doorway again — they're sieging me" | Danger memory, HTN method switch Siege vs ClearBuilding |
| Fighting a squad | "One suppresses, two move — they're flanking left" | Squad HTN, job board, fire superiority, fix-and-flank |
| Hit by an AI | "Fair — I peeked the angle he was holding" | Visibility-gated aim, perception delays, held angles, trace explains every hit |
| Hiding in a bush | "Smart cover, but my muzzle flash gave me away" | Foliage density field, light/sound stimuli, beliefs without vision |
| Wolves at dusk | "They're downwind… they're circling, one lunges at a time" | Smell & wind, pack HTN, attack tokens, telegraphed melee |
| Returning to a region | "They remember me — ambush on my usual road" | Learning & adaptation, faction intel, A-Life placement |
| Hearing a distant battle | "There's a real fight over the hill" — and arriving mid-battle | Far tier, A-Life statistical combat, tier transitions |

## Goals

1. **Believable humans and creatures.** Imperfect perception (delays, errors, attention), memory and beliefs,
   psychology (morale, fear, surrender), daily life.
2. **Tactics that work in open terrain** — the FEAR problem solved by squad/platoon manoeuvre plus terrain reasoning.
3. **Fairness.** The AI never cheats: no truth leaks, no hidden accuracy bonuses, hits only on visible body parts,
   symmetric senses with the player.
4. **Scale.** ~100 near agents at 60 fps on PC min spec, ~500 far, thousands simulated very far (A-Life).
5. **Robust and tunable.** Constraints separate from weights, bounded inputs, hysteresis, automated behaviour
   regression, sensitivity analysis. Changing a weight never breaks safety.
6. **Debuggable.** Every decision explainable ("why?" trace), deterministic replay, live editor debugging.
7. **Moddable.** Data-driven assets with layering and validation; sandboxed scripts for rare logic.
8. **Engine-independent core.** The AI core talks to the world only through ports; default UE implementations exist
   for prototyping and editor previews, game implementations use Box3D, Recast and Flecs.

## Non-goals

- Designing navigation algorithms (Recast provides paths; we provide costs and consume corridors).
- Designing the ECS, physics, animation, rendering or replication frameworks (we define contracts with them).
- Player-character psychology effects (player systems; we only share the `Psyche` component definition).
- Social/dialogue content design (dialogue trees read AI state; their authoring is outside this layer).
- Machine-learned behaviour policies (learning is explicit statistics — see ADR-0010).

## Key constraints (decided)

| Constraint | Value |
|---|---|
| Platform | PC only, 60 fps; dedicated servers for co-op/MP |
| AI threading | 1 dedicated AI thread (60 Hz) + budgeted time on shared job workers |
| Peak counts | ~100 near, ~500 far, thousands very far |
| Physics / nav / ECS | Box3D / Recast (path provider) / Flecs (body in ECS, brain in AI-owned SoA pools) |
| Decision stack | Squad HTN → individual dual utility → HFSM execution (StateTree editor, custom runtime) |
| Learning | Explicit, bounded, decaying statistics; readable to the player |
| Mods | Data + sandboxed scripts (never in hot loops) |

## Success criteria

- Behaviour KPIs within target bands (engagement range 30–150 m, zero false-hostile fire, oscillation < target,
  grenade reaction outcomes, etc. — see [KPI catalogue](../15-testing-quality/kpi-catalogue.md)).
- AI thread ≤ 8 ms average / ≤ 11 ms peak at 100 near on min spec ([budgets](../16-performance/budgets.md)).
- Every "how did he hit me?" / "why did he do that?" answerable from the trace.
- Designers tune behaviour through assets and fixtures without engineering help for routine changes.

## See also

[Architecture overview](architecture-overview.md) · [Technical description](technical-description.md) ·
[Principles](principles.md) · [Roadmap](../20-roadmap/milestones.md)
