#include "NexusRuntimeClient.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <array>
#include <barrier>
#include <cstdio>
#include <optional>
#include <string_view>
#include <thread>

namespace Example = Nexus::PortableExample;
namespace Runtime = Nexus::AIRuntime;
namespace Support = Nexus::RuntimeSupport;
namespace Probe = Nexus::AITransport::Tests::AllocationProbe;
namespace
{
constexpr std::size_t InstanceCount = 2, StressRounds = 3, MaximumFaultPositions = 4096;
constexpr std::uint64_t MaximumTicks = Example::MaxClientTicks;
constexpr std::size_t MaximumPublicationBytes = 262144;
#define STRESS_REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

bool Conserved(const Example::FArchive& Archive, const Runtime::FRuntimeObservation& Observation)
{
	const auto Inputs = Archive.Inputs();
	STRESS_REQUIRE(Archive.SemanticSummary().IsExpected() && Archive.HasExposureAliases() && Archive.HasNeverVisibleRevision());
	STRESS_REQUIRE(Observation.Lifecycle == Runtime::ERuntimeLifecycle::Stopped && Observation.Admission.Pending == 0 &&
		Observation.Admission.Intake == Observation.Admission.Terminals && Observation.Admission.Terminals == Inputs.AdmissionRecords.size());
	std::uint32_t Stages = 0;
	for (const auto& Publication : Example::View(Archive.Publications))
	{
		STRESS_REQUIRE(Publication.Stage >= 1 && Publication.Stage <= 10 && Publication.Publication.Tick <= Publication.ObserverTick &&
			Publication.Offset <= Archive.PublicationBytes.size() && Publication.Publication.ByteCount <= Archive.PublicationBytes.size() - Publication.Offset);
		Stages |= std::uint32_t{1} << (Publication.Stage - 1);
	}
	STRESS_REQUIRE(Stages == 0x3ff);
	for (std::size_t Index = 0; Index < Inputs.AdmissionRecords.size(); ++Index)
	{
		const auto& Record = Inputs.AdmissionRecords[Index].Record;
		STRESS_REQUIRE(Record.Key.Source == Example::ClientSource || Record.Key.Source == Example::ProviderSource);
		STRESS_REQUIRE(Record.TerminalOrdinal && Record.CompletionTick >= Record.IntakeTick);
		for (std::size_t Earlier = 0; Earlier < Index; ++Earlier)
		{
			STRESS_REQUIRE(Inputs.AdmissionRecords[Earlier].Record.Key != Record.Key);
		}
	}
	return true;
}

// The scenario deliberately exposes one combined client/provider/read pump; cadence varies that whole external role.
bool Run(Example::FScenario& Client, Runtime::FRuntimeInstance& Instance, Runtime::FRuntimeOwner Owner,
	std::uint64_t PumpPeriod, std::uint64_t InitialSilentTicks, bool TrackAllocations, Example::FArchive& Archive)
{
	bool Good = Instance.Resume(Owner) == Runtime::ERuntimeStatus::Ready;
	Runtime::FRuntimeAdvanceResult Advanced;
	Good = Good && Instance.StepTicks(Owner, 1, Advanced) == Runtime::ERuntimeStatus::Ready && Advanced.FirstFailure == Runtime::ERuntimeStatus::Ready;
	const bool Calibrated = !TrackAllocations || Probe::Calibrate();
	std::optional<Support::FAllocationFailureScope> DenyAllocations;
	const auto Before = Support::FFallibleAllocation::AllocationAttempts();
	if (TrackAllocations) { DenyAllocations.emplace(0); Probe::Begin(); }
	for (std::uint64_t Tick = 1; Tick < MaximumTicks && Good && !Client.IsComplete() && !Client.Failed(); ++Tick)
	{
		const bool PumpNow = Tick > InitialSilentTicks && Tick % PumpPeriod == 0;
		if (PumpNow) { Good = Client.Pump(); }
		Good = Good && Instance.StepTicks(Owner, 1, Advanced) == Runtime::ERuntimeStatus::Ready && Advanced.FirstFailure == Runtime::ERuntimeStatus::Ready;
		if (PumpNow && Good) { Good = Client.Pump(); }
	}
	Good = Good && Client.IsComplete() && !Client.Failed() && Client.SemanticSummary().IsExpected();
	const auto Paused = Instance.Pause(Owner);
	Example::FManualReader Reader(Instance, Owner);
	Good = Good && Paused == Runtime::ERuntimeStatus::Ready && Client.PublishNeverVisible(Reader);
	// Cleanup is unconditional and remains inside the owner-thread allocation window.
	const auto Stopped = Instance.Stop();
	const auto Calls = TrackAllocations ? Probe::End() : 0;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts() - Before;
	DenyAllocations.reset();
	STRESS_REQUIRE(Good && Stopped == Runtime::ERuntimeStatus::Ready && Calibrated);
	STRESS_REQUIRE(!TrackAllocations || (Calls == 0 && Attempts == 0));
	Runtime::FRuntimeObservation Observation;
	STRESS_REQUIRE(Instance.TryObserve(Observation) == Runtime::ERuntimeStatus::Ready && Client.CaptureStopped(Reader, Archive));
	return Conserved(Archive, Observation);
}

struct FRun
{
	Support::TUnique<Example::FScenario> Client;
	Support::TShared<Runtime::FRuntimeInstance> Instance;
	Support::TUnique<Example::FArchive> Archive;
	Runtime::FRuntimeOwner Owner;
	bool Good = false;
	bool Prepare()
	{
		Client = Support::TryMakeUnique<Example::FScenario>(); Archive = Support::TryMakeUnique<Example::FArchive>();
		return Client && Archive && Client->Prepare(Example::EVariant::AllEnabled, Instance, Owner);
	}
};
bool Instances()
{
	for (std::size_t Round = 0; Round < StressRounds; ++Round)
	{
		std::array<FRun, InstanceCount> Runs;
		STRESS_REQUIRE(Runs[0].Prepare() && Runs[1].Prepare() && Runs[0].Owner != Runs[1].Owner);
		Runtime::FRuntimeObservation Before, After;
		STRESS_REQUIRE(Runs[0].Instance->TryObserve(Before) == Runtime::ERuntimeStatus::Ready &&
			Runs[0].Instance->Resume(Runs[1].Owner) == Runtime::ERuntimeStatus::StaleOwner &&
			Runs[0].Instance->TryObserve(After) == Runtime::ERuntimeStatus::Ready && Before == After);
		std::barrier Start(static_cast<std::ptrdiff_t>(InstanceCount + 1));
		std::array<std::thread, InstanceCount> Threads;
		for (std::size_t Index = 0; Index < InstanceCount; ++Index)
		{
			Threads[Index] = std::thread([&, Index]
			{
				Start.arrive_and_wait();
				auto& Current = Runs[Index];
				Current.Good = Run(*Current.Client, *Current.Instance, Current.Owner, Index ? 3 : 1,
					Index ? 7 + Round : Round, false, *Current.Archive);
			});
		}
		Start.arrive_and_wait();
		for (auto& Thread : Threads) { Thread.join(); }
		STRESS_REQUIRE(Runs[0].Good && Runs[1].Good);
		Runtime::FRuntimeObservation Fast, Slow;
		STRESS_REQUIRE(Runs[0].Instance->TryObserve(Fast) == Runtime::ERuntimeStatus::Ready &&
			Runs[1].Instance->TryObserve(Slow) == Runtime::ERuntimeStatus::Ready && Slow.Clock.Tick > Fast.Clock.Tick);
	}
	return true;
}
bool Hot()
{
	FRun RunState;
	STRESS_REQUIRE(RunState.Prepare());
	return Run(*RunState.Client, *RunState.Instance, RunState.Owner, 2, 5, true, *RunState.Archive);
}

// Keep only the final declared inputs instead of allocating the example\'s per-tick archive arena for each cold fault position.
class FObserver final : public Runtime::IRuntimeStage
{
public:
	std::array<Runtime::FStagePublication, 10> Publications{};
	std::array<std::array<std::byte, MaximumPublicationBytes>, 10> Bytes;
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
private:
	void ResetForInstance() noexcept override { Publications = {}; }
	Runtime::ERuntimeStatus Execute(Runtime::FStageContext& Context) noexcept override
	{
		for (std::size_t Index = 0; Index < Publications.size(); ++Index)
		{
			Runtime::FStageReadView Read;
			const auto Status = Context.Read(Index + 1, Read);
			if (Status != Runtime::ERuntimeStatus::Ready) { return Status; }
			if (Read.Bytes.size() > Bytes[Index].size()) { return Runtime::ERuntimeStatus::CapacityExceeded; }
			std::copy(Read.Bytes.begin(), Read.Bytes.end(), Bytes[Index].begin());
			Publications[Index] = Read.Publication;
		}
		return Runtime::ERuntimeStatus::Ready;
	}
};
struct FTarget
{
	Runtime::FRuntimeInstance Instance;
	Runtime::FRuntimeOwner Owner;
	Support::TShared<FObserver> Observer;
	std::array<Runtime::FStageEdge, 10> Edges{};
	Runtime::FStageRegistration Registration;
	bool Initialize()
	{
		Observer = Support::TryMakeShared<FObserver>();
		if (!Observer) { return false; }
		Registration = {{Example::ObserverStage, 0, 1, 1, 0, Runtime::EStageWorkClass::Normal}, Observer};
		for (std::size_t Index = 0; Index < Edges.size(); ++Index) { Edges[Index] = {Index + 1, Example::ObserverStage, Runtime::EStageVisibility::SameTick}; }
		return true;
	}
	Runtime::ERuntimeStatus Prepare(const Runtime::FRuntimeConfig& Config)
	{
		return Instance.Prepare(Config, std::span{&Registration, 1}, Edges);
	}
	bool ReplayBase(const Runtime::FRuntimeConfig& Config)
	{
		return Initialize() && Prepare(Config) == Runtime::ERuntimeStatus::Ready && Instance.Start(Owner) == Runtime::ERuntimeStatus::Ready &&
			Instance.Pause(Owner) == Runtime::ERuntimeStatus::Ready;
	}
};

bool PrepareFaults(const Runtime::FRuntimeConfig& Config)
{
	Runtime::FRuntimeCapacity Expected;
	std::size_t Sites = 0;
	{
		FTarget Baseline; STRESS_REQUIRE(Baseline.Initialize());
		STRESS_REQUIRE(Runtime::FRuntimeInstance::Measure(Config, Expected, std::span{&Baseline.Registration, 1}, Baseline.Edges) == Runtime::ERuntimeStatus::Ready);
		const auto Before = Support::FFallibleAllocation::AllocationAttempts();
		STRESS_REQUIRE(Baseline.Prepare(Config) == Runtime::ERuntimeStatus::Ready);
		Sites = Support::FFallibleAllocation::AllocationAttempts() - Before;
	}
	STRESS_REQUIRE(Sites && Sites <= MaximumFaultPositions);
	std::size_t Failed = 0, Fallback = 0;
	for (std::size_t Index = 0; Index < Sites; ++Index)
	{
		FTarget Target; STRESS_REQUIRE(Target.Initialize() && Target.Instance.Prepare({}) == Runtime::ERuntimeStatus::Ready);
		Runtime::FRuntimeObservation Before, After;
		STRESS_REQUIRE(Target.Instance.TryObserve(Before) == Runtime::ERuntimeStatus::Ready);
		Runtime::ERuntimeStatus Status;
		Runtime::FRuntimeCapacity Measured;
		{
			Support::FAllocationFailureScope Fail(Index);
			STRESS_REQUIRE(Runtime::FRuntimeInstance::Measure(Config, Measured, std::span{&Target.Registration, 1}, Target.Edges) == Runtime::ERuntimeStatus::Ready && Measured == Expected);
			Status = Target.Prepare(Config);
		}
		STRESS_REQUIRE(Target.Instance.TryObserve(After) == Runtime::ERuntimeStatus::Ready);
		if (Status == Runtime::ERuntimeStatus::Ready)
		{
			++Fallback; STRESS_REQUIRE(After.Config == Config && After.Lifecycle == Runtime::ERuntimeLifecycle::Prepared && After.Capacity == Expected);
		}
		else
		{
			++Failed; STRESS_REQUIRE(Status == Runtime::ERuntimeStatus::AllocationFailure && Before == After);
		}
		Runtime::FRuntimeOwner Owner;
		STRESS_REQUIRE(Target.Instance.Start(Owner) == Runtime::ERuntimeStatus::Ready && Target.Instance.Stop() == Runtime::ERuntimeStatus::Ready);
	}
	STRESS_REQUIRE(Failed > 0);
	std::printf("complete Prepare positions=%zu failures=%zu optional_success=%zu\n", Sites, Failed, Fallback);
	return true;
}

bool ReplayFaults(const Example::FArchive& Archive)
{
	std::size_t Sites = 0;
	{
		FTarget Baseline; STRESS_REQUIRE(Baseline.ReplayBase(Archive.Setup.Config));
		const auto Before = Support::FFallibleAllocation::AllocationAttempts();
		STRESS_REQUIRE(Baseline.Instance.PrepareRuntimeReplay(Baseline.Owner, Archive.Setup, Archive.Inputs()) == Runtime::ERuntimeStatus::Ready);
		Sites = Support::FFallibleAllocation::AllocationAttempts() - Before;
	}
	STRESS_REQUIRE(Sites && Sites <= MaximumFaultPositions);
	std::size_t Failed = 0, Fallback = 0;
	for (std::size_t Index = 0; Index < Sites; ++Index)
	{
		FTarget Target; STRESS_REQUIRE(Target.ReplayBase(Archive.Setup.Config));
		Runtime::FRuntimeObservation Before, After;
		std::array<Runtime::FStageObservation, 10> Stages;
		STRESS_REQUIRE(Target.Instance.TryObserve(Before) == Runtime::ERuntimeStatus::Ready);
		for (std::size_t Stage = 0; Stage < Stages.size(); ++Stage)
		{
			STRESS_REQUIRE(Target.Instance.ReadStageObservation(Target.Owner, Stage + 1, Stages[Stage]) == Runtime::ERuntimeStatus::Ready);
		}
		const auto Setup = Archive.Setup;
		Runtime::ERuntimeStatus Status;
		{
			Support::FAllocationFailureScope Fail(Index);
			Status = Target.Instance.PrepareRuntimeReplay(Target.Owner, Archive.Setup, Archive.Inputs());
		}
		STRESS_REQUIRE(Archive.Setup == Setup && Target.Instance.TryObserve(After) == Runtime::ERuntimeStatus::Ready &&
			Target.Instance.ValidateOwner(Target.Owner) == Runtime::ERuntimeStatus::Ready);
		if (Status == Runtime::ERuntimeStatus::Ready)
		{
			++Fallback; STRESS_REQUIRE(After.Config == Setup.Config && After.Admission.bReplay);
			STRESS_REQUIRE(Target.Instance.Resume(Target.Owner) == Runtime::ERuntimeStatus::Ready);
			for (std::uint64_t Tick = 0; Tick < MaximumTicks && After.Lifecycle != Runtime::ERuntimeLifecycle::Stopped; ++Tick)
			{
				Runtime::FRuntimeAdvanceResult Advanced;
				STRESS_REQUIRE(Target.Instance.StepTicks(Target.Owner, 1, Advanced) == Runtime::ERuntimeStatus::Ready && Advanced.FirstFailure == Runtime::ERuntimeStatus::Ready &&
					Target.Instance.TryObserve(After) == Runtime::ERuntimeStatus::Ready);
			}
			STRESS_REQUIRE(After.Lifecycle == Runtime::ERuntimeLifecycle::Stopped && After.Admission.Pending == 0 && After.Admission.ReplayMismatches == 0);
			for (std::size_t Stage = 0; Stage < Target.Observer->Publications.size(); ++Stage)
			{
				const Example::FObservedPublication* Last = nullptr;
				for (const auto& Publication : Example::View(Archive.Publications)) { if (Publication.Stage == Stage + 1) { Last = &Publication; } }
				STRESS_REQUIRE(Last && Last->Publication == Target.Observer->Publications[Stage] &&
					std::ranges::equal(Example::View(Archive.PublicationBytes).subspan(Last->Offset, Last->Publication.ByteCount),
						std::span{Target.Observer->Bytes[Stage]}.first(Last->Publication.ByteCount)));
			}
		}
		else
		{
			++Failed; STRESS_REQUIRE(Status == Runtime::ERuntimeStatus::AllocationFailure && Before == After);
			for (std::size_t Stage = 0; Stage < Stages.size(); ++Stage)
			{
				Runtime::FStageObservation Observed;
				STRESS_REQUIRE(Target.Instance.ReadStageObservation(Target.Owner, Stage + 1, Observed) == Runtime::ERuntimeStatus::Ready && Observed == Stages[Stage]);
			}
		}
		STRESS_REQUIRE(Target.Instance.Stop() == Runtime::ERuntimeStatus::Ready);
	}
	STRESS_REQUIRE(Failed > 0);
	std::printf("complete replay positions=%zu failures=%zu optional_success=%zu\n", Sites, Failed, Fallback);
	return true;
}
bool Faults()
{
	FRun Recorded;
	STRESS_REQUIRE(Recorded.Prepare() && Run(*Recorded.Client, *Recorded.Instance, Recorded.Owner, 1, 0, false, *Recorded.Archive));
	return PrepareFaults(Recorded.Archive->Setup.Config) && ReplayFaults(*Recorded.Archive);
}
}
int main(int ArgumentCount, char** Arguments)
{
	if (ArgumentCount != 2) { return 2; }
	const std::string_view Case = Arguments[1];
	return (Case == "instances" ? Instances() : Case == "faults" ? Faults() : Case == "hot" ? Hot() : false) ? 0 : 1;
}
