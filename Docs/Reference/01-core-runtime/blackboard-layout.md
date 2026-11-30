---
title: Blackboard layout
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [condition-vm.md, ../14-tools/cooker-and-binary-formats.md, ../03-memory-beliefs/derived-facts.md]
related-adrs: [adr-0002-statetree-editor-custom-runtime]
---

# Blackboard layout

## Purpose

The **blackboard** is the per-agent (and per-squad) block of typed values through which AI systems communicate. The **blackboard layout** is an authored asset that defines every key, its type and default. The cooker assigns fixed byte offsets to keys. It is the "ABI" between systems:

- perception and beliefs write facts (`PrimaryThreat`, `ThreatDistance`, `RearThreatProbability`),
- squad HTN writes orders (`Role`, `AssignedJob`, `Sector`),
- utility, HFSM conditions, TQS contexts, verbs read them through cooked offsets.

No system calls another system to ask a question; it reads the blackboard.

## Responsibilities / Non-goals

**Responsibilities**: key definitions, types, defaults, offsets, write ownership, versioning hash.
**Non-goals**: storing large structures (tracks, particles live in their own pools; the blackboard stores handles/summaries).

## Concepts

| Term | Meaning |
|---|---|
| **Key** | Named, typed slot (`ThreatDistance: float`) |
| **Layout** | Ordered set of keys for a blackboard kind (Agent, Squad, Platoon, Creature) |
| **Offset** | Byte offset assigned at cook; runtime reads `Blackboard + Offset` |
| **Writer** | The single system allowed to write a key (enforced by validation) |
| **Fact** | A key written by a belief/derived-facts system (read-only for decisions) |
| **Order** | A key written by squad/platoon layer |
| **Scratch** | Keys a single HFSM subtree uses privately |

### Blackboard kinds

| Kind | Instance | Examples |
|---|---|---|
| Agent | One per near/far agent | `PrimaryThreat`, `ThreatDistance`, `MagFraction`, `Role`, `AssignedJob`, `MoraleState`, `ExposureToThreats`, `TimeToEffect` |
| Squad | One per squad | `ContactState`, `RangeBand`, `FireSuperiority`, `ForceRatio`, `EnemyInBuilding`, `SquadMorale` |
| Platoon | One per platoon op | `PhaseLine`, `ReserveCommitted` |
| Creature | Agent kind variant | `Hunger`, `Fear`, `Courage`, `PackRole` |

## Data

### Authored asset

```cpp
// Sketch — editor-side asset
UENUM() enum class EAIBBType : uint8 { Bool, Int32, Float, Vec3, Entity, TrackRef, JobRef, Tag, Enum8, PointRef };

USTRUCT() struct FAIBlackboardKeyDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) FName      Name;
    UPROPERTY(EditAnywhere) EAIBBType  Type;
    UPROPERTY(EditAnywhere) FString    Default;
    UPROPERTY(EditAnywhere) FName      Writer;      // "Beliefs", "SquadHTN", "Perception", "Subtree:<name>"
    UPROPERTY(EditAnywhere) FName      Category;    // Threat, Self, Squad, Hazard, Social, Scratch
    UPROPERTY(EditAnywhere) FText      Description; // shown in editors and generated reference
    UPROPERTY(EditAnywhere) FFloatRange PhysicalRange; // optional, used by considerations to suggest normalization
};

UCLASS() class UAIBlackboardLayout : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere) EAIBlackboardKind Kind;
    UPROPERTY(EditAnywhere) TArray<FAIBlackboardKeyDef> Keys;
    UPROPERTY(EditAnywhere) TArray<TObjectPtr<UAIBlackboardLayout>> Includes; // shared base layouts
};
```

### Cooked form

```cpp
// Sketch — runtime, no UObjects
struct FBBKeyCooked { uint32 NameHash; uint16 Offset; uint8 Type; uint8 WriterId; };
struct FBBLayoutCooked
{
    uint32 LayoutHash;            // hash(names, types, order) — referenced by every cooked program
    uint16 SizeBytes;
    TArray<FBBKeyCooked> Keys;    // sorted by NameHash for debug lookup
    TArray<uint8> DefaultBlob;    // memcpy'd into new blackboards
};
```

### Offset assignment

Cooker sorts keys by alignment (16 → 8 → 4 → 1) then by name, packs them, pads to 16. Same input ⇒ same layout (stable across cooks).

### Storage at runtime

Agent blackboards are stored SoA-friendly as fixed-size blocks in the brain pool (`SizeBytes` per agent, contiguous), so batch evaluation of utility considerations over agents sharing a layout is cache-friendly.

## Runtime

### Reading and writing

```cpp
// Sketch
template<class T> FORCEINLINE const T& BBRead(const uint8* BB, uint16 Offset) { return *reinterpret_cast<const T*>(BB + Offset); }
template<class T> FORCEINLINE void BBWrite(uint8* BB, uint16 Offset, const T& V)  { *reinterpret_cast<T*>(BB + Offset) = V; }

// Cooked param in a verb:
// FAIParamCooked<float> { uint8 Source; float Literal; uint16 Offset; }
template<class T> T Read(const FVerbCtx& C, const FAIParamCooked<T>& P)
{
    switch (P.Source)
    {
        case EAIParamSource::Literal:    return P.Literal;
        case EAIParamSource::Blackboard: return BBRead<T>(C.Blackboard, P.Offset);
        case EAIParamSource::Snapshot:   return C.Snap.ReadField<T>(C.Agent, P.Offset);
    }
}
```

### Write ownership

- Each key has exactly one writer system (validated at cook). Example: `ThreatDistance` written only by derived facts; `Role` only by the squad allocator.
- Within a tick, writers run in a fixed phase order (beliefs before utility before HFSM), so readers see a consistent tick view.
- Scratch keys are owned by a subtree and reset on subtree exit.

### Entity/track references

`Entity`, `TrackRef`, `JobRef`, `PointRef` keys store generation-safe handles. Readers must resolve them; stale ⇒ treat as empty.

## Interfaces

| Read by | Written by |
|---|---|
| Utility considerations, HFSM conditions, verbs params, TQS contexts, squad sensors, condition VM | Derived facts, perception summaries, squad HTN/allocator, morale, hazards, subtree scratch |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `BB.AgentMaxBytes` | bytes | 512 | 256–2048 |
| `BB.SquadMaxBytes` | bytes | 1024 | 512–4096 |
| `BB.MaxKeys` | keys | 256 | 64–512 |

## Budgets

Memory: 512 B × 600 agents ≈ 0.3 MB. Reads are single loads; no hashing at runtime.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Program cooked against a different layout hash | Load refused with readable error naming the asset |
| Two writers declared for a key | Cook error |
| Reader references missing key | Cook error |
| Stale handle in a key | Resolves to empty; consumers treat as "no value" |

## Debugging

- Agent inspector shows the full blackboard with categories, writer and last-write tick.
- Diff view: blackboard changes between two ticks.
- Generated reference [reference/README.md](../reference/README.md) lists all keys with descriptions (facts catalogue).

## Tests & KPIs

- Golden test: layout cook is stable (same offsets for same input).
- Validation tests: single-writer rule, unknown key references.
- KPI: blackboard size per kind (keep under cap).

## Modding

Mods may **add** keys in an extension layout (appended section, own hash) for script-written facts; they cannot change or remove base keys. Mod programs reference the combined hash.

## Open questions

- Should derived facts be computed lazily (on first read per tick) to save work for agents whose utility doesn't run this tick?

## See also

[Condition VM](condition-vm.md) · [Derived facts](../03-memory-beliefs/derived-facts.md) · [Blackboard layout editor](../14-tools/editors/blackboard-layout-editor.md) · [Cooker](../14-tools/cooker-and-binary-formats.md)
