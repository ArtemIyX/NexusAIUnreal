#include "HfsmFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <limits>
#include <algorithm>
using namespace Nexus::HFSM;
using namespace Nexus::HFSM::Tests;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;
namespace
{
void StateCopy()
{
	static_assert(noexcept(std::declval<FHfsmInstance&>().CopyStateFrom(std::declval<const FHfsmInstance&>(), nullptr)));
	FFixture Fixture;
	Fixture.Transitions = {{{1, 2, EHfsmTrigger::Event, 1}, {2, 1, EHfsmTrigger::Success}}};
	auto Definition = Fixture.Definition();
	Definition.Guards = {};
	FHfsmProgram Program;
	Require(Program.Prepare(Definition).Error == EHfsmValidationError::None, "copy fixture program");
	FHfsmInstance Source, Scratch, TooSmall, Larger, DefaultSource, DefaultDestination;
	Require(Source.Prepare(2) == EHfsmStatus::Ready && Scratch.Prepare(2) == EHfsmStatus::Ready &&
		TooSmall.Prepare(1) == EHfsmStatus::Ready && Larger.Prepare(4) == EHfsmStatus::Ready, "copy destinations preallocated");
	FHost SourceHost, ScratchHost, LargerHost, ReboundHost;
	Require(FHfsmRuntime::Start(Program, Source, &SourceHost).ActiveLeaf == 1 &&
		FHfsmRuntime::Step(Source, 0).Status == EHfsmStatus::Waiting && Source.GetParkedEventMask() == 3, "source parked state");
	const std::array<FHfsmState, 1> FourStates{{{FHfsmLimits::InvalidId, FHfsmLimits::InvalidId, 0, 4}}};
	const std::array<FHfsmTaskBinding, 4> FourBindings{{{0}, {0}, {0}, {0}}};
	FHfsmProgram FourProgram;
	Require(FourProgram.Prepare({FourStates, FourBindings, Fixture.Tasks, {}, {}}).Error == EHfsmValidationError::None, "larger active tail fixture");
	Require(FHfsmRuntime::Start(FourProgram, Larger, &LargerHost).ActiveLeaf == 0 &&
		FHfsmRuntime::Step(Larger, 0).Status == EHfsmStatus::Waiting &&
		Larger.GetTaskStatuses()[3] == EHfsmTaskStatus::Waiting, "larger destination populated tail");
	const std::array<FHfsmState, 1> OneState{{{FHfsmLimits::InvalidId, FHfsmLimits::InvalidId, 0, 1}}};
	FHfsmProgram OneProgram;
	FHost SmallHost;
	Require(OneProgram.Prepare({OneState, std::span{FourBindings}.first(1), Fixture.Tasks, {}, {}}).Error == EHfsmValidationError::None &&
		FHfsmRuntime::Start(OneProgram, TooSmall, &SmallHost).ActiveLeaf == 0 &&
		FHfsmRuntime::Step(TooSmall, 0).Status == EHfsmStatus::Waiting, "insufficient-capacity destination remains a live unrelated kernel");
	const FSaved SmallStatus(TooSmall.GetTaskStatuses()[0]);
	const FSaved SavedSmallHost(SmallHost);
	const auto LargerBytes = Larger.GetStorageBytes();
	const auto* LargerData = Larger.GetTaskStatuses().data();
	const FSaved SavedSource(Source);
	const FSaved SavedSourceHost(SourceHost), SavedLargerHost(LargerHost);
	const FSaved SavedSmall(TooSmall);
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	{
		Support::FAllocationFailureScope Failure(0);
		Require(TooSmall.CopyStateFrom(Source, &ReboundHost) == EHfsmStatus::InsufficientStorage &&
			SavedSmall.Matches(TooSmall) && SmallStatus.Matches(TooSmall.GetTaskStatuses()[0]) && SavedSmallHost.Matches(SmallHost) &&
			SavedSource.Matches(Source), "capacity refusal preserves entire running destination and source");
		Require(FHfsmRuntime::Step(TooSmall, 2).Status == EHfsmStatus::Waiting && SmallHost.Ticks == 2,
			"refused copy leaves original kernel host and wake mask usable");
		Require(DefaultDestination.CopyStateFrom(Source, nullptr) == EHfsmStatus::InsufficientStorage &&
			DefaultDestination.GetTaskStatuses().empty(), "unprepared destination refuses nonempty source");
		Require(Scratch.CopyStateFrom(Source, &ScratchHost) == EHfsmStatus::Ready && SavedSource.Matches(Source) &&
			SavedSourceHost.Matches(SourceHost) && ScratchHost.Enters == 0 && ScratchHost.Ticks == 0 && ScratchHost.Exits == 0,
			"copy parked source without callbacks or source mutation");
		Require(Larger.CopyStateFrom(Source, &LargerHost) == EHfsmStatus::Ready && SavedLargerHost.Matches(LargerHost) &&
			Larger.GetStorageBytes() == LargerBytes && Larger.GetTaskStatuses().data() == LargerData &&
			Larger.GetTaskStatuses().size() == 4 && Larger.GetTaskStatuses()[2] == EHfsmTaskStatus::Inactive &&
			Larger.GetTaskStatuses()[3] == EHfsmTaskStatus::Inactive, "larger running destination retains storage and clears spare statuses without exits");
		Require(Scratch.GetParkedEventMask() == Source.GetParkedEventMask() &&
			std::ranges::equal(Scratch.GetActivePath(), Source.GetActivePath()) &&
			std::ranges::equal(Scratch.GetTaskStatuses(), Source.GetTaskStatuses()), "copy path task states and parked mask");
		Require(FHfsmRuntime::Step(Scratch, 0).Status == EHfsmStatus::Waiting && ScratchHost.Ticks == 0, "parked copy retains early-out");
		const auto EnterSuccess = FHfsmRuntime::Step(Scratch, 1);
		Require(EnterSuccess.Transition == 0 && EnterSuccess.ActiveLeaf == 2 &&
			Scratch.GetTaskStatuses()[1] == EHfsmTaskStatus::Succeeded && ScratchHost.Enters == 1 &&
			ScratchHost.Exits == 1 && ScratchHost.Ticks == 1 && SavedSourceHost.Matches(SourceHost), "copied program and rebound host drive independent transition");
		Require(Source.CopyStateFrom(Scratch, &SourceHost) == EHfsmStatus::Ready && SavedSourceHost.Matches(SourceHost), "copyback pending completion without callbacks");
		const auto Completed = FHfsmRuntime::Step(Source, 0);
		Require(Completed.Transition == 1 && Completed.CompletingState == 2 && Completed.ActiveLeaf == 1,
			"copyback retains success completion and transition state");
		const FSaved HostBeforeSelf(SourceHost);
		Require(Source.CopyStateFrom(Source, &ReboundHost) == EHfsmStatus::Ready && HostBeforeSelf.Matches(SourceHost), "self-copy rebinds without callbacks");
		Require(FHfsmRuntime::Step(Source, 1).Transition == 0 && ReboundHost.Enters == 1 &&
			ReboundHost.Exits == 1 && ReboundHost.Ticks == 1 && HostBeforeSelf.Matches(SourceHost), "self-copy uses replacement host");
		Require(Larger.CopyStateFrom(DefaultSource, nullptr) == EHfsmStatus::Ready && SavedLargerHost.Matches(LargerHost) &&
			Larger.GetActivePath().empty() && !Larger.GetParkedEventMask() && Larger.GetStorageBytes() == LargerBytes &&
			std::ranges::all_of(Larger.GetTaskStatuses(), [](EHfsmTaskStatus Status) { return Status == EHfsmTaskStatus::Inactive; }) &&
			FHfsmRuntime::Step(Larger, 1).Status == EHfsmStatus::Idle, "default source clears running destination without callbacks or storage loss");
		Require(DefaultDestination.CopyStateFrom(DefaultSource, nullptr) == EHfsmStatus::Ready &&
			DefaultDestination.CopyStateFrom(DefaultDestination, nullptr) == EHfsmStatus::Ready, "default and zero-capacity self-copy succeed");
		Require(FHfsmRuntime::Stop(Source).Status == EHfsmStatus::Idle && FHfsmRuntime::Stop(Scratch).Status == EHfsmStatus::Idle, "copied kernels stop independently");
		const FSaved StoppedHost(ReboundHost);
		Require(Larger.CopyStateFrom(Source, &ReboundHost) == EHfsmStatus::Ready && StoppedHost.Matches(ReboundHost) &&
			Larger.GetActivePath().empty() && !Larger.GetParkedEventMask() &&
			FHfsmRuntime::Step(Larger, 1).Status == EHfsmStatus::Idle, "stopped prepared state copies as idle");
		Require(FHfsmRuntime::Start(Program, Source, &SourceHost).Status == EHfsmStatus::Running &&
			Source.GetTaskStatuses()[0] == EHfsmTaskStatus::Running && !Source.GetParkedEventMask(), "fresh running source");
		const auto OriginalTicks = SourceHost.Ticks;
		Require(Scratch.CopyStateFrom(Source, &ScratchHost) == EHfsmStatus::Ready && Scratch.GetTaskStatuses()[0] == EHfsmTaskStatus::Running &&
			!Scratch.GetParkedEventMask() && FHfsmRuntime::Step(Scratch, 0).Status == EHfsmStatus::Waiting && SourceHost.Ticks == OriginalTicks,
			"running task copies before first tick and resumes only through new host");
		Require(FHfsmRuntime::Stop(Source).Status == EHfsmStatus::Idle && FHfsmRuntime::Stop(Scratch).Status == EHfsmStatus::Idle &&
			FHfsmRuntime::Stop(TooSmall).Status == EHfsmStatus::Idle, "remaining copied and preserved instances stop safely");
	}
	Require(Probe::End() == 0 && Support::FFallibleAllocation::AllocationAttempts() == Attempts, "all copy success failure self-copy copyback and continuation paths allocate zero");

	std::array<FHfsmState, FHfsmLimits::MaxDepth> DeepStates;
	for (FHfsmStateId Index = 0; Index < DeepStates.size(); ++Index)
	{
		DeepStates[Index] = {Index ? Index - 1 : FHfsmLimits::InvalidId,
			Index + 1 == DeepStates.size() ? FHfsmLimits::InvalidId : Index + 1, 0,
			Index + 1 == DeepStates.size() ? 1u : 0u};
	}
	const std::array<FHfsmTaskBinding, 1> DeepBindings{{{0}}};
	FHfsmProgram DeepProgram;
	FHfsmInstance DeepSource, DeepCopy;
	FHost DeepHost, CopyHost;
	Require(DeepProgram.Prepare({DeepStates, DeepBindings, Fixture.Tasks, {}, {}}).Error == EHfsmValidationError::None &&
		DeepSource.Prepare(1) == EHfsmStatus::Ready && DeepCopy.Prepare(1) == EHfsmStatus::Ready, "maximum-depth copy fixture");
	Require(FHfsmRuntime::Start(DeepProgram, DeepSource, &DeepHost).ActiveLeaf == DeepStates.size() - 1 &&
		FHfsmRuntime::Step(DeepSource, 0).Status == EHfsmStatus::Waiting, "maximum-depth source parked");
	const FSaved DeepBefore(DeepSource);
	const FSaved DeepHostBefore(DeepHost);
	const auto DeepAttempts = Support::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	{
		Support::FAllocationFailureScope Failure(0);
		Require(DeepCopy.CopyStateFrom(DeepSource, &CopyHost) == EHfsmStatus::Ready && DeepBefore.Matches(DeepSource) &&
			DeepHostBefore.Matches(DeepHost) && DeepCopy.GetActivePath().size() == FHfsmLimits::MaxDepth &&
			std::ranges::equal(DeepCopy.GetActivePath(), DeepSource.GetActivePath()) && DeepCopy.GetParkedEventMask() == 2, "maximum-depth path and park state copied");
		Require(FHfsmRuntime::Step(DeepCopy, 1).Status == EHfsmStatus::Waiting && CopyHost.Ticks == 0 &&
			FHfsmRuntime::Step(DeepCopy, 2).Status == EHfsmStatus::Waiting && CopyHost.Ticks == 1 && DeepHostBefore.Matches(DeepHost),
			"deep clone preserves wake masks and rebinds callback context");
		Require(FHfsmRuntime::Stop(DeepCopy).Status == EHfsmStatus::Idle && FHfsmRuntime::Stop(DeepSource).Status == EHfsmStatus::Idle, "deep copy lifecycle cleanup");
	}
	Require(Probe::End() == 0 && Support::FFallibleAllocation::AllocationAttempts() == DeepAttempts, "maximum-depth copy and continuation hot zero");
}
}
int main()
{
	Require(Probe::Calibrate(), "ordinary and aligned allocation calibration");
	StateCopy();
	FFixture Fixture;
	const auto Definition = Fixture.Definition();
	FHfsmPreparationCapacity Capacity;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	Require(FHfsmProgram::MeasurePreparation(Definition, {}, Capacity).Error == EHfsmValidationError::None, "program measurement");
	Require(Support::FFallibleAllocation::AllocationAttempts() == Before && Probe::End() == 0, "measurement allocates nothing");
	Require(Capacity.AllocationCount == 9 && Capacity.ColdPeakBytes == Capacity.ReservedBytes - sizeof(FHfsmProgram) + Capacity.ColdScratchBytes,
		"nine candidate sites and explicit candidate heap peak");
	FHfsmProgram Program;
	const auto Start = Support::FFallibleAllocation::AllocationAttempts();
	Require(Program.Prepare(Definition).Error == EHfsmValidationError::None
		&& Support::FFallibleAllocation::AllocationAttempts() - Start == Capacity.AllocationCount
		&& Program.GetStorageBytes() == Capacity.ReservedBytes, "measured retained bytes and allocation sites equal actual preparation");
	for (std::size_t Site = 0; Site < Capacity.AllocationCount; ++Site)
	{
		FHfsmProgram Candidate;
		{
			Support::FAllocationFailureScope Fail(Site);
			Require(Candidate.Prepare(Definition).Error == EHfsmValidationError::AllocationFailure
				&& Candidate.GetRequiredBindingCount() == 0 && Candidate.GetStorageBytes() == sizeof(FHfsmProgram), "every program allocation fault leaves candidate empty");
		}
		Require(Candidate.Prepare(Definition).Error == EHfsmValidationError::None, "faulted candidate remains reusable");
	}
	for (unsigned Case = 0; Case < 5; ++Case)
	{
		FHfsmPreparationLimits Limits;
		if (Case == 0) { Limits.MaxPreparedBytes = Capacity.ReservedBytes - 1; }
		if (Case == 1) { Limits.MaxColdPeakBytes = Capacity.ColdPeakBytes - 1; }
		if (Case == 2) { Limits.MaxStates = 2; }
		if (Case == 3) { Limits.MaxPreparedBytes = 0; }
		if (Case == 4) { Limits.MaxColdPeakBytes = 0; }
		auto Out = Capacity;
		const FSaved Saved(Out);
		const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
		FHfsmProgram Candidate;
		Require(FHfsmProgram::MeasurePreparation(Definition, Limits, Out).Error != EHfsmValidationError::None && Saved.Matches(Out)
			&& Candidate.Prepare(Definition, Limits).Error != EHfsmValidationError::None
			&& Support::FFallibleAllocation::AllocationAttempts() == Attempts, "count and byte preflight preserves output before allocating");
	}
	FHfsmPreparationLimits Exact;
	Exact.MaxPreparedBytes = Capacity.ReservedBytes;
	Exact.MaxColdPeakBytes = Capacity.ColdPeakBytes;
	FHfsmProgram ExactProgram;
	Require(ExactProgram.Prepare(Definition, Exact).Error == EHfsmValidationError::None, "exact program retained and peak budgets fit");
	const auto Stored = Program.GetStorageBytes();
	{
		Support::FAllocationFailureScope Fail(0);
		Require(Program.Prepare({}).Error == EHfsmValidationError::AlreadyPrepared && Program.GetStorageBytes() == Stored, "immutable program rejects replacement without mutation");
	}
	const auto EmptyBefore = Support::FFallibleAllocation::AllocationAttempts();
	Probe::Begin();
	{
		Support::FAllocationFailureScope Fail(0);
		FHfsmInstance Empty;
		Require(Empty.GetTaskStatuses().empty() && Empty.GetStorageBytes() == sizeof(FHfsmInstance), "default instance is allocation-free empty storage");
	}
	Require(Probe::End() == 0 && Support::FFallibleAllocation::AllocationAttempts() == EmptyBefore, "empty instance construction does not attempt allocation");
	FHfsmInstance Instance;
	FHfsmPreparationCapacity InstanceCapacity;
	Require(FHfsmInstance::MeasurePreparation(8, SIZE_MAX, InstanceCapacity) == EHfsmStatus::Ready
		&& InstanceCapacity.AllocationCount == 2 && InstanceCapacity.ColdScratchBytes == 0, "instance exact measurement");
	auto OverflowOut = InstanceCapacity;
	const FSaved SavedOverflow(OverflowOut);
	const auto OverflowAttempts = Support::FFallibleAllocation::AllocationAttempts();
	Require(FHfsmInstance::MeasurePreparation(SIZE_MAX, SIZE_MAX, OverflowOut) == EHfsmStatus::CapacityExceeded
		&& SavedOverflow.Matches(OverflowOut) && Support::FFallibleAllocation::AllocationAttempts() == OverflowAttempts, "instance representability overflow rejects before allocation and preserves output");
	Require(Instance.Prepare(2) == EHfsmStatus::Ready, "prepare initial idle storage");
	const auto OldBytes = Instance.GetStorageBytes();
	const auto* OldData = Instance.GetTaskStatuses().data();
	for (std::size_t Site = 0; Site < 2; ++Site)
	{
		Support::FAllocationFailureScope Fail(Site);
		Require(Instance.Prepare(8) == EHfsmStatus::AllocationFailure && Instance.GetStorageBytes() == OldBytes
			&& Instance.GetTaskStatuses().data() == OldData && Instance.GetTaskStatuses().size() == 2, "instance candidate faults preserve old storage");
	}
	Require(Instance.Prepare(8, InstanceCapacity.ReservedBytes - 1) == EHfsmStatus::CapacityExceeded
		&& Instance.Prepare(8, 0) == EHfsmStatus::InvalidConfiguration && Instance.GetTaskStatuses().data() == OldData, "instance byte guards preserve prior storage");
	Require(Instance.Prepare(8, InstanceCapacity.ReservedBytes) == EHfsmStatus::Ready && Instance.GetStorageBytes() == InstanceCapacity.ReservedBytes, "exact instance bytes fit");
	FHost Host;
	Require(FHfsmRuntime::Start(Program, Instance, &Host).Status == EHfsmStatus::Running, "prepared program and instance remain usable");
	Require(Instance.Prepare(0) == EHfsmStatus::AlreadyRunning && Host.Enters == 1, "running instance rejects preparation without callback or mutation");
	Require(FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Instance.Prepare(0) == EHfsmStatus::Ready
		&& Instance.GetStorageBytes() == sizeof(FHfsmInstance), "zero capacity remains valid after explicit stop");
	{
		Support::FAllocationFailureScope Fail(0);
		FHfsmInstance Legacy(2);
		Require(Legacy.GetTaskStatuses().empty() && FHfsmRuntime::Start(Program, Legacy, &Host).Status == EHfsmStatus::InsufficientStorage, "legacy constructor failure is safe and diagnosed by Start");
	}
	FFixture Duplicate;
	Duplicate.States[2].FirstBinding = 0;
	FHfsmProgram Bad;
	Require(Bad.Prepare(Duplicate.Definition()).Error == EHfsmValidationError::DuplicateBinding && Bad.GetRequiredBindingCount() == 0, "full ownership validation remains transactional");
	FFixture Cycle;
	Cycle.States[1].Parent = 2;
	Cycle.States[2].Parent = 1;
	FHfsmPreparationCapacity Envelope;
	Require(FHfsmProgram::MeasurePreparation(Cycle.Definition(), {}, Envelope).Error == EHfsmValidationError::None, "envelope measurement deliberately does not claim full graph validation");
	Require(Bad.Prepare(Cycle.Definition()).Error == EHfsmValidationError::HierarchyCycle, "full hierarchy cycle validation retained");
	Require(Bad.Prepare(Definition).Error == EHfsmValidationError::None, "semantic failures preserve reusable unprepared state");
	std::array<FHfsmState, 65> States;
	std::array<FHfsmTaskBinding, 64> Bindings{};
	for (auto& Binding : Bindings) { Binding.Task = 0; }
	States[0] = {FHfsmLimits::InvalidId, 1};
	for (std::size_t Index = 1; Index < States.size(); ++Index)
	{
		States[Index] = {0, FHfsmLimits::InvalidId, static_cast<FHfsmBindingId>(Index - 1), 1};
	}
	FHfsmProgram Larger;
	Require(Larger.Prepare({States, Bindings, Fixture.Tasks, {}, {}}).Error == EHfsmValidationError::None, "domain defaults preserve programs larger than runtime 64-state ceiling");
	std::printf("HFSM program retained=%zu scratch=%zu candidate_heap_peak=%zu sites=%zu instance8=%zu\n",
		Capacity.ReservedBytes, Capacity.ColdScratchBytes, Capacity.ColdPeakBytes, Capacity.AllocationCount, InstanceCapacity.ReservedBytes);
	return 0;
}
