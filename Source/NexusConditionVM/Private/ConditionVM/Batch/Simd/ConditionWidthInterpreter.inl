// The including backend defines its vector primitives and isolates the interpreter to its ISA target.
namespace Nexus::ConditionVM
{
class NEXUSCONDITIONVM_WIDTH_INTERPRETER
{
public:
	using FBackend = NEXUSCONDITIONVM_WIDTH_BACKEND;
	using FOps = NEXUSCONDITIONVM_WIDTH_OPS;
	using FVector = FOps::FVector;
	using FStaging = TConditionWidthStaging<FBackend::LaneCount>;

	[[nodiscard]] NEXUSCONDITIONVM_WIDTH_TARGET bool Evaluate(const std::span<const FConditionInstruction> Instructions,
		const FConditionLayoutBindings& Layouts, const FBackend::FContexts Contexts,
		FBackend::FWords& OutWords) noexcept
	{
		FStaging::FBindings Bindings;
		if (!FStaging::Bind(Layouts, Contexts, Bindings))
		{
			return false;
		}
		for (const FConditionInstruction& Instruction : Instructions)
		{
			if (Instruction.Opcode == EConditionOpcode::Return)
			{
				NEXUS_CHECKF(Depth == 1, "Condition return requires one stack value");
				std::memcpy(OutWords.data(), &Stack[0], sizeof(Stack[0]));
				return true;
			}
			if (!Step(Instruction, Bindings, Contexts))
			{
				return false;
			}
		}
		return false;
	}

private:
	[[nodiscard]] NEXUSCONDITIONVM_WIDTH_TARGET bool Step(const FConditionInstruction& Instruction,
		const FStaging::FBindings& Bindings, const FBackend::FContexts Contexts) noexcept
	{
		switch (Instruction.Opcode)
		{
			case EConditionOpcode::PushBool:
				Push(FOps::Broadcast(Instruction.Immediate != 0 ? TrueWord : 0));
				return true;
			case EConditionOpcode::PushInt32:
			case EConditionOpcode::PushFloat32:
				Push(FOps::Broadcast(Instruction.Immediate));
				return true;
			case EConditionOpcode::LoadAgentBool:
			case EConditionOpcode::LoadAgentInt32:
			case EConditionOpcode::LoadAgentFloat32:
			case EConditionOpcode::LoadSquadBool:
			case EConditionOpcode::LoadSquadInt32:
			case EConditionOpcode::LoadSquadFloat32:
			{
				FBackend::FWords Words;
				if (!FStaging::Load(Instruction, Bindings, Words))
				{
					return false;
				}
				Push(LoadWords(Words));
				return true;
			}
			case EConditionOpcode::CompareLess:
			case EConditionOpcode::CompareLessEqual:
			case EConditionOpcode::CompareGreater:
			case EConditionOpcode::CompareGreaterEqual:
			case EConditionOpcode::CompareEqual:
			case EConditionOpcode::CompareNotEqual:
			{
				const FVector Right = Pop();
				const FVector Left = Pop();
				Push(Instruction.ComparisonType == EConditionValueType::Float32
						 ? FOps::CompareFloat(Instruction.Opcode, Left, Right)
						 : FOps::CompareInteger(Instruction.Opcode, Left, Right));
				return true;
			}
			case EConditionOpcode::Add:
			case EConditionOpcode::Subtract:
			case EConditionOpcode::Multiply:
			case EConditionOpcode::Divide:
			case EConditionOpcode::Min:
			case EConditionOpcode::Max:
				return ApplyFloatBinary(Instruction.Opcode);
			case EConditionOpcode::Abs:
				Push(FOps::And(Pop(), FOps::Broadcast(MagnitudeMask)));
				return true;
			case EConditionOpcode::Clamp01:
				Push(Clamp01(Pop()));
				return true;
			case EConditionOpcode::And:
			case EConditionOpcode::Or:
			{
				const FVector Right = Pop();
				const FVector Left = Pop();
				Push(Instruction.Opcode == EConditionOpcode::And ? FOps::And(Left, Right) : FOps::Or(Left, Right));
				return true;
			}
			case EConditionOpcode::Not:
				Push(FOps::Xor(Pop(), FOps::Broadcast(TrueWord)));
				return true;
			case EConditionOpcode::EventSet:
				Push(TestEvents(Instruction.Immediate, Contexts));
				return true;
			default:
				return false;
		}
	}

	[[nodiscard]] NEXUSCONDITIONVM_WIDTH_TARGET bool ApplyFloatBinary(const EConditionOpcode Opcode) noexcept
	{
		const FVector Right = Pop();
		const FVector Left = Pop();
		if (Opcode == EConditionOpcode::Divide
			&& FOps::Any(FOps::CompareFloat(EConditionOpcode::CompareEqual, Right, FOps::Broadcast(0))))
		{
			return false;
		}
		const FVector Value = FOps::ComputeFloatBinary(Opcode, Left, Right);
		const FVector Exponent = FOps::Broadcast(ExponentMask);
		if (FOps::Any(FOps::CompareInteger(EConditionOpcode::CompareEqual, FOps::And(Value, Exponent), Exponent)))
		{
			return false;
		}
		Push(Value);
		return true;
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector Clamp01(const FVector Value) noexcept
	{
		const FVector Zero = FOps::Broadcast(0);
		const FVector One = FOps::Broadcast(std::bit_cast<std::uint32_t>(1.0F));
		const FVector Lower =
			FOps::Blend(Zero, Value, FOps::CompareFloat(EConditionOpcode::CompareGreater, Value, Zero));
		return FOps::Blend(Lower, One, FOps::CompareFloat(EConditionOpcode::CompareGreater, Lower, One));
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector TestEvents(
		const std::uint32_t Mask, const FBackend::FContexts Contexts) noexcept
	{
		FBackend::FWords Events;
		for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
		{
			Events[Lane] = Contexts[Lane].PendingEvents;
		}
		const FVector Selected = FOps::And(LoadWords(Events), FOps::Broadcast(Mask));
		return FOps::CompareInteger(EConditionOpcode::CompareNotEqual, Selected, FOps::Broadcast(0));
	}

	[[nodiscard]] static NEXUSCONDITIONVM_WIDTH_TARGET FVector LoadWords(const FBackend::FWords& Words) noexcept
	{
		FVector Result;
		static_assert(sizeof(Result) == sizeof(Words));
		std::memcpy(&Result, Words.data(), sizeof(Result));
		return Result;
	}

	NEXUSCONDITIONVM_WIDTH_TARGET void Push(const FVector Value) noexcept
	{
		NEXUS_CHECKF(Depth < FConditionAbi::MaxStackSlots, "Condition stack overflow");
		Stack[Depth] = Value;
		++Depth;
	}

	[[nodiscard]] NEXUSCONDITIONVM_WIDTH_TARGET FVector Pop() noexcept
	{
		NEXUS_CHECKF(Depth != 0, "Condition stack underflow");
		--Depth;
		return Stack[Depth];
	}

	static constexpr std::uint32_t TrueWord = std::numeric_limits<std::uint32_t>::max();
	static constexpr std::uint32_t MagnitudeMask = 0x7FFFFFFF;
	static constexpr std::uint32_t ExponentMask = 0x7F800000;
	FVector Stack[FConditionAbi::MaxStackSlots];
	FConditionStackDepth Depth = 0;
};
}
