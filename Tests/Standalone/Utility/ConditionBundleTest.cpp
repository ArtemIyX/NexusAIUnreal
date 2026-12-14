#include "ConditionVM/ConditionBundle.h"
#include "ConditionVM/Bundle/ConditionBundleCodec.h"
#include "Blackboard/BlackboardBoard.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <thread>

using namespace Nexus::ConditionVM;
using namespace Nexus::Blackboard;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (false)
struct FBundleFixture
{
	char DistanceName[9] = "Distance", ThreatName[10] = "HasThreat";
	std::array<FBlackboardKeyDefinition, 2> Agent;
	std::array<FBlackboardKeyDefinition, 1> Squad;
	std::array<std::uint8_t, 8> BoolCode{0x10, 4, 0, 0x13, 0, 0, 0x30, 0x7f};
	std::array<std::uint8_t, 10> FloatCode{0x12, 0, 0, 0x03, 0, 0, 0, 0x40, 0x2b, 0x7f};
	std::array<FConditionBundleProgramInput, 2> Programs;
	FConditionBundleInput Input;
	bool Prepare()
	{
		Agent = {{{DistanceName, EBlackboardValueType::Float32, 2.0f, 1}, {ThreatName, EBlackboardValueType::Bool, true, 1}}};
		Squad = {{{"Enabled", EBlackboardValueType::Bool, true, 2}}};
		FBlackboardLayout A, S;
		if (A.Prepare({EBlackboardKind::Agent, Agent}).Error != EBlackboardLayoutError::None || S.Prepare({EBlackboardKind::Squad, Squad}).Error != EBlackboardLayoutError::None) { return false; }
		Programs[0] = {7, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{BoolCode}), A.GetHash(), S.GetHash()}};
		Programs[1] = {3, {FConditionAbi::Version, EConditionResultKind::Float32, std::as_bytes(std::span{FloatCode}), A.GetHash(), {}}};
		Input = {{11, 3}, Agent, Squad, Programs}; return true;
	}
};
bool Evaluate(const FConditionBundle& Bundle)
{
	std::array<std::byte, 16> ABytes, SBytes;
	FBlackboardBoard A, S;
	if (A.Initialize(Bundle.GetAgentLayout(), ABytes) != EBlackboardAccessError::None || S.Initialize(Bundle.GetSquadLayout(), SBytes) != EBlackboardAccessError::None) { return false; }
	bool B = false; float F = -1;
	const FConditionContext Context{A.GetView(), S.GetView()};
	const auto* BP = Bundle.FindProgram(7); const auto* FP = Bundle.FindProgram(3);
	return BP && FP && BP->GetLayoutBindings().Agent == &Bundle.GetAgentLayout() && BP->GetLayoutBindings().Squad == &Bundle.GetSquadLayout()
		&& BP->Evaluate(Context, B).Error == EConditionEvalError::None && B && FP->Evaluate(Context, F).Error == EConditionEvalError::None && F == 1;
}
int main()
{
	FBundleFixture F; REQUIRE(F.Prepare());
	FConditionBundleLimits Limits; FConditionBundleCapacity Capacity;
	const auto Before = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FConditionBundle::Measure(F.Input, Limits, Capacity).Status == EConditionBundleStatus::Ready
		&& Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FConditionBundleLease Bundle;
	REQUIRE(FConditionBundle::Prepare(F.Input, Limits, Bundle).Status == EConditionBundleStatus::Ready
		&& Bundle->GetRetainedBytes() == Capacity.ReservedBytes && Bundle->GetCanonicalBytes().size() == Capacity.CanonicalBytes && Evaluate(*Bundle));
	const auto Sites = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(Sites == Capacity.AllocationCount && Sites == 12 && Bundle->GetPrograms()[0].Id == 3 && Bundle->GetPrograms()[1].Id == 7);
	std::array<std::byte, 16> AgentOnlyBytes;
	FBlackboardBoard AgentOnly;
	REQUIRE(AgentOnly.Initialize(Bundle->GetAgentLayout(), AgentOnlyBytes) == EBlackboardAccessError::None);
	float AgentResult = -7;
	bool BothResult = false;
	REQUIRE(Bundle->GetPrograms()[0].Layouts.Agent == &Bundle->GetAgentLayout() && Bundle->GetPrograms()[0].Layouts.Squad == nullptr
		&& Bundle->FindProgram(3)->Evaluate({AgentOnly.GetView(), {}}, AgentResult).Error == EConditionEvalError::None && AgentResult == 1);
	REQUIRE(Bundle->GetPrograms()[1].Layouts.Squad == &Bundle->GetSquadLayout()
		&& Bundle->FindProgram(7)->Evaluate({AgentOnly.GetView(), {}}, BothResult).Error == EConditionEvalError::MissingSquadView && !BothResult);
	FConditionBundleLease Twin;
	REQUIRE(FConditionBundle::Decode(Bundle->GetCanonicalBytes(), Limits, Twin).Status == EConditionBundleStatus::Ready
		&& Twin->GetAgentLayout().GetHash() == Bundle->GetAgentLayout().GetHash() && &Twin->GetAgentLayout() != &Bundle->GetAgentLayout()
		&& Evaluate(*Twin) && std::ranges::equal(Bundle->GetCanonicalBytes(), Twin->GetCanonicalBytes()));
	const auto* Old = Bundle.get();
	for (std::size_t Index = 0; Index < Sites; ++Index)
	{
		FConditionBundleDiagnostic Status;
		{ Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = FConditionBundle::Prepare(F.Input, Limits, Bundle); }
		REQUIRE(Status.Status == EConditionBundleStatus::AllocationFailure && Bundle.get() == Old && Evaluate(*Bundle));
	}
	for (std::size_t Index = 0; Index < Sites; ++Index)
	{
		FConditionBundleDiagnostic Status;
		{ Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = FConditionBundle::Decode(Twin->GetCanonicalBytes(), Limits, Bundle); }
		REQUIRE(Status.Status == EConditionBundleStatus::AllocationFailure && Bundle.get() == Old);
	}
	for (std::size_t Index = 0; Index < Bundle->GetCanonicalBytes().size(); ++Index)
	{
		auto Output = Twin; auto C = Capacity;
		REQUIRE(FConditionBundle::MeasureCanonical(Bundle->GetCanonicalBytes().first(Index), Limits, C).Status != EConditionBundleStatus::Ready && C.ReservedBytes == Capacity.ReservedBytes);
		REQUIRE(FConditionBundle::Decode(Bundle->GetCanonicalBytes().first(Index), Limits, Output).Status != EConditionBundleStatus::Ready && Output.get() == Twin.get());
	}
	auto Small = Limits; Small.MaxPreparedBytes = Capacity.ReservedBytes - 1;
	const auto Attempts = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FConditionBundle::Prepare(F.Input, Small, Bundle).Status == EConditionBundleStatus::CapacityExceeded && Bundle.get() == Old
		&& Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	Small = Limits; Small.MaxCanonicalBytes = Capacity.CanonicalBytes - 1;
	REQUIRE(FConditionBundle::Prepare(F.Input, Small, Bundle).Status == EConditionBundleStatus::CapacityExceeded && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	F.Programs[0].Definition.AgentHash = F.Programs[0].Definition.AgentHash.value() + 1;
	REQUIRE(FConditionBundle::Prepare(F.Input, Limits, Bundle).Status == EConditionBundleStatus::ProgramFailure && Bundle.get() == Old);
	F.Programs[0].Definition.AgentHash = F.Programs[0].Definition.AgentHash.value() - 1;
	F.BoolCode[0] = 0;
	REQUIRE(FConditionBundle::Prepare(F.Input, Limits, Bundle).Status == EConditionBundleStatus::ProgramFailure && Bundle.get() == Old);
	F.BoolCode[0] = 0x10;
	std::swap(F.Agent[0], F.Agent[1]); std::swap(F.Programs[0], F.Programs[1]);
	REQUIRE(FConditionBundle::Prepare(F.Input, Limits, Twin).Status == EConditionBundleStatus::Ready && std::ranges::equal(Bundle->GetCanonicalBytes(), Twin->GetCanonicalBytes()));
	const std::array<std::uint8_t, 3> Literal{0x01, 1, 0x7f};
	std::array<FConditionBundleProgramInput, 32> Maximum;
	for (std::size_t Index = 0; Index < Maximum.size(); ++Index) { Maximum[Index] = {Index + 1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Literal}), {}, {}}}; }
	auto Full = F.Input; Full.Programs = Maximum; FConditionBundleLease MaxBundle; FConditionBundleCapacity MaxCapacity;
	REQUIRE(FConditionBundle::Measure(Full, Limits, MaxCapacity).Status == EConditionBundleStatus::Ready);
	const auto MaxBefore = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FConditionBundle::Prepare(Full, Limits, MaxBundle).Status == EConditionBundleStatus::Ready && MaxBundle->GetPrograms().size() == 32
		&& MaxCapacity.AllocationCount == 42 && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() - MaxBefore == 42
		&& MaxBundle->GetRetainedBytes() == MaxCapacity.ReservedBytes);
	bool LiteralResult = false;
	REQUIRE(MaxBundle->GetPrograms()[0].Layouts.Agent == nullptr && MaxBundle->GetPrograms()[0].Layouts.Squad == nullptr
		&& MaxBundle->FindProgram(1)->Evaluate({}, LiteralResult).Error == EConditionEvalError::None && LiteralResult);
	for (std::size_t Index = 0; Index < MaxCapacity.AllocationCount; ++Index)
	{
		FConditionBundleDiagnostic Status;
		{ Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = FConditionBundle::Prepare(Full, Limits, Bundle); }
		REQUIRE(Status.Status == EConditionBundleStatus::AllocationFailure && Bundle.get() == Old);
		{ Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = FConditionBundle::Decode(MaxBundle->GetCanonicalBytes(), Limits, Bundle); }
		REQUIRE(Status.Status == EConditionBundleStatus::AllocationFailure && Bundle.get() == Old);
	}
	Small = Limits; Small.MaxPreparedBytes = Capacity.ReservedBytes; Small.MaxCanonicalBytes = Capacity.CanonicalBytes;
	FConditionBundleLease Exact;
	REQUIRE(FConditionBundle::Prepare(F.Input, Small, Exact).Status == EConditionBundleStatus::Ready && Exact->GetRetainedBytes() == Capacity.ReservedBytes);
	F.Programs[0].Definition.SquadHash = Bundle->GetSquadLayout().GetHash() + 1;
	REQUIRE(FConditionBundle::Prepare(F.Input, Limits, Exact).Status == EConditionBundleStatus::ProgramFailure && Evaluate(*Exact));
	F.Programs[0].Definition.SquadHash.reset();
	const auto SavedId = F.Programs[0].Id; F.Programs[0].Id = F.Programs[1].Id;
	const auto InvalidBefore = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FConditionBundle::Prepare(F.Input, Limits, Exact).Status == EConditionBundleStatus::InvalidInput
		&& Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == InvalidBefore);
	F.Programs[0].Id = SavedId;
	std::array<std::byte, 1024> Malformed;
	const auto Canonical = Bundle->GetCanonicalBytes();
	for (const auto Offset : {std::size_t(0), std::size_t(4), std::size_t(6), std::size_t(28), std::size_t(32), std::size_t(38), std::size_t(40), std::size_t(44), std::size_t(52)})
	{
		std::copy(Canonical.begin(), Canonical.end(), Malformed.begin());
		Malformed[Offset] ^= std::byte{0xff};
		const auto* Previous = Exact.get();
		REQUIRE(FConditionBundle::Decode(std::span<const std::byte>{Malformed}.first(Canonical.size()), Limits, Exact).Status != EConditionBundleStatus::Ready && Exact.get() == Previous);
	}
	std::copy(Canonical.begin(), Canonical.end(), Malformed.begin());
	std::fill(Malformed.begin() + 12, Malformed.begin() + 20, std::byte{0});
	REQUIRE(FConditionBundle::Decode(std::span<const std::byte>{Malformed}.first(Canonical.size()), Limits, Exact).Status == EConditionBundleStatus::InvalidInput);
	std::copy(Canonical.begin(), Canonical.end(), Malformed.begin()); Malformed[Canonical.size()] = std::byte{0};
	REQUIRE(FConditionBundle::Decode(std::span<const std::byte>{Malformed}.first(Canonical.size() + 1), Limits, Exact).Status == EConditionBundleStatus::CorruptData);
	F.DistanceName[0] = 'X'; F.ThreatName[0] = 'Y'; F.BoolCode.fill(0); F.FloatCode.fill(0);
	REQUIRE(Bundle->GetAgentLayout().FindKey("Distance") && Bundle->GetAgentLayout().FindKey("HasThreat") && Evaluate(*Bundle));
	REQUIRE(FConditionBundle::Decode(Bundle->GetCanonicalBytes(), Limits, Bundle).Status == EConditionBundleStatus::Ready && Evaluate(*Bundle));
	REQUIRE(Nexus::AITransport::Tests::AllocationProbe::Calibrate());
	const auto Warm = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts(); bool Valid = true;
	Nexus::AITransport::Tests::AllocationProbe::Begin();
	for (unsigned Index = 0; Index < 1000; ++Index)
	{
		FConditionBundleCapacity C;
		if (!Evaluate(*Bundle) || FConditionBundle::MeasureCanonical(Bundle->GetCanonicalBytes(), Limits, C).Status != EConditionBundleStatus::Ready
			|| C.ReservedBytes != Bundle->GetRetainedBytes()) { Valid = false; break; }
	}
	const auto Allocations = Nexus::AITransport::Tests::AllocationProbe::End();
	REQUIRE(Valid && Allocations == 0 && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Warm);
	bool OffThread = false;
	std::thread Thread([Owned = std::move(Twin), &OffThread]() mutable { OffThread = Evaluate(*Owned); Owned.reset(); });
	Thread.join(); REQUIRE(OffThread);
	std::printf("bundle bytes=%zu canonical=%zu allocations=%zu maxProgramsBytes=%zu maxAllocations=%zu decodedRecordBytes=%zu decodedRecordStackPeakBytes=%zu (other stack locals excluded) hot=%zu\n",
		Capacity.ReservedBytes, Capacity.CanonicalBytes, Sites, MaxCapacity.ReservedBytes, MaxCapacity.AllocationCount,
		sizeof(ConditionBundleCodecDetail::FDecoded), 2 * sizeof(ConditionBundleCodecDetail::FDecoded), Allocations);
	return 0;
}
