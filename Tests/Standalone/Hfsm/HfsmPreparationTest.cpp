#include "HfsmFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <limits>
using namespace Nexus::HFSM;
using namespace Nexus::HFSM::Tests;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;
int main()
{
	Require(Probe::Calibrate(), "ordinary and aligned allocation calibration");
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
