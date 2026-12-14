#include "NexusRuntimeClient.h"
#include "AIRuntime/RuntimeWorker.h"
#include "Spatial/Providers/SpatialNavSourceCodec.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "Beliefs/BeliefNavigationSnapshot.h"
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Example = Nexus::PortableExample;
namespace Runtime = Nexus::AIRuntime;
namespace Support = Nexus::RuntimeSupport;

namespace
{
constexpr std::uint64_t CompletePipelineMaxManualTicks = Example::MaxClientTicks;
constexpr auto CompletePipelineWatchdog = std::chrono::seconds(30);
#define PIPELINE_REQUIRE(...)                                                                                                              \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)

bool ExpectedSemantics(const Example::FSemanticSummary& Summary)
{
	constexpr std::array<std::uint64_t, 3> ExpectedActions{2601, 2602, 2603};
	PIPELINE_REQUIRE(Summary.SelectedOption == 75 && Summary.GoapAction == 71 && Summary.HtnPrimitive == 0 && Summary.HtnOperator == 72);
	PIPELINE_REQUIRE(Summary.BeginCount == ExpectedActions.size() && Summary.BegunActions == ExpectedActions &&
					 Summary.AcknowledgedIntentions == ExpectedActions.size());
	PIPELINE_REQUIRE(Summary.BeliefTrackHighWater > 0 && Summary.SpatialRows > 0 && Summary.IsExpected());
	return true;
}
bool ExpectedArchive(const Example::FArchive& Archive, Example::EVariant Variant)
{
	const auto Inputs = Archive.Inputs();
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	for (const auto& Source : Inputs.SpatialSources)
	{
		Nexus::Spatial::FSpatialNavSourceCapacity Capacity;
		PIPELINE_REQUIRE(Nexus::Spatial::FSpatialNavSourceCodec::MeasureCanonical(Source.Bytes, Capacity) ==
							 Nexus::Spatial::ESpatialStatus::Ready &&
						 Nexus::Spatial::FSpatialNavSourceCodec::Validate(Source.Bytes) == Nexus::Spatial::ESpatialStatus::Ready &&
						 Capacity.CanonicalBytes == Source.Bytes.size() && Capacity.RetainedBytes > 0 &&
						 Capacity.ColdPeakBytes >= Capacity.RetainedBytes);
		const auto Before = Capacity;
		PIPELINE_REQUIRE(Nexus::Spatial::FSpatialNavSourceCodec::MeasureCanonical(Source.Bytes.first(Source.Bytes.size() - 1), Capacity) !=
							 Nexus::Spatial::ESpatialStatus::Ready &&
						 Capacity.Revision == Before.Revision && Capacity.BoundaryCount == Before.BoundaryCount &&
						 Capacity.CanonicalBytes == Before.CanonicalBytes && Capacity.RetainedBytes == Before.RetainedBytes &&
						 Capacity.ColdPeakBytes == Before.ColdPeakBytes && Capacity.AllocationCount == Before.AllocationCount);
	}
	for (const auto& Exposure : Inputs.SpatialExposures)
	{
		Nexus::Spatial::FSpatialExposureCapacity Capacity;
		PIPELINE_REQUIRE(Nexus::Spatial::FSpatialExposureCodec::MeasureCanonical(Exposure.Bytes, Capacity) ==
							 Nexus::Spatial::ESpatialStatus::Ready &&
						 Capacity.CanonicalBytes == Exposure.Bytes.size() && Capacity.CellCount > 0 && Capacity.AllocationCount == 3 &&
						 Capacity.ColdPeakBytes > Capacity.RetainedBytes);
		const auto Before = Capacity;
		PIPELINE_REQUIRE(Nexus::Spatial::FSpatialExposureCodec::MeasureCanonical(Exposure.Bytes.first(Exposure.Bytes.size() - 1),
																				 Capacity) != Nexus::Spatial::ESpatialStatus::Ready &&
						 Capacity.Source == Before.Source &&
						 std::bit_cast<std::uint64_t>(Capacity.Grid.OriginX) == std::bit_cast<std::uint64_t>(Before.Grid.OriginX) &&
						 std::bit_cast<std::uint64_t>(Capacity.Grid.OriginY) == std::bit_cast<std::uint64_t>(Before.Grid.OriginY) &&
						 std::bit_cast<std::uint64_t>(Capacity.Grid.CellSize) == std::bit_cast<std::uint64_t>(Before.Grid.CellSize) &&
						 Capacity.Grid.Width == Before.Grid.Width && Capacity.Grid.Height == Before.Grid.Height &&
						 Capacity.CellCount == Before.CellCount && Capacity.CanonicalBytes == Before.CanonicalBytes &&
						 Capacity.RetainedBytes == Before.RetainedBytes && Capacity.ColdPeakBytes == Before.ColdPeakBytes &&
						 Capacity.AllocationCount == Before.AllocationCount);
	}
	for (const auto& Navigation : Inputs.Navigation)
	{
		Nexus::Beliefs::FBeliefNavigationCapacity Capacity;
		PIPELINE_REQUIRE(Nexus::Beliefs::FBeliefNavigationSnapshot::MeasureCanonical(Navigation.Bytes, {}, Capacity) ==
							 Nexus::Beliefs::EBeliefStatus::Ok &&
						 Capacity.RequiredBytes > 0 && Capacity.ReservedBytes >= Capacity.RequiredBytes &&
						 Capacity.ColdPeakBytes >= Capacity.ReservedBytes && Capacity.AllocationCount >= 5);
		const auto Before = Capacity;
		PIPELINE_REQUIRE(Nexus::Beliefs::FBeliefNavigationSnapshot::MeasureCanonical(Navigation.Bytes.first(Navigation.Bytes.size() - 1),
																					 {}, Capacity) != Nexus::Beliefs::EBeliefStatus::Ok &&
						 Capacity.RequiredBytes == Before.RequiredBytes && Capacity.OptionalCacheBytes == Before.OptionalCacheBytes &&
						 Capacity.ReservedBytes == Before.ReservedBytes && Capacity.ColdPeakBytes == Before.ColdPeakBytes &&
						 Capacity.AllocationCount == Before.AllocationCount);
	}
	PIPELINE_REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == Attempts);
	PIPELINE_REQUIRE(ExpectedSemantics(Archive.SemanticSummary()) && Archive.HasNeverVisibleRevision());
	if (Variant == Example::EVariant::AllEnabled)
	{
		PIPELINE_REQUIRE(Archive.HasExposureAliases() && Archive.Setup.Topology.SpatialSourceCount > 0 &&
						 Archive.Setup.Topology.SceneCount > 0 && Archive.Setup.Topology.NavigationCount > 0 &&
						 Archive.Setup.Topology.UtilityRevisionCount > 0 && Archive.Setup.Topology.ConditionBundleCount > 0 &&
						 Archive.Setup.Topology.HfsmProgramCount > 0 && Archive.Setup.Topology.PlanningProgramCount > 0);
	}
	return true;
}
bool RecordManual(Example::EVariant Variant, Example::FArchive& Archive)
{
	auto Client = Support::TryMakeUnique<Example::FScenario>();
	Support::TShared<Runtime::FRuntimeInstance> Instance;
	Runtime::FRuntimeOwner Owner;
	PIPELINE_REQUIRE(Client && Client->Prepare(Variant, Instance, Owner));
	PIPELINE_REQUIRE(Instance->Resume(Owner) == Runtime::ERuntimeStatus::Ready);
	bool bGood = true;
	for (std::uint64_t Tick = 0; Tick < CompletePipelineMaxManualTicks && !Client->IsComplete() && !Client->Failed(); ++Tick)
	{
		Runtime::FRuntimeAdvanceResult Advanced;
		if (!Client->Pump() || Instance->StepTicks(Owner, 1, Advanced) != Runtime::ERuntimeStatus::Ready ||
			Advanced.FirstFailure != Runtime::ERuntimeStatus::Ready || !Client->Pump())
		{
			bGood = false;
			break;
		}
	}
	bGood = bGood && Client->IsComplete() && !Client->Failed() && ExpectedSemantics(Client->SemanticSummary());
	const auto PauseStatus = Instance->Pause(Owner);
	Example::FManualReader Reader(*Instance, Owner);
	bGood = bGood && PauseStatus == Runtime::ERuntimeStatus::Ready && Client->PublishNeverVisible(Reader);
	// Stop is unconditional so a failed assertion never leaves a running fixture.
	const auto StopStatus = Instance->Stop();
	PIPELINE_REQUIRE(bGood && StopStatus == Runtime::ERuntimeStatus::Ready);
	PIPELINE_REQUIRE(Client->CaptureStopped(Reader, Archive) && ExpectedArchive(Archive, Variant));
	return true;
}
bool ReplayManual(const Example::FArchive& Recorded, Example::EVariant Variant)
{
	auto Client = Support::TryMakeUnique<Example::FScenario>();
	auto Replayed = Support::TryMakeUnique<Example::FArchive>();
	Support::TShared<Runtime::FRuntimeInstance> Instance;
	Runtime::FRuntimeOwner Owner;
	PIPELINE_REQUIRE(Client && Replayed && Client->PrepareReplay(Recorded, Instance, Owner));
	Runtime::FRuntimeObservation Observation;
	PIPELINE_REQUIRE(Instance->TryObserve(Observation) == Runtime::ERuntimeStatus::Ready);
	if (Observation.Lifecycle != Runtime::ERuntimeLifecycle::Stopped)
	{
		PIPELINE_REQUIRE(Instance->Resume(Owner) == Runtime::ERuntimeStatus::Ready);
	}
	for (std::uint64_t Tick = 0; Tick < CompletePipelineMaxManualTicks && Observation.Lifecycle != Runtime::ERuntimeLifecycle::Stopped;
		 ++Tick)
	{
		Runtime::FRuntimeAdvanceResult Advanced;
		PIPELINE_REQUIRE(Instance->StepTicks(Owner, 1, Advanced) == Runtime::ERuntimeStatus::Ready &&
						 Advanced.FirstFailure == Runtime::ERuntimeStatus::Ready &&
						 Instance->TryObserve(Observation) == Runtime::ERuntimeStatus::Ready);
	}
	PIPELINE_REQUIRE(Observation.Lifecycle == Runtime::ERuntimeLifecycle::Stopped);
	Example::FManualReader Reader(*Instance, Owner);
	PIPELINE_REQUIRE(Client->CaptureStopped(Reader, *Replayed) && ExpectedArchive(*Replayed, Variant));
	PIPELINE_REQUIRE(Recorded.Equivalent(*Replayed));
	return true;
}
bool ReplayNative(const Example::FArchive& Recorded, Example::EVariant Variant)
{
	auto Client = Support::TryMakeUnique<Example::FScenario>();
	auto Replayed = Support::TryMakeUnique<Example::FArchive>();
	Support::TShared<Runtime::FRuntimeInstance> Instance;
	Runtime::FRuntimeOwner Owner;
	PIPELINE_REQUIRE(Client && Replayed && Client->PrepareReplay(Recorded, Instance, Owner));
	Runtime::FRuntimeWorker Worker;
	PIPELINE_REQUIRE(Worker.Start(Instance, Owner) == Runtime::ERuntimeWorkerStatus::Ready);
	std::atomic_bool Finished{false}, TimedOut{false};
	std::thread Watchdog(
		[&]
		{
			const auto Deadline = std::chrono::steady_clock::now() + CompletePipelineWatchdog;
			while (!Finished.load(std::memory_order_acquire))
			{
				if (std::chrono::steady_clock::now() >= Deadline)
				{
					TimedOut.store(true, std::memory_order_release);
					static_cast<void>(Worker.RequestStop());
					break;
				}
				std::this_thread::yield();
			}
		});
	const auto Joined = Worker.Join();
	Finished.store(true, std::memory_order_release);
	Watchdog.join();
	Runtime::FRuntimeWorkerObservation Observation;
	PIPELINE_REQUIRE(!TimedOut.load(std::memory_order_acquire) && Joined == Runtime::ERuntimeWorkerStatus::Ready &&
					 Worker.TryObserve(Observation) == Runtime::ERuntimeWorkerStatus::Ready && Observation.bJoined &&
					 Observation.Runtime.Lifecycle == Runtime::ERuntimeLifecycle::Stopped);
	PIPELINE_REQUIRE(Client->CaptureStopped(Worker, *Replayed) && ExpectedArchive(*Replayed, Variant));
	PIPELINE_REQUIRE(Recorded.Equivalent(*Replayed));
	return true;
}
bool CompletePipeline(Example::EVariant Variant)
{
	auto Recorded = Support::TryMakeUnique<Example::FArchive>();
	PIPELINE_REQUIRE(Recorded && RecordManual(Variant, *Recorded));
	PIPELINE_REQUIRE(ReplayManual(*Recorded, Variant) && ReplayNative(*Recorded, Variant));
	return true;
}
} // namespace
int main(int ArgumentCount, char** Arguments)
{
	if (ArgumentCount != 2)
	{
		return 2;
	}
	const std::string_view Case = Arguments[1];
	if (Case == "required")
	{
		return CompletePipeline(Example::EVariant::RequiredOnly) ? 0 : 1;
	}
	if (Case == "all")
	{
		return CompletePipeline(Example::EVariant::AllEnabled) ? 0 : 1;
	}
	return 2;
}
