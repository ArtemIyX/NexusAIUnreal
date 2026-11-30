---
title: StateTree authoring and cooker
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [hfsm-runtime.md, verbs.md, ../../01-core-runtime/blackboard-layout.md, ../../14-tools/cooker-and-binary-formats.md]
related-adrs: [adr-0002]
---

# StateTree authoring and cooker

## Purpose

Explains how designers author behaviour in the **UE StateTree editor** with a custom schema, and how the **cooker** turns those assets into the flat binary executed by our HFSM runtime. Also defines the phase-1 path (stock StateTree on the game thread) used for prototyping.

## Responsibilities / Non-goals

- **Responsible for:** schema, descriptor structs, own parameter types, cooker steps, validation, debug tables, phase-1 adapter.
- **Not responsible for:** runtime semantics (`hfsm-runtime.md`), verb behaviour (`verbs.md`).

## Concepts

```
StateTree editor (UE)  ──cook──►  AIHFSM binary  ──►  Custom runtime (AI thread)
  UAIHfsmSchema                    flat arrays,          batch tick, SoA, tickets
  descriptor structs               resolved offsets
```

**Decision (ADR-0002):** keep Epic's editor (UI, tree view, debugger in phase 1), replace the runtime. If editor-data churn becomes too costly, replace the front-end with an own graph editor; the binary format and runtime stay unchanged.

### Phases

| Phase | Runtime | Purpose |
|---|---|---|
| 1 | Stock StateTree, game thread, near agents only | Prototype behaviours; same descriptor structs |
| 2 | Cooker + custom runtime on AI thread | Shipping path |

In phase 1 each descriptor implements stock `EnterState`/`Tick` through an **adapter** calling the same native verb code.

## Data

### Schema

```cpp
// Sketch
UCLASS() class UAIHfsmSchema : public UStateTreeSchema {
    GENERATED_BODY()
    virtual bool IsStructAllowed(const UScriptStruct* S) const override {
        return S->IsChildOf(FAITaskDesc::StaticStruct())
            || S->IsChildOf(FAIConditionDesc::StaticStruct())
            || S->IsChildOf(FAIConsiderationDesc::StaticStruct());
    }
    virtual bool IsClassAllowed(const UClass*) const override { return false; }        // no BP tasks
    virtual bool IsExternalItemAllowed(const UStruct&) const override { return false; } // no actor context
    UPROPERTY(EditAnywhere) TObjectPtr<UAIBlackboardLayout> Blackboard;
};
```

### Own parameter types (instead of StateTree property bindings)

```cpp
// Sketch
UENUM() enum class EAIParamSource : uint8 { Literal, Blackboard, Snapshot };
USTRUCT() struct FAIParamFloat {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) EAIParamSource Source = EAIParamSource::Literal;
    UPROPERTY(EditAnywhere) float Literal = 0.f;
    UPROPERTY(EditAnywhere) FName Key;   // dropdown from UAIBlackboardLayout (details customization)
};
// Also: FAIParamVec, FAIParamEntity, FAIParamTag, FAIParamBool, FAIParamQuery (TQS asset)
```

Reason: StateTree bindings change between engine versions and resolve via reflection at runtime. Own param types cook to `{source, literal | offset}`.

### Task descriptor

```cpp
// Sketch
USTRUCT(meta=(Hidden)) struct FAITaskDesc : public FStateTreeTaskCommonBase {
    GENERATED_BODY()
    virtual FName GetVerb() const PURE_VIRTUAL(, return NAME_None;);
    virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext&, const FStateTreeTransitionResult&) const override; // phase-1 adapter
};

USTRUCT(meta=(DisplayName="Move To Tactical Point")) struct FAITask_MoveToTacticalPoint : public FAITaskDesc {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere) TObjectPtr<UAITacticalQuery> Query;
    UPROPERTY(EditAnywhere) EAIGait Gait = EAIGait::Run;
    UPROPERTY(EditAnywhere) EAIStance Stance = EAIStance::Crouch;
    UPROPERTY(EditAnywhere) EAIPathCostProfile CostProfile = EAIPathCostProfile::MinExposure;
    UPROPERTY(EditAnywhere) EAIArrivePose ArrivePose = EAIArrivePose::None;
    UPROPERTY(EditAnywhere) FAIParamFloat AcceptRadius;
    virtual FName GetVerb() const override { return "MoveToTacticalPoint"; }
};
```

## Runtime (cooker)

```cpp
// Sketch
bool FHfsmCooker::Cook(const UStateTree& Tree, const UAIHfsmSchema& Schema, FHfsmBinary& Out, FCookLog& Log)
{
    const UStateTreeEditorData* Ed = CastChecked<UStateTreeEditorData>(Tree.EditorData);
    Layout = BuildBlackboardLayout(*Schema.Blackboard);

    TArray<const UStateTreeState*> Order; TMap<FGuid, uint16> Index;
    FlattenBFS(Ed->SubTrees, Order, Index);                 // children contiguous; linked subtrees inlined

    for (int32 i = 0; i < Order.Num(); ++i) {               // states, tasks, considerations, enter conditions
        const UStateTreeState& S = *Order[i];
        FHfsmState& Dst = Out.States.AddDefaulted_GetRef();
        Dst.Parent    = S.Parent ? Index[S.Parent->ID] : 0xFFFF;
        Dst.Selection = MapSelection(S.SelectionBehavior);
        Dst.EnterCondition = CompileConditionList(S.EnterConditions, Log);
        Dst.FirstTask = Out.Tasks.Num();
        uint32 Mem = 0;
        for (const FStateTreeEditorNode& N : S.Tasks) if (!EmitTask(N, Out, Mem, Log)) return false;
        Dst.NumTasks = Out.Tasks.Num() - Dst.FirstTask;
        StateLocalMem[i] = Mem;
        EmitConsiderations(S, Out, Log);
        EmitDebug(S, Out);                                  // index → editor GUID + name
    }
    for (int32 i = 0; i < Order.Num(); ++i)
        for (const FStateTreeTransition& T : Order[i]->Transitions) EmitTransition(T, Index, Out, Log);

    AssignMemoryOffsets(Out, StateLocalMem);                // siblings union
    Out.Header.AgentMemorySize = MaxPathMemory(Out);
    return Validate(Out, Log);
}
```

`EmitTask` looks up the verb in the **verb registry**, writes params according to the verb's cooked `FParamLayout` (reflection only at cook time), and assigns memory offsets.

### Validation rules

| Rule | Severity |
|---|---|
| Unknown verb / layout mismatch | Error |
| Leaf without tasks | Error |
| Unreachable state | Warning |
| Transition cycle without cooldown | Warning |
| Utility parent with child lacking considerations | Error |
| Agent memory over budget | Error |
| Blackboard key missing or type mismatch | Error |
| Exit path missing for a verb holding resources | Error (verb metadata) |

### Header and hashes

```
Magic 'AIHF', FormatVersion, VerbRegistryHash, BlackboardLayoutHash, AgentMemorySize, counts...
```
Mismatched hashes → load refused with readable error (protects mods).

## Interfaces

- Input: `UStateTree` editor data + `UAIHfsmSchema` + `UAIBlackboardLayout`.
- Output: `.aihfsm` binary + debug table.
- Uses: verb registry, condition VM compiler, LUT baker.

## Parameters

| Parameter | Default |
|---|---|
| Max states per program | 1024 |
| Max depth | 8 |
| Memory budget | 2 KB/agent |

## Budgets

Cook: < 1 s per program. Load: memcpy + header validation.

## Failure modes & fallbacks

- Epic changes editor data → cooker reads only states/tasks/transitions/conditions as `FInstancedStruct`; reference-asset cooker tests on every engine upgrade.
- Fallback plan: own graph editor front-end.

## Debugging

- Debug table: state index → GUID/name, transition index → editor transition.
- Live highlight of active path for the selected PIE agent.

## Tests & KPIs

- Cooker test suite: reference assets → expected binary layout.
- Round-trip: phase-1 and phase-2 runtimes produce the same verb call sequence on scripted scenarios.

## Modding

Modkit editor includes the schema; mods cook programs validated against the shipped verb registry hash.

## Open questions

- Inline vs reference linked subtrees for memory (current: inline).

## See also

`hfsm-runtime.md`, `verbs.md`, `../../14-tools/cooker-and-binary-formats.md`, `../../00-overview/decisions/adr-0002-statetree-editor-custom-runtime.md`
