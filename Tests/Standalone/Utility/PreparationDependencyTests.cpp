#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace
{
void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Preparation dependency failure: %s\n", Message);
		std::abort();
	}
}

void CheckBlackboard()
{
	using namespace Nexus::Blackboard;
	using Nexus::RuntimeSupport::FFallibleAllocation;
	const std::array<FBlackboardKeyDefinition, 3> Keys{{
		{"HasThreat", EBlackboardValueType::Bool, false, 1},
		{"ThreatDistance", EBlackboardValueType::Float32, 0.0F, 1},
		{"Ammo", EBlackboardValueType::Int32, std::int32_t{30}, 2}
	}};
	FBlackboardLayoutDefinition Definition{EBlackboardKind::Agent, Keys};
	FBlackboardPreparation Measurement;
	const std::size_t BeforeMeasure = FFallibleAllocation::AllocationAttempts();
	Require(FBlackboardLayout::MeasurePreparation(Definition, Measurement).Error == EBlackboardLayoutError::None,
		"Blackboard measurement");
	Require(Measurement.AllocationCount == 4 && BeforeMeasure == FFallibleAllocation::AllocationAttempts(),
		"Blackboard measurement performs no allocations");
	FBlackboardLayout Active;
	Require(Active.Prepare(Definition).Error == EBlackboardLayoutError::None, "Blackboard preparation");
	Require(Active.GetPreparedStorageBytes() == Measurement.ReservedBytes, "Blackboard exact storage measurement");
	const std::array<std::byte, 16> Defaults{std::byte{30}};
	Require(Active.GetHash() == 0x2B7D7B7C && Active.GetStride() == 16
		&& std::ranges::equal(Active.GetDefaultBytes(), Defaults), "Blackboard golden hash and defaults");
	Require(Active.GetKey(0)->Name == "Ammo" && Active.GetKey(0)->Offset == 0
		&& Active.GetKey(1)->Name == "ThreatDistance" && Active.GetKey(1)->Offset == 4
		&& Active.GetKey(2)->Name == "HasThreat" && Active.GetKey(2)->Offset == 8,
		"Blackboard canonical ids and offsets");
	for (std::size_t Index = 0; Index < Measurement.AllocationCount; ++Index)
	{
		FBlackboardLayout Candidate;
		{
			const Nexus::RuntimeSupport::FAllocationFailureScope Failure(Index);
			const std::size_t Before = FFallibleAllocation::AllocationAttempts();
			Require(Candidate.Prepare(Definition).Error == EBlackboardLayoutError::AllocationFailure,
				"Blackboard injected allocation failure");
			Require(FFallibleAllocation::AllocationAttempts() - Before == Index + 1,
				"Blackboard every allocation reached");
		}
		Require(!Candidate.IsPrepared() && Candidate.GetPreparedStorageBytes() == sizeof(Candidate),
			"Blackboard failed candidate frees storage");
		Require(Active.GetHash() == 0x2B7D7B7C && std::ranges::equal(Active.GetDefaultBytes(), Defaults),
			"Blackboard active layout survives failed candidate");
		Require(Candidate.Prepare(Definition).Error == EBlackboardLayoutError::None,
			"Blackboard candidate retry");
	}
	Definition.Limits.MaxPreparationBytes = Measurement.ReservedBytes;
	FBlackboardLayout Exact;
	Require(Exact.Prepare(Definition).Error == EBlackboardLayoutError::None, "Blackboard exact budget");
	--Definition.Limits.MaxPreparationBytes;
	FBlackboardPreparation Sentinel{123, 456};
	const std::size_t BeforeReject = FFallibleAllocation::AllocationAttempts();
	Require(FBlackboardLayout::MeasurePreparation(Definition, Sentinel).Error == EBlackboardLayoutError::CapacityExceeded
		&& Sentinel.ReservedBytes == 123 && Sentinel.AllocationCount == 456, "Blackboard budget preserves measurement");
	FBlackboardLayout Rejected;
	Require(Rejected.Prepare(Definition).Error == EBlackboardLayoutError::CapacityExceeded,
		"Blackboard budget rejection");
	Definition.Limits.MaxKeys = 2;
	Require(Rejected.Prepare(Definition).Error == EBlackboardLayoutError::TooManyKeys, "Blackboard count limit");
	Require(BeforeReject == FFallibleAllocation::AllocationAttempts(), "Blackboard limits precede allocation");
	Definition.Limits = {};
	Definition.Limits.MaxAgentBytes = 8;
	Require(Rejected.Prepare(Definition).Error == EBlackboardLayoutError::StrideTooLarge, "Blackboard stride limit");
	FBlackboardLayout OwnedNames;
	{
		std::string Name(128, 'x');
		const std::array<FBlackboardKeyDefinition, 1> Temporary{{{Name, EBlackboardValueType::Bool, true, 1}}};
		Require(OwnedNames.Prepare({EBlackboardKind::Agent, Temporary}).Error == EBlackboardLayoutError::None,
			"Blackboard copies source name");
	}
	const std::array<char, 128> SearchName = [] { std::array<char, 128> Value{}; Value.fill('x'); return Value; }();
	Require(OwnedNames.FindKey(std::string_view{SearchName.data(), SearchName.size()}) != nullptr,
		"Blackboard name arena outlives destroyed source without null terminator");
	const std::array<FBlackboardKeyDefinition, 1> Invalid{{{"", EBlackboardValueType::Bool, false, 1}}};
	const std::size_t BeforeInvalid = FFallibleAllocation::AllocationAttempts();
	Require(Rejected.Prepare({EBlackboardKind::Agent, Invalid}).Error == EBlackboardLayoutError::EmptyName
		&& BeforeInvalid == FFallibleAllocation::AllocationAttempts(), "Blackboard invalid name precedes allocation");
	std::string LongName(std::size_t{std::numeric_limits<std::uint16_t>::max()} + 1, 'x');
	std::array<FBlackboardKeyDefinition, 1> BadDefault{{{LongName, EBlackboardValueType::Bool, false, 1}}};
	const std::size_t BeforeBounds = FFallibleAllocation::AllocationAttempts();
	Require(Rejected.Prepare({EBlackboardKind::Agent, BadDefault}).Error == EBlackboardLayoutError::NameTooLong,
		"Blackboard encoded name width overflow");
	BadDefault[0] = {"Float", EBlackboardValueType::Float32, std::numeric_limits<float>::infinity(), 1};
	Require(Rejected.Prepare({EBlackboardKind::Agent, BadDefault}).Error == EBlackboardLayoutError::NonFiniteDefault,
		"Blackboard nonfinite default");
	BadDefault[0] = {"Mismatch", EBlackboardValueType::Int32, false, 1};
	Require(Rejected.Prepare({EBlackboardKind::Agent, BadDefault}).Error == EBlackboardLayoutError::DefaultTypeMismatch
		&& BeforeBounds == FFallibleAllocation::AllocationAttempts(), "Blackboard default validation precedes allocation");
	FBlackboardLayout Empty;
	const std::size_t BeforeEmpty = FFallibleAllocation::AllocationAttempts();
	Require(Empty.Prepare({}).Error == EBlackboardLayoutError::None && Empty.GetHash() == 0x11D51F2C
		&& Empty.GetPreparedStorageBytes() == sizeof(Empty)
		&& BeforeEmpty == FFallibleAllocation::AllocationAttempts(), "Blackboard empty allocation count");
}

void CheckCondition()
{
	using namespace Nexus::ConditionVM;
	using Nexus::RuntimeSupport::FFallibleAllocation;
	const std::array<std::byte, 3> Bytes{std::byte{static_cast<unsigned char>(EConditionOpcode::PushBool)},
		std::byte{1}, std::byte{static_cast<unsigned char>(EConditionOpcode::Return)}};
	const FConditionProgramDefinition Definition{.Bytes = Bytes};
	FConditionPreparation Measurement;
	const std::size_t Before = FFallibleAllocation::AllocationAttempts();
	Require(FConditionProgram::MeasurePreparation(Definition, Measurement).Error == EConditionPrepareError::None
		&& Measurement.AllocationCount == 1 && Before == FFallibleAllocation::AllocationAttempts(),
		"VM allocation-free measurement");
	FConditionProgram Active;
	Require(Active.Prepare(Definition).Error == EConditionPrepareError::None
		&& Active.GetPreparedStorageBytes() == Measurement.ReservedBytes, "VM measured storage");
	bool bOutput = false;
	Require(Active.Evaluate({}, bOutput).Error == EConditionEvalError::None && bOutput, "VM literal reference result");
	FConditionProgram Candidate;
	{
		const Nexus::RuntimeSupport::FAllocationFailureScope Failure(0);
		const std::size_t BeforeFailure = FFallibleAllocation::AllocationAttempts();
		Require(Candidate.Prepare(Definition).Error == EConditionPrepareError::AllocationFailure
			&& BeforeFailure + 1 == FFallibleAllocation::AllocationAttempts(), "VM injected allocation failure");
		bOutput = false;
		Require(Candidate.Evaluate({}, bOutput).Error != EConditionEvalError::None && !bOutput,
			"VM failed candidate preserves caller output");
		Require(Active.Evaluate({}, bOutput).Error == EConditionEvalError::None && bOutput,
			"VM prior program survives failed candidate");
	}
	Require(!Candidate.IsPrepared() && Candidate.GetPreparedStorageBytes() == sizeof(Candidate)
		&& Candidate.Prepare(Definition).Error == EConditionPrepareError::None, "VM retry after allocation failure");
	Require(Candidate.GetInstructionCount() == 2, "VM decoded instruction parity");
	FConditionPreparation Sentinel{123, 456};
	Require(FConditionProgram::MeasurePreparation({}, Sentinel).Error == EConditionPrepareError::EmptyBytecode
		&& Sentinel.ReservedBytes == 123 && Sentinel.AllocationCount == 456, "VM invalid measurement preserves output");
	std::array<std::byte, FConditionAbi::MaxBytecodeBytes + 1> Excess{};
	Require(FConditionProgram::MeasurePreparation({.Bytes = Excess}, Sentinel).Error == EConditionPrepareError::ByteLimitExceeded,
		"VM byte limit");
	std::array<std::byte, FConditionAbi::MaxInstructions + 1> Instructions{};
	Instructions.fill(std::byte{static_cast<unsigned char>(EConditionOpcode::Not)});
	FConditionPreparation Bounded;
	Require(FConditionProgram::MeasurePreparation({.Bytes = Instructions}, Bounded).Error == EConditionPrepareError::None,
		"VM measurement is bounded reservation, not verification");
	FConditionProgram ExcessProgram;
	Require(ExcessProgram.Prepare({.Bytes = Instructions}).Error == EConditionPrepareError::InstructionLimitExceeded,
		"VM instruction bound preserves verifier status");
	Require(Active.Prepare(Definition).Error == EConditionPrepareError::AlreadyPrepared,
		"VM sealed program unchanged");
}
}

void RunPreparationDependencyTests()
{
	CheckBlackboard();
	CheckCondition();
}
