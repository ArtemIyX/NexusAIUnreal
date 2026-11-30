---
title: Glossary
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: []
---

# Glossary

| Term | Meaning | Main doc |
|---|---|---|
| **A-Life** | Simulation of the world beyond the player: squads, populations, travel, encounters, economy, events | [09-alife-lod](../09-alife-lod/) |
| **Activity** | Something an agent can do (guitar, guard, patrol, sleep, steal), authored as an HFSM subtree with requirements and effects | [activities-and-smart-objects](../13-daily-life/activities-and-smart-objects.md) |
| **Agenda** | Long-term personal goal (get rich, revenge, desert, betray) that produces activities | [needs-and-agendas](../13-daily-life/needs-and-agendas.md) |
| **Arousal** | Physiological alertness 0..1 (relaxed → combat); modulates thresholds and reflexes | [attention-salience-reflexes](../02-perception/attention-salience-reflexes.md) |
| **Attack token** | Permission to actively attack/push a target; caps simultaneous attackers | [attack-tokens-and-targeting](../05-squads-factions/attack-tokens-and-targeting.md) |
| **Attention spotlight** | Focus direction + strength; boosts stimuli inside, penalizes outside | [attention-salience-reflexes](../02-perception/attention-salience-reflexes.md) |
| **Blackboard** | Per-agent/per-squad SoA data with keys defined by a layout asset; cooked offsets | [blackboard-layout](../01-core-runtime/blackboard-layout.md) |
| **Breakdown** | Outcome when morale breaks: rout, surrender, panic, berserk, play dead | [breakdowns](../10-psychology/breakdowns.md) |
| **Bucket (rank)** | Dual-utility priority group; the highest valid bucket wins | [utility-ai](../04-decision/utility/utility-ai.md) |
| **Claim / lease** | Reservation of a job/point/slot with expiry and heartbeat | [reservations-and-leases](../01-core-runtime/reservations-and-leases.md) |
| **Command** | Intent sent from AI to ECS (move, aim, fire, stance, use item); carries an IntentId | [snapshot-and-commands](../01-core-runtime/snapshot-and-commands.md) |
| **Condition VM** | Shared bytecode for conditions/inputs; explain mode for debugging | [condition-vm](../01-core-runtime/condition-vm.md) |
| **Consideration** | Utility input → normalization → curve → [0..1] | [consideration-library](../04-decision/utility/consideration-library.md) |
| **Cooker** | Converts editor assets to validated flat runtime binaries | [cooker-and-binary-formats](../14-tools/cooker-and-binary-formats.md) |
| **Cover mask** | 16-direction bitmask: directions a cover point protects from | [tactical-data-generation](../06-spatial-reasoning/tactical-data-generation.md) |
| **Dead ground** | Terrain not visible from a given (enemy) position | [terrain-analysis](../06-spatial-reasoning/terrain-analysis.md) |
| **Derived fact** | Belief-derived value written to the blackboard for decisions | [derived-facts](../03-memory-beliefs/derived-facts.md) |
| **Descriptor** | Identity for an unidentified actor ("masked man with SVD") | [tracks](../03-memory-beliefs/tracks.md) |
| **Doctrine** | Faction-level data layer over HTN domains, weights and rules | [doctrine](../04-decision/htn/doctrine.md) |
| **Drives** | Creature motivations (hunger, fear, aggression, curiosity, pack bond, pain) | [drives-and-courage](../11-creatures/drives-and-courage.md) |
| **Dual utility** | Utility with ranked buckets + weights inside buckets | [utility-ai](../04-decision/utility/utility-ai.md) |
| **Element** | Sub-group of a squad (fire team, base of fire, manoeuvre, support) | [squads-and-elements](../05-squads-factions/squads-and-elements.md) |
| **Enemy viewshed** | Estimated area visible to the enemy, from hypothesis clusters | [influence-maps-and-viewsheds](../06-spatial-reasoning/influence-maps-and-viewsheds.md) |
| **Episode** | Notable remembered event (shot at, teammate killed, robbed) | [episodic-spatial-social](../03-memory-beliefs/episodic-spatial-social.md) |
| **Expected reappearance point** | Where a hidden target would most likely re-emerge; used to hold angles | [navmesh-particle-filter](../03-memory-beliefs/navmesh-particle-filter.md) |
| **Fire superiority** | Squad sensor −1..+1: who suppresses whom | [open-terrain-tactics](../07-combat/open-terrain-tactics.md) |
| **Hazard track** | Belief about a hazard (type, predicted footprint, time to effect) | [hazard-framework](../12-environment/hazard-framework.md) |
| **HFSM** | Hierarchical finite state machine — execution layer (StateTree-authored, custom runtime) | [hfsm-runtime](../04-decision/hfsm/hfsm-runtime.md) |
| **HTN** | Hierarchical task network planner used for squads/platoons/packs | [squad-htn](../04-decision/htn/squad-htn.md) |
| **IntentId** | ID echoed by ECS in the snapshot to report a command's progress | [snapshot-and-commands](../01-core-runtime/snapshot-and-commands.md) |
| **Job / job board** | Squad/POI task with claimants; allocated by a single writer | [job-board-and-claims](../05-squads-factions/job-board-and-claims.md) |
| **Method trace** | Indices of methods chosen at each HTN level; used for commitment | [squad-htn](../04-decision/htn/squad-htn.md) |
| **Near / far / very far** | Simulation LOD tiers | [lod-tiers-and-relevance](../09-alife-lod/lod-tiers-and-relevance.md) |
| **Negative evidence** | Lowering belief weight where observers see nothing | [navmesh-particle-filter](../03-memory-beliefs/navmesh-particle-filter.md) |
| **Noise floor** | Per-listener masking level | [hearing-reception-masking](../02-perception/hearing-reception-masking.md) |
| **Percept** | Interpreted stimulus with uncertainty (wedge, class, confidence) | [perception-overview](../02-perception/perception-overview.md) |
| **Phantom stimulus** | Psi-injected fake stimulus that fools beliefs | [psi-and-phantoms](../11-creatures/psi-and-phantoms.md) |
| **Population record** | Aggregated creatures per species/region (materialized on promotion) | [ecology-and-populations](../11-creatures/ecology-and-populations.md) |
| **Port** | Interface through which AI reaches the world | [ports-and-contracts](../01-core-runtime/ports-and-contracts.md) |
| **Provenance** | Source chain of a belief (who saw/heard/told, when) | [squad-knowledge-and-comms](../03-memory-beliefs/squad-knowledge-and-comms.md) |
| **Record** | Persistent tier-independent agent/squad data | [records-and-persistence](../09-alife-lod/records-and-persistence.md) |
| **Relevance** | Score deciding an agent's tier and update rates | [lod-tiers-and-relevance](../09-alife-lod/lod-tiers-and-relevance.md) |
| **Scene** | Multi-role synchronized activity (guitar + listeners, card game) | [scenes](../13-daily-life/scenes.md) |
| **Smart hazard** | Non-agent exotic entity with sensors + rule HFSM | [smart-hazards](../11-creatures/smart-hazards.md) |
| **Smart object** | World object advertising activities and slots | [activities-and-smart-objects](../13-daily-life/activities-and-smart-objects.md) |
| **Snapshot** | Double-buffered read-only copy of body state for the AI thread | [snapshot-and-commands](../01-core-runtime/snapshot-and-commands.md) |
| **Stimulus** | Raw event (sound, light, smell, damage) emitted by the world | [stimulus-bus](../02-perception/stimulus-bus.md) |
| **Ticket** | Handle for an async query result | [tickets](../01-core-runtime/tickets.md) |
| **TQS** | Tactical Query System (our EQS): generators, tests, scored candidates | [tqs-overview](../06-spatial-reasoning/tqs/tqs-overview.md) |
| **Track** | Belief about one entity (may be wrong) | [tracks](../03-memory-beliefs/tracks.md) |
| **Transmittance** | Fraction of visibility through foliage/smoke/fog along a ray | [vision-foliage-density](../02-perception/vision-foliage-density.md) |
| **Verb** | Native HFSM task primitive (Enter/Tick/Exit) | [verbs](../04-decision/hfsm/verbs.md) |
| **VisPair** | Per (observer, target) visibility record — single source of truth for detection and aim | [vision-detection-stages](../02-perception/vision-detection-stages.md) |
| **World graph** | Coarse world representation for A-Life (regions, POIs, slots, travel) | [world-graph](../09-alife-lod/world-graph.md) |
