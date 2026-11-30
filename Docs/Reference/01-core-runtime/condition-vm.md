---
title: Condition VM
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [blackboard-layout.md, ../14-tools/cooker-and-binary-formats.md]
related-adrs: [adr-0002-statetree-editor-custom-runtime, adr-0011-constraints-not-weights]
---

# Condition VM

## Purpose

One tiny stack-based bytecode VM evaluates every authored condition and numeric input in the AI:

- HFSM transition conditions and state enter conditions,
- HTN method preconditions, operator invariants and effects,
- utility option enter conditions and consideration inputs,
- TQS test inputs and filters,
- activity requirements, dialogue-free systemic rules, hazard rules.

One VM means one expression language for designers, one debugger ("why was this false?"), one cook path, one set of tests.

## Responsibilities / Non-goals

**Responsibilities**: compile authored condition lists/expressions to bytecode; evaluate boolean and float programs; explain mode for debugging; safety (bounded execution).
**Non-goals**: general scripting (that's the mod [scripting sandbox](../17-modding/scripting-sandbox.md)); loops; allocation.

## Concepts

- **Program** — a byte sequence ending in `RET`, evaluated against a context (agent blackboard, squad blackboard, snapshot row, optional target).
- **Bool program** — leaves 0/1 on the stack. **Float program** — leaves a float.
- **Predicate** — native C++ function registered by ID (`HasLineOfFireTo`, `JobIsMine`, `IsInRoom`), callable via `CALL_PRED`.
- **Explain mode** — records each leaf's value and the boolean result per sub-expression; used only for focused agents and editor previews.

## Data

### Instruction set

| Opcode | Operands | Effect |
|---|---|---|
| `LOAD_BB_F32` / `_I32` / `_B` | u16 offset | push agent blackboard value |
| `LOAD_SQBB_F32` / ... | u16 offset | push squad blackboard value |
| `LOAD_SNAP_F32` | u16 field | push own snapshot field |
| `LOAD_TGT_F32` | u16 field | push target-specific value (per-target considerations) |
| `PUSH_F32` / `PUSH_I32` | literal | push constant |
| `CMP_LT/LE/GT/GE/EQ/NE` | — | pop 2, push bool |
| `ADD/SUB/MUL/DIV/MIN/MAX/ABS/CLAMP01` | — | arithmetic |
| `AND/OR/NOT` | — | boolean (short-circuit via `JMP_IF_FALSE` / `JMP_IF_TRUE`) |
| `EVENT_SET` | u32 mask | push `(PendingEvents & mask) != 0` |
| `TAG_HAS` | u16 tag | push bool for tag on agent/target |
| `CALL_PRED` | u16 id, u8 argc | call native predicate |
| `CALL_FN` | u16 id | call native float function (distance, angle, exposure lookup) |
| `JMP`, `JMP_IF_FALSE`, `JMP_IF_TRUE` | i16 rel | forward jumps only |
| `RET` | — | end |

Forward-only jumps ⇒ no loops ⇒ guaranteed termination. Max program length 256 instructions; max stack depth 16 (cook-time checked).

### Cooked representation

```cpp
// Sketch
struct FVmProgramRef { uint32 Offset; uint16 Length; uint8 Kind; /* Bool, Float */ };
struct FVmBlob       { TArray<uint8> Code; uint32 LayoutHash; uint32 PredicateRegistryHash; };
```

## Runtime

### Evaluation

```cpp
// Sketch
struct FVmCtx
{
    const uint8* AgentBB; const uint8* SquadBB;
    const FAISnapshotRowView* Self; const FTargetView* Target;
    uint32 PendingEvents;
    FVmExplain* Explain = nullptr;    // non-null only in explain mode
};

float FConditionVM::Eval(const FVmBlob& Blob, FVmProgramRef P, const FVmCtx& C) const
{
    float Stack[16]; int Sp = 0;
    const uint8* Ip = Blob.Code.GetData() + P.Offset;
    const uint8* End = Ip + P.Length;
    while (Ip < End)
    {
        switch (static_cast<EOp>(*Ip++))
        {
        case EOp::LOAD_BB_F32: { uint16 Off = Read16(Ip); Stack[Sp++] = BBRead<float>(C.AgentBB, Off); Explain(C, Off, Stack[Sp-1]); break; }
        case EOp::PUSH_F32:    { Stack[Sp++] = ReadF32(Ip); break; }
        case EOp::CMP_LT:      { float B = Stack[--Sp], A = Stack[--Sp]; Stack[Sp++] = A < B; break; }
        case EOp::AND:         { float B = Stack[--Sp], A = Stack[--Sp]; Stack[Sp++] = (A != 0) && (B != 0); break; }
        case EOp::EVENT_SET:   { uint32 M = Read32(Ip); Stack[Sp++] = (C.PendingEvents & M) != 0; break; }
        case EOp::CALL_PRED:   { uint16 Id = Read16(Ip); uint8 N = *Ip++; Sp -= N; Stack[Sp] = Preds[Id](C, &Stack[Sp], N); ++Sp; break; }
        case EOp::JMP_IF_FALSE:{ int16 Rel = ReadI16(Ip); if (Stack[Sp-1] == 0) Ip += Rel; break; }
        case EOp::RET:         { return Stack[Sp-1]; }
        // ...
        }
    }
    return Stack[Sp-1];
}
```

### Explain mode

When `Explain` is set, each load/compare records `(source name, value, result)`. The debugger renders:

```
Method "FlankAssault" precondition: FALSE
  Outnumber (1.2) >= 1.5        ✗
  FlankRouteExists (true)       ✓
```

Explain mode is enabled only for focused agents (trace level Focused/Full) and in editor previews, so its cost is negligible in normal play.

### Native predicates and functions

Registered at startup with IDs, arity and a description. The registry hash is embedded in cooked blobs; mismatch ⇒ load refused.

```cpp
// Sketch
AI_PREDICATE(HasLineOfFireTo, 1, "True if a cached VisPair point of the target track is visible and the FF lane is clear");
AI_FLOAT_FN(ExposureAt,       1, "Enemy-viewshed exposure at a point (0..1)");
```

Predicates must be pure, cheap (< 1 µs), read only cached data (no port calls).

## Interfaces

| Reads | Writes |
|---|---|
| Blackboards, snapshot row, target view, pending events, cached facts | Nothing (pure); explain buffer in debug |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `VM.MaxProgramLength` | instructions | 256 | 64–512 |
| `VM.MaxStack` | slots | 16 | 8–32 |
| `VM.MaxPredicateCostNs` | ns | 1000 | — (perf gate) |

## Budgets

Typical program: 5–20 instructions, 20–80 ns. Total VM time across all systems target ≤ 0.4 ms per AI tick at peak.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Stack overflow / underflow | Impossible after cook validation; runtime check in dev builds asserts |
| Unknown predicate ID | Load refused (registry hash) |
| Stale entity in predicate args | Predicate returns false |
| NaN | `CLAMP01` and comparisons treat NaN as false; dev assert |

## Debugging

- Explain output in agent inspector, HTN rejected-method view, utility "why not X".
- Editor "expression preview" evaluates a program against slider-controlled blackboard values.
- Disassembler for cooked programs (dev tool).

## Tests & KPIs

- Unit tests per opcode; golden tests: authored expression → expected bytecode.
- Fuzz: random bytecode is rejected by the validator or evaluates safely.
- Property: forward-only jumps ⇒ evaluation terminates within program length steps.
- KPI: VM time per tick (profiling counter).

## Modding

Mods author conditions in the same editor format (cooked with validation). New predicates require native code; script-backed predicates exist via the sandbox but are evaluated at low rate and cached into facts — never directly called from the VM hot path.

## Open questions

- Should frequently-evaluated programs (utility inputs) be JIT-compiled into native lambdas at load time for ~3× speed?

## See also

[Blackboard layout](blackboard-layout.md) · [HFSM runtime](../04-decision/hfsm/hfsm-runtime.md) · [Squad HTN](../04-decision/htn/squad-htn.md) · [Utility AI](../04-decision/utility/utility-ai.md) · [TQS tests](../06-spatial-reasoning/tqs/tests.md)
