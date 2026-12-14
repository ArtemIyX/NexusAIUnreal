#pragma once

#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeReplay.h"
#include "AIRuntime/RuntimeWorker.h"
#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "AIRuntime/RuntimeBlackboardProtocol.h"
#include "AIRuntime/RuntimeActionsProtocol.h"
#include "AIRuntime/RuntimePlanningProtocol.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "AITransport/OwnedMessageLane.h"
#include "AITransport/SnapshotStore.h"
#include "Attention/Attention.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/SpatialNavSnapshot.h"
#include "Foliage/Bake/FoliageCook.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace Nexus::PortableExample
{
using namespace AIRuntime;
template<typename T> using TBuffer = RuntimeSupport::FBuffer<T>;
template<typename T> inline std::span<T> View(TBuffer<T>& Buffer) noexcept
{
	return {Buffer.data(), Buffer.size()};
}
template<typename T> inline std::span<const T> View(const TBuffer<T>& Buffer) noexcept
{
	return {Buffer.data(), Buffer.size()};
}
enum class EVariant : std::uint8_t { RequiredOnly, AllEnabled };
inline constexpr std::uint64_t ClientSource = 10, ProviderSource = 20, ObserverStage = 99;
inline constexpr std::uint32_t ExpectedOption = 75, ExpectedGoapAction = 71, ExpectedHtnOperator = 72;
inline constexpr std::array<std::uint64_t, 3> ExpectedActions{2601, 2602, 2603};
inline constexpr std::size_t MaxClientTicks = 512, MaxArchiveRecords = 256, MaxRevisions = 8;
inline constexpr std::size_t MaxCanonicalBytes = 1024 * 1024, MaxSnapshotBytes = 65536;
struct FSemanticSummary
{
	std::uint32_t SelectedOption = 0, GoapAction = 0, HtnPrimitive = UINT32_MAX, HtnOperator = 0;
	std::array<std::uint64_t, 3> BegunActions{};
	std::uint32_t BeginCount = 0, AcknowledgedIntentions = 0;
	std::uint64_t BeliefTrackHighWater = 0, SpatialRows = 0;
	[[nodiscard]] bool IsExpected() const noexcept
	{
		return SelectedOption == ExpectedOption && GoapAction == ExpectedGoapAction && HtnPrimitive == 0
			&& HtnOperator == ExpectedHtnOperator && BegunActions == ExpectedActions && BeginCount == 3
			&& AcknowledgedIntentions == 3 && BeliefTrackHighWater != 0 && SpatialRows != 0;
	}
	bool operator==(const FSemanticSummary&) const = default;
};
struct FObservedPublication
{
	std::uint64_t Stage = 0, ObserverTick = 0;
	FStagePublication Publication;
	std::size_t Offset = 0;
	bool operator==(const FObservedPublication&) const = default;
};
// The observer only copies declared stage inputs; it neither submits work nor advances time.
class FPublicationRecorder final : public IRuntimeStage
{
public:
	[[nodiscard]] bool Prepare(const FRuntimeConfig& Config) noexcept
	{
		StageCount = 0;
		for (std::uint64_t Id = 1; Id <= 10; ++Id)
		{
			const bool Enabled = Id == 1 ? Config.Utility.bEnabled : Id == 2 ? Config.Spatial.bEnabled
				: Id == 3 ? Config.Stimulus.bEnabled : Id == 4 ? Config.Hearing.bEnabled
				: Id == 5 ? Config.Vision.bEnabled : Id == 6 ? Config.Attention.bEnabled
				: Id == 7 ? Config.Beliefs.bEnabled : Id == 8 ? Config.Blackboard.bEnabled
				: Id == 9 ? Config.Actions.bHfsmEnabled || Config.Actions.bReservationsEnabled
				: Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled;
			if (Enabled)
			{
				Stages[StageCount++] = Id;
			}
		}
		return Records.TryResize(MaxClientTicks * StageCount) && Bytes.TryResize(64 * 1024 * 1024);
	}
	[[nodiscard]] std::uint64_t RetainedBytes() const noexcept override
	{
		return sizeof(*this) + Records.size() * sizeof(FObservedPublication) + Bytes.size();
	}
	[[nodiscard]] bool CopyTo(TBuffer<FObservedPublication>& OutRecords, TBuffer<std::byte>& OutBytes) const noexcept
	{
		return !bOverflow && OutRecords.TryAssign(Records.begin(), Records.begin() + RecordCount)
			&& OutBytes.TryAssign(Bytes.begin(), Bytes.begin() + ByteCount);
	}
	[[nodiscard]] std::span<const std::uint64_t> StageIds() const noexcept { return std::span{Stages}.first(StageCount); }
private:
	void ResetForInstance() noexcept override { RecordCount = ByteCount = 0; bOverflow = false; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		for (const auto Id : StageIds())
		{
			FStageReadView Read;
			if (Context.Read(Id, Read) != ERuntimeStatus::Ready || RecordCount == Records.size() || Read.Bytes.size() > Bytes.size() - ByteCount)
			{
				bOverflow = true;
				return ERuntimeStatus::CapacityExceeded;
			}
			Records[RecordCount++] = {Id, Context.Tick(), Read.Publication, ByteCount};
			std::copy(Read.Bytes.begin(), Read.Bytes.end(), Bytes.begin() + ByteCount);
			ByteCount += Read.Bytes.size();
		}
		return ERuntimeStatus::Ready;
	}
	std::array<std::uint64_t, 10> Stages{};
	std::size_t StageCount = 0, RecordCount = 0, ByteCount = 0;
	bool bOverflow = false;
	TBuffer<FObservedPublication> Records;
	TBuffer<std::byte> Bytes;
};
class FManualReader
{
public:
	FManualReader(FRuntimeInstance& InRuntime, FRuntimeOwner InOwner) noexcept : Runtime(InRuntime), Owner(InOwner) {}
	[[nodiscard]] ERuntimeStatus ReadRuntimeReplaySetup(FRuntimeReplaySetup& Out) const noexcept { return Runtime.ReadRuntimeReplaySetup(Owner, Out); }
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionTrace(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept
	{ return Runtime.TryExtractAdmissionTrace(Owner, Source, Buffers, Out); }
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionControl(FAdmissionControlRecord& Out) noexcept { return Runtime.TryExtractAdmissionControl(Owner, Out); }
	[[nodiscard]] ERuntimeStatus CopyPlans(std::span<FRuntimePlanningPlanValue> Values, std::size_t& Count) const noexcept { return Runtime.CopyPlans(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopyActionIntentionJournal(std::span<FRuntimeActionIntention> Values, std::size_t& Count) const noexcept { return Runtime.CopyActionIntentionJournal(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus AcquireHfsmProgramPublisher(FHfsmProgramPublisher& Out) noexcept { return Runtime.AcquireHfsmProgramPublisher(Owner, Out); }
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogRevision(std::uint32_t Index, std::span<std::byte> Bytes, FUtilityRevisionKey& Key, std::size_t& Written) const noexcept
	{ return Runtime.CopyUtilityCatalogRevision(Owner, Index, Bytes, Key, Written); }
	[[nodiscard]] ERuntimeStatus CopySpatialSourceRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialSourceKey& Key, std::size_t& Written) const noexcept
	{ return Runtime.CopySpatialSourceRevision(Owner, Index, Bytes, Key, Written); }
	[[nodiscard]] ERuntimeStatus CopySpatialExposureRevision(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialExposureKey& Key, std::size_t& Written, std::uint32_t* StorageOrdinal = nullptr) const noexcept
	{ return Runtime.CopySpatialExposureRevision(Owner, Index, Bytes, Key, Written, StorageOrdinal); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionScene(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeFoliageKey& Key, std::size_t& Written) const noexcept
	{ return Runtime.CopyPerceptionScene(Owner, Index, Bytes, Key, Written); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationRevision(std::uint32_t Index, std::span<std::byte> Bytes, Beliefs::FBeliefNavigationKey& Key, std::size_t& Written) const noexcept
	{ return Runtime.CopyPerceptionNavigationRevision(Owner, Index, Bytes, Key, Written); }
	[[nodiscard]] ERuntimeStatus CopyConditionBundleRevision(std::uint32_t Index, std::span<std::byte> Bytes, ConditionVM::FConditionBundleKey& Key, std::size_t& Written) const noexcept
	{ return Runtime.CopyConditionBundleRevision(Owner, Index, Bytes, Key, Written); }
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimeHfsmProgramKey& Key, std::size_t& Written) const noexcept
	{ return Runtime.CopyHfsmProgramRevision(Owner, Index, Bytes, Key, Written); }
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramRevision(std::uint32_t Index, std::span<std::byte> Bytes, FRuntimePlanningProgramKey& Key, std::size_t& Written) const noexcept
	{ return Runtime.CopyPlanningProgramRevision(Owner, Index, Bytes, Key, Written); }
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogVisibility(std::span<FUtilityCatalogVisibility> Values, std::size_t& Count) const noexcept { return Runtime.CopyUtilityCatalogVisibility(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopySpatialSourceVisibility(std::span<FSpatialSourceVisibility> Values, std::size_t& Count) const noexcept { return Runtime.CopySpatialSourceVisibility(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionSceneVisibility(std::span<FFoliageSceneVisibility> Values, std::size_t& Count) const noexcept { return Runtime.CopyPerceptionSceneVisibility(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationVisibility(std::span<FBeliefNavigationVisibility> Values, std::size_t& Count) const noexcept { return Runtime.CopyPerceptionNavigationVisibility(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopyConditionBundleVisibility(std::span<FConditionBundleVisibility> Values, std::size_t& Count) const noexcept { return Runtime.CopyConditionBundleVisibility(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramVisibility(std::span<FHfsmProgramVisibility> Values, std::size_t& Count) const noexcept { return Runtime.CopyHfsmProgramVisibility(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramVisibility(std::span<FPlanningProgramVisibility> Values, std::size_t& Count) const noexcept { return Runtime.CopyPlanningProgramVisibility(Owner, Values, Count); }
	[[nodiscard]] ERuntimeStatus CopySpatialDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FSpatialDispatchRecord& Record, std::size_t& Written) const noexcept { return Runtime.CopySpatialDispatch(Owner, Index, Bytes, Record, Written); }
	[[nodiscard]] ERuntimeStatus CopyPerceptionVisionDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FVisionDispatchRecord& Record, std::size_t& Written) const noexcept { return Runtime.CopyPerceptionVisionDispatch(Owner, Index, Bytes, Record, Written); }
private:
	FRuntimeInstance& Runtime;
	FRuntimeOwner Owner;
};
struct FStoredAdmission
{
	FAdmissionReplayRecord Value;
	TBuffer<std::byte> Request, InputSnapshot, Reply, ReplySnapshot;
};
class FArchive
{
public:
	FRuntimeReplaySetup Setup;
	TBuffer<FObservedPublication> Publications;
	TBuffer<std::byte> PublicationBytes;
	TBuffer<FRuntimePlanningPlanValue> Plans;
	TBuffer<FRuntimeActionIntention> Journal;
	[[nodiscard]] const FSemanticSummary& SemanticSummary() const noexcept { return Summary; }
	[[nodiscard]] bool HasNeverVisibleRevision() const noexcept
	{
		return Setup.Topology.HfsmProgramCount > 0 && !HfsmVisibility.empty()
			&& HfsmVisibility[HfsmVisibility.size() - 1].PublishedPrefix < Setup.Topology.HfsmProgramCount;
	}
	[[nodiscard]] bool HasExposureAliases() const noexcept
	{
		const auto RootIndex = [this](std::size_t Index) noexcept
		{
			for (std::size_t Hop = 0; Hop < SpatialExposures.size(); ++Hop)
			{
				const auto Ordinal = SpatialExposures[Index].StorageOrdinal;
				if (Ordinal == UINT32_MAX) { return Index; }
				if (Ordinal >= Index) { return SpatialExposures.size(); }
				Index = Ordinal;
			}
			return SpatialExposures.size();
		};
		for (std::size_t First = 0; First < SpatialExposures.size(); ++First)
		{
			const auto FirstRoot = RootIndex(First);
			if (FirstRoot == SpatialExposures.size()) { continue; }
			for (std::size_t Second = First + 1; Second < SpatialExposures.size(); ++Second)
			{
				if (FirstRoot == RootIndex(Second) && SpatialExposures[First].Key != SpatialExposures[Second].Key)
				{
					return true;
				}
			}
		}
		return false;
	}
	[[nodiscard]] FRuntimeReplayInputsView Inputs() const noexcept
	{
		FRuntimeReplayInputsView Out;
		Out.AdmissionRecords = View(AdmissionRecords);
		Out.Controls = View(Controls);
		Out.UtilityRevisions = View(UtilityRevisions);
		Out.SpatialSources = View(SpatialSources);
		Out.SpatialExposures = View(SpatialExposures);
		Out.Scenes = View(Scenes);
		Out.Navigation = View(Navigation);
		Out.ConditionBundles = View(ConditionBundles);
		Out.HfsmPrograms = View(HfsmPrograms);
		Out.PlanningPrograms = View(PlanningPrograms);
		Out.UtilityVisibility = View(UtilityVisibility);
		Out.SpatialVisibility = View(SpatialVisibility);
		Out.SceneVisibility = View(SceneVisibility);
		Out.NavigationVisibility = View(NavigationVisibility);
		Out.ConditionVisibility = View(ConditionVisibility);
		Out.HfsmVisibility = View(HfsmVisibility);
		Out.PlanningVisibility = View(PlanningVisibility);
		Out.SpatialDispatches = View(SpatialDispatches);
		Out.VisionDispatches = View(VisionDispatches);
		return Out;
	}
	[[nodiscard]] bool CaptureStopped(FRuntimeInstance& Runtime, FRuntimeOwner Owner) noexcept
	{
		FManualReader Reader(Runtime, Owner);
		return CaptureStopped(Reader);
	}
	template<typename TReader> [[nodiscard]] bool CaptureStopped(TReader& Reader) noexcept
	{
		if (Reader.ReadRuntimeReplaySetup(Setup) != ERuntimeStatus::Ready)
		{
			return false;
		}
		if (Setup.Topology.UtilityRevisionCount > MaxRevisions || !UtilityRevisions.TryResize(Setup.Topology.UtilityRevisionCount) || !UtilityRevisionsStorage.TryResize(Setup.Topology.UtilityRevisionCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.UtilityRevisionCount; ++Index)
		{
			auto& Buffer = UtilityRevisionsStorage[Index];
			auto& Entry = UtilityRevisions[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopyUtilityCatalogRevision(Index, View(Buffer), Entry.Key, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.CanonicalBytes = View(Buffer);
		}
		if (Setup.Topology.SpatialSourceCount > MaxRevisions || !SpatialSources.TryResize(Setup.Topology.SpatialSourceCount) || !SpatialSourcesStorage.TryResize(Setup.Topology.SpatialSourceCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.SpatialSourceCount; ++Index)
		{
			auto& Buffer = SpatialSourcesStorage[Index];
			auto& Entry = SpatialSources[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopySpatialSourceRevision(Index, View(Buffer), Entry.Key, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.Bytes = View(Buffer);
		}
		if (Setup.Topology.SpatialExposureCount > MaxRevisions || !SpatialExposures.TryResize(Setup.Topology.SpatialExposureCount) || !SpatialExposuresStorage.TryResize(Setup.Topology.SpatialExposureCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.SpatialExposureCount; ++Index)
		{
			auto& Buffer = SpatialExposuresStorage[Index];
			auto& Entry = SpatialExposures[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopySpatialExposureRevision(Index, View(Buffer), Entry.Key, Written, &Entry.StorageOrdinal) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.Bytes = View(Buffer);
		}
		if (Setup.Topology.SceneCount > MaxRevisions || !Scenes.TryResize(Setup.Topology.SceneCount) || !ScenesStorage.TryResize(Setup.Topology.SceneCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.SceneCount; ++Index)
		{
			auto& Buffer = ScenesStorage[Index];
			auto& Entry = Scenes[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopyPerceptionScene(Index, View(Buffer), Entry.Key, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.Bytes = View(Buffer);
		}
		if (Setup.Topology.NavigationCount > MaxRevisions || !Navigation.TryResize(Setup.Topology.NavigationCount) || !NavigationStorage.TryResize(Setup.Topology.NavigationCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.NavigationCount; ++Index)
		{
			auto& Buffer = NavigationStorage[Index];
			auto& Entry = Navigation[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopyPerceptionNavigationRevision(Index, View(Buffer), Entry.Key, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.Bytes = View(Buffer);
		}
		if (Setup.Topology.ConditionBundleCount > MaxRevisions || !ConditionBundles.TryResize(Setup.Topology.ConditionBundleCount) || !ConditionBundlesStorage.TryResize(Setup.Topology.ConditionBundleCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.ConditionBundleCount; ++Index)
		{
			auto& Buffer = ConditionBundlesStorage[Index];
			auto& Entry = ConditionBundles[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopyConditionBundleRevision(Index, View(Buffer), Entry.Key, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.Bytes = View(Buffer);
		}
		if (Setup.Topology.HfsmProgramCount > MaxRevisions || !HfsmPrograms.TryResize(Setup.Topology.HfsmProgramCount) || !HfsmProgramsStorage.TryResize(Setup.Topology.HfsmProgramCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.HfsmProgramCount; ++Index)
		{
			auto& Buffer = HfsmProgramsStorage[Index];
			auto& Entry = HfsmPrograms[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopyHfsmProgramRevision(Index, View(Buffer), Entry.Key, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.Bytes = View(Buffer);
		}
		if (Setup.Topology.PlanningProgramCount > MaxRevisions || !PlanningPrograms.TryResize(Setup.Topology.PlanningProgramCount) || !PlanningProgramsStorage.TryResize(Setup.Topology.PlanningProgramCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.PlanningProgramCount; ++Index)
		{
			auto& Buffer = PlanningProgramsStorage[Index];
			auto& Entry = PlanningPrograms[Index];
			std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopyPlanningProgramRevision(Index, View(Buffer), Entry.Key, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written);
			Entry.Bytes = View(Buffer);
		}
		if (!UtilityVisibility.TryResize(MaxClientTicks)) { return false; }
		std::size_t UtilityVisibilityCount = 0;
		if (Reader.CopyUtilityCatalogVisibility(View(UtilityVisibility), UtilityVisibilityCount) != ERuntimeStatus::Ready) { return false; }
		UtilityVisibility.resize(UtilityVisibilityCount);
		if (!SpatialVisibility.TryResize(MaxClientTicks)) { return false; }
		std::size_t SpatialVisibilityCount = 0;
		if (Reader.CopySpatialSourceVisibility(View(SpatialVisibility), SpatialVisibilityCount) != ERuntimeStatus::Ready) { return false; }
		SpatialVisibility.resize(SpatialVisibilityCount);
		if (!SceneVisibility.TryResize(MaxClientTicks)) { return false; }
		std::size_t SceneVisibilityCount = 0;
		if (Reader.CopyPerceptionSceneVisibility(View(SceneVisibility), SceneVisibilityCount) != ERuntimeStatus::Ready) { return false; }
		SceneVisibility.resize(SceneVisibilityCount);
		if (!NavigationVisibility.TryResize(MaxClientTicks)) { return false; }
		std::size_t NavigationVisibilityCount = 0;
		if (Reader.CopyPerceptionNavigationVisibility(View(NavigationVisibility), NavigationVisibilityCount) != ERuntimeStatus::Ready) { return false; }
		NavigationVisibility.resize(NavigationVisibilityCount);
		if (!ConditionVisibility.TryResize(MaxClientTicks)) { return false; }
		std::size_t ConditionVisibilityCount = 0;
		if (Reader.CopyConditionBundleVisibility(View(ConditionVisibility), ConditionVisibilityCount) != ERuntimeStatus::Ready) { return false; }
		ConditionVisibility.resize(ConditionVisibilityCount);
		if (!HfsmVisibility.TryResize(MaxClientTicks)) { return false; }
		std::size_t HfsmVisibilityCount = 0;
		if (Reader.CopyHfsmProgramVisibility(View(HfsmVisibility), HfsmVisibilityCount) != ERuntimeStatus::Ready) { return false; }
		HfsmVisibility.resize(HfsmVisibilityCount);
		if (!PlanningVisibility.TryResize(MaxClientTicks)) { return false; }
		std::size_t PlanningVisibilityCount = 0;
		if (Reader.CopyPlanningProgramVisibility(View(PlanningVisibility), PlanningVisibilityCount) != ERuntimeStatus::Ready) { return false; }
		PlanningVisibility.resize(PlanningVisibilityCount);
		if (Setup.Topology.SpatialDispatchCount > MaxArchiveRecords || Setup.Topology.VisionDispatchCount > MaxArchiveRecords
			|| !SpatialDispatches.TryResize(Setup.Topology.SpatialDispatchCount) || !SpatialDispatchStorage.TryResize(Setup.Topology.SpatialDispatchCount)
			|| !VisionDispatches.TryResize(Setup.Topology.VisionDispatchCount) || !VisionDispatchStorage.TryResize(Setup.Topology.VisionDispatchCount)) { return false; }
		for (std::uint32_t Index = 0; Index < Setup.Topology.SpatialDispatchCount; ++Index)
		{
			auto& Buffer = SpatialDispatchStorage[Index]; auto& Entry = SpatialDispatches[Index]; std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopySpatialDispatch(Index, View(Buffer), Entry.Record, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written); Entry.Bytes = View(Buffer);
		}
		for (std::uint32_t Index = 0; Index < Setup.Topology.VisionDispatchCount; ++Index)
		{
			auto& Buffer = VisionDispatchStorage[Index]; auto& Entry = VisionDispatches[Index]; std::size_t Written = 0;
			if (!Buffer.TryResize(MaxCanonicalBytes) || Reader.CopyPerceptionVisionDispatch(Index, View(Buffer), Entry.Record, Written) != ERuntimeStatus::Ready) { return false; }
			Buffer.resize(Written); Entry.Bytes = View(Buffer);
		}
		if (!AdmissionStorage.TryResize(MaxArchiveRecords + 1) || !AdmissionRecords.TryResize(MaxArchiveRecords)) { return false; }
		std::size_t RecordCount = 0;
		for (const auto Source : {ClientSource, ProviderSource})
		{
			for (;;)
			{
				if (RecordCount == AdmissionStorage.size()) { return false; }
				auto& Entry = AdmissionStorage[RecordCount];
				if (!Entry.Request.TryResize(4096) || !Entry.InputSnapshot.TryResize(MaxSnapshotBytes)
					|| !Entry.Reply.TryResize(4096) || !Entry.ReplySnapshot.TryResize(MaxSnapshotBytes)) { return false; }
				const auto Status = Reader.TryExtractAdmissionTrace(Source, {View(Entry.Request), View(Entry.InputSnapshot), View(Entry.Reply), View(Entry.ReplySnapshot)}, Entry.Value.Record);
				if (Status == ERuntimeStatus::Empty) { break; }
				if (Status != ERuntimeStatus::Ready || RecordCount == AdmissionRecords.size()) { return false; }
				const auto& Record = Entry.Value.Record;
				Entry.Request.resize(Record.RequestBytes); Entry.InputSnapshot.resize(Record.InputSnapshotBytes);
				Entry.Reply.resize(Record.ReplyBytes); Entry.ReplySnapshot.resize(Record.ReplySnapshotBytes);
				Entry.Value.Request = View(Entry.Request); Entry.Value.InputSnapshot = View(Entry.InputSnapshot);
				Entry.Value.Reply = View(Entry.Reply); Entry.Value.ReplySnapshot = View(Entry.ReplySnapshot);
				AdmissionRecords[RecordCount++] = Entry.Value;
			}
		}
		AdmissionRecords.resize(RecordCount);
		std::sort(AdmissionRecords.begin(), AdmissionRecords.end(), [](const auto& Left, const auto& Right) { return Left.Record.IntakeOrdinal < Right.Record.IntakeOrdinal; });
		if (!Controls.TryResize(MaxArchiveRecords)) { return false; }
		std::size_t ControlCount = 0;
		for (;;)
		{
			FAdmissionControlRecord Control;
			const auto Status = Reader.TryExtractAdmissionControl(Control);
			if (Status == ERuntimeStatus::Empty) { break; }
			if (Status != ERuntimeStatus::Ready || ControlCount == Controls.size()) { return false; }
			Controls[ControlCount++] = Control;
		}
		Controls.resize(ControlCount);
		std::size_t PlanCount = 0, JournalCount = 0;
		if (!Plans.TryResize(32) || !Journal.TryResize(MaxArchiveRecords)
			|| Reader.CopyPlans(View(Plans), PlanCount) != ERuntimeStatus::Ready
			|| Reader.CopyActionIntentionJournal(View(Journal), JournalCount) != ERuntimeStatus::Ready) { return false; }
		Plans.resize(PlanCount); Journal.resize(JournalCount);
		return ExtractSummary();
	}
	[[nodiscard]] bool Equivalent(const FArchive& Other) const noexcept
	{
		if (!(Setup == Other.Setup) || !Equal(Publications, Other.Publications) || !Equal(PublicationBytes, Other.PublicationBytes)
			|| !Equal(Plans, Other.Plans) || !Equal(Journal, Other.Journal) || !Equal(Controls, Other.Controls)
			|| Summary != Other.Summary || AdmissionRecords.size() != Other.AdmissionRecords.size()) { return false; }
		for (std::size_t Index = 0; Index < AdmissionRecords.size(); ++Index)
		{
			const auto& Left = AdmissionRecords[Index]; const auto& Right = Other.AdmissionRecords[Index];
			if (Left.Record != Right.Record || !std::ranges::equal(Left.Request, Right.Request) || !std::ranges::equal(Left.InputSnapshot, Right.InputSnapshot)
				|| !std::ranges::equal(Left.Reply, Right.Reply) || !std::ranges::equal(Left.ReplySnapshot, Right.ReplySnapshot)) { return false; }
		}
		if (UtilityRevisions.size() != Other.UtilityRevisions.size()) { return false; }
		for (std::size_t Index = 0; Index < UtilityRevisions.size(); ++Index)
		{
			if (UtilityRevisions[Index].Key != Other.UtilityRevisions[Index].Key || !std::ranges::equal(UtilityRevisions[Index].CanonicalBytes, Other.UtilityRevisions[Index].CanonicalBytes)) { return false; }
		}
		if (SpatialSources.size() != Other.SpatialSources.size()) { return false; }
		for (std::size_t Index = 0; Index < SpatialSources.size(); ++Index)
		{
			if (SpatialSources[Index].Key != Other.SpatialSources[Index].Key || !std::ranges::equal(SpatialSources[Index].Bytes, Other.SpatialSources[Index].Bytes)) { return false; }
		}
		if (SpatialExposures.size() != Other.SpatialExposures.size()) { return false; }
		for (std::size_t Index = 0; Index < SpatialExposures.size(); ++Index)
		{
			if (SpatialExposures[Index].Key != Other.SpatialExposures[Index].Key || !std::ranges::equal(SpatialExposures[Index].Bytes, Other.SpatialExposures[Index].Bytes) || SpatialExposures[Index].StorageOrdinal != Other.SpatialExposures[Index].StorageOrdinal) { return false; }
		}
		if (Scenes.size() != Other.Scenes.size()) { return false; }
		for (std::size_t Index = 0; Index < Scenes.size(); ++Index)
		{
			if (Scenes[Index].Key != Other.Scenes[Index].Key || !std::ranges::equal(Scenes[Index].Bytes, Other.Scenes[Index].Bytes)) { return false; }
		}
		if (Navigation.size() != Other.Navigation.size()) { return false; }
		for (std::size_t Index = 0; Index < Navigation.size(); ++Index)
		{
			if (Navigation[Index].Key != Other.Navigation[Index].Key || !std::ranges::equal(Navigation[Index].Bytes, Other.Navigation[Index].Bytes)) { return false; }
		}
		if (ConditionBundles.size() != Other.ConditionBundles.size()) { return false; }
		for (std::size_t Index = 0; Index < ConditionBundles.size(); ++Index)
		{
			if (ConditionBundles[Index].Key != Other.ConditionBundles[Index].Key || !std::ranges::equal(ConditionBundles[Index].Bytes, Other.ConditionBundles[Index].Bytes)) { return false; }
		}
		if (HfsmPrograms.size() != Other.HfsmPrograms.size()) { return false; }
		for (std::size_t Index = 0; Index < HfsmPrograms.size(); ++Index)
		{
			if (HfsmPrograms[Index].Key != Other.HfsmPrograms[Index].Key || !std::ranges::equal(HfsmPrograms[Index].Bytes, Other.HfsmPrograms[Index].Bytes)) { return false; }
		}
		if (PlanningPrograms.size() != Other.PlanningPrograms.size()) { return false; }
		for (std::size_t Index = 0; Index < PlanningPrograms.size(); ++Index)
		{
			if (PlanningPrograms[Index].Key != Other.PlanningPrograms[Index].Key || !std::ranges::equal(PlanningPrograms[Index].Bytes, Other.PlanningPrograms[Index].Bytes)) { return false; }
		}
		if (!Equal(UtilityVisibility, Other.UtilityVisibility)) { return false; }
		if (!Equal(SpatialVisibility, Other.SpatialVisibility)) { return false; }
		if (!Equal(SceneVisibility, Other.SceneVisibility)) { return false; }
		if (!Equal(NavigationVisibility, Other.NavigationVisibility)) { return false; }
		if (!Equal(ConditionVisibility, Other.ConditionVisibility)) { return false; }
		if (!Equal(HfsmVisibility, Other.HfsmVisibility)) { return false; }
		if (!Equal(PlanningVisibility, Other.PlanningVisibility)) { return false; }
		if (SpatialDispatches.size() != Other.SpatialDispatches.size() || VisionDispatches.size() != Other.VisionDispatches.size()) { return false; }
		for (std::size_t Index = 0; Index < SpatialDispatches.size(); ++Index)
		{
			if (SpatialDispatches[Index].Record != Other.SpatialDispatches[Index].Record || !std::ranges::equal(SpatialDispatches[Index].Bytes, Other.SpatialDispatches[Index].Bytes)) { return false; }
		}
		for (std::size_t Index = 0; Index < VisionDispatches.size(); ++Index)
		{
			if (VisionDispatches[Index].Record != Other.VisionDispatches[Index].Record || !std::ranges::equal(VisionDispatches[Index].Bytes, Other.VisionDispatches[Index].Bytes)) { return false; }
		}
		return true;
	}
private:
	template<typename T> static bool Equal(const TBuffer<T>& Left, const TBuffer<T>& Right) noexcept { return std::ranges::equal(View(Left), View(Right)); }
	[[nodiscard]] bool ExtractSummary() noexcept;
	FSemanticSummary Summary;
	TBuffer<FAdmissionReplayRecord> AdmissionRecords;
	TBuffer<FStoredAdmission> AdmissionStorage;
	TBuffer<FAdmissionControlRecord> Controls;
	TBuffer<FUtilityReplayRevisionView> UtilityRevisions;
	TBuffer<TBuffer<std::byte>> UtilityRevisionsStorage;
	TBuffer<FSpatialReplaySource> SpatialSources;
	TBuffer<TBuffer<std::byte>> SpatialSourcesStorage;
	TBuffer<FSpatialReplayExposure> SpatialExposures;
	TBuffer<TBuffer<std::byte>> SpatialExposuresStorage;
	TBuffer<FPerceptionReplayScene> Scenes;
	TBuffer<TBuffer<std::byte>> ScenesStorage;
	TBuffer<FPerceptionReplayNavigation> Navigation;
	TBuffer<TBuffer<std::byte>> NavigationStorage;
	TBuffer<FPerceptionReplayConditionBundle> ConditionBundles;
	TBuffer<TBuffer<std::byte>> ConditionBundlesStorage;
	TBuffer<FPerceptionReplayHfsmProgram> HfsmPrograms;
	TBuffer<TBuffer<std::byte>> HfsmProgramsStorage;
	TBuffer<FPerceptionReplayPlanningProgram> PlanningPrograms;
	TBuffer<TBuffer<std::byte>> PlanningProgramsStorage;
	TBuffer<FUtilityCatalogVisibility> UtilityVisibility;
	TBuffer<FSpatialSourceVisibility> SpatialVisibility;
	TBuffer<FFoliageSceneVisibility> SceneVisibility;
	TBuffer<FBeliefNavigationVisibility> NavigationVisibility;
	TBuffer<FConditionBundleVisibility> ConditionVisibility;
	TBuffer<FHfsmProgramVisibility> HfsmVisibility;
	TBuffer<FPlanningProgramVisibility> PlanningVisibility;
	TBuffer<FSpatialReplayDispatch> SpatialDispatches;
	TBuffer<FVisionReplayDispatch> VisionDispatches;
	TBuffer<TBuffer<std::byte>> SpatialDispatchStorage, VisionDispatchStorage;
};
inline bool FArchive::ExtractSummary() noexcept
{
	Summary = {};
	std::array<std::uint64_t, 3> Seen{};
	std::uint64_t LastAck = 0;
	for (const auto& Entry : AdmissionRecords)
	{
		if (Entry.Record.Outcome != AITransport::ERequestOutcome::Completed) { continue; }
		if (Entry.Record.ReplySchema == static_cast<std::uint32_t>(EUtilityWireSchema::Reply))
		{
			FUtilityCommandReply Reply;
			if (DecodeUtilityReply(Entry.Reply, Reply) != ERuntimeStatus::Ready) { return false; }
			if (Reply.Kind == EUtilityCommand::ReadObservation && Reply.Decision.Observation.Choice.Identity.Option == ExpectedOption)
			{ Summary.SelectedOption = ExpectedOption; }
		}
		else if (Entry.Record.ReplySchema == BeliefsReplySchema)
		{
			FRuntimeBeliefsReply Reply;
			if (DecodeBeliefsReply(Entry.Reply, Reply) != ERuntimeStatus::Ready) { return false; }
			Summary.BeliefTrackHighWater = (std::max<std::uint64_t>)(Summary.BeliefTrackHighWater, Reply.State.Counters.TrackHighWater);
		}
		else if (Entry.Record.ReplySchema == PlanningReplySchema)
		{
			FRuntimePlanningReply Reply;
			if (DecodePlanningReply(Entry.Reply, Reply) != ERuntimeStatus::Ready) { return false; }
			if (Reply.Value.Disposition == EPlanningDisposition::Found && Reply.Value.StepCount != 0)
			{
				if (Reply.Value.Kind == EPlanningProgramKind::Goap) { Summary.GoapAction = Reply.Value.Steps[0].Action; }
				else { Summary.HtnPrimitive = Reply.Value.Steps[0].Primitive; Summary.HtnOperator = Reply.Value.Steps[0].Action; }
			}
		}
		else if (Entry.Record.ReplySchema == ActionsReplySchema)
		{
			FRuntimeActionReply Reply;
			std::array<FRuntimeActionIntention, 8> Intentions{};
			std::array<FRuntimeReservationObservation, 8> Reservations{};
			if (DecodeActionsReply(Entry.Reply, {Intentions, Reservations}, Reply) != ERuntimeStatus::Ready) { return false; }
			for (const auto& Intention : Reply.Intentions)
			{
				if (Intention.Kind == ERuntimeActionIntentionKind::Begin && Summary.BeginCount < Seen.size()
					&& std::find(Seen.begin(), Seen.end(), Intention.Sequence) == Seen.end())
				{
					Seen[Summary.BeginCount] = Intention.Sequence;
					Summary.BegunActions[Summary.BeginCount++] = Intention.Action;
				}
			}
			if (Reply.Kind == ERuntimeActionCommand::ReleaseIntentionsThrough && Reply.Disposition == EActionDisposition::Ready)
			{
				FRuntimeActionCommand Command;
				if (DecodeActionsCommand(Entry.Request, Command) != ERuntimeStatus::Ready) { return false; }
				if (Command.Cursor > LastAck) { ++Summary.AcknowledgedIntentions; LastAck = Command.Cursor; }
			}
		}
		else if (Entry.Record.ReplySchema == static_cast<std::uint32_t>(ESpatialQueryWireSchema::Reply))
		{
			FSpatialQueryCommandReply Reply;
			if (DecodeSpatialQueryReply(Entry.Reply, Reply) != ERuntimeStatus::Ready) { return false; }
			if (Reply.Kind == ESpatialQueryCommand::ReadChunk && !Reply.Chunk.empty())
			{
				FSpatialQueryArtifactScratch Scratch;
				FSpatialQueryArtifactView Artifact;
				if (DecodeSpatialQueryArtifact(Reply.Chunk, Scratch, Artifact) != ERuntimeStatus::Ready) { return false; }
				Summary.SpatialRows = Artifact.Rows.size();
			}
		}
	}
	return true;
}
class FValuePort
{
public:
	FAgentSourceKey Source;
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Requests;
	AITransport::FReplyConsumer Replies;
	AITransport::FRequestReply Reply;
	[[nodiscard]] bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner, std::uint64_t Id) noexcept
	{
		Source = {Id, 1, 1};
		AITransport::FRequestLimits Limits;
		Limits.MaxOutstanding = Limits.RequestQueueSlots = Limits.CancelQueueSlots = 8;
		Limits.MaxRequestBytes = 4096; Limits.MaxReplyBytes = 4096; Limits.MaxSnapshotBytes = MaxSnapshotBytes;
		Limits.InputSnapshotClones = 0; Limits.TraceRecords = 128; Limits.MaxReservedBytes = 32 * 1024 * 1024;
		AITransport::FRequestReader Reader; AITransport::FReplyWriter Writer;
		return Channel.Prepare(Limits, {26, 1, 0}, {26, Id, 1}, {26, 99, 1}) == AITransport::ETransportStatus::Success
			&& Channel.OpenRoles(Requests, Replies, Reader, Writer) == AITransport::ETransportStatus::Success
			&& Snapshots.Prepare({4, MaxSnapshotBytes, 64, 1024 * 1024}) == AITransport::ETransportStatus::Success
			&& Runtime.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
	}
	[[nodiscard]] bool SendWire(std::uint64_t Stage, std::uint32_t Schema, std::size_t PayloadBytes, std::size_t SnapshotBytes = 0, std::uint32_t SnapshotSchema = 0) noexcept
	{
		AITransport::FSnapshotLease Lease;
		if (SnapshotBytes != 0 && (Snapshots.TryPublish(SnapshotSchema == 0 ? Schema : SnapshotSchema, ++SnapshotRevision, std::span{Snapshot}.first(SnapshotBytes)) != AITransport::ETransportStatus::Success
			|| Snapshots.TryAcquireLatest(Lease) != AITransport::ETransportStatus::Success)) { return false; }
		AITransport::FRequestTicket Ticket;
		return Requests.TryRequest({++Sequence, 0, Stage, Schema, std::span{Payload}.first(PayloadBytes)}, Lease.IsValid() ? &Lease : nullptr, Ticket) == AITransport::ETransportStatus::Success;
	}
	[[nodiscard]] bool Send(const FHearingCommandView& Command) noexcept
	{
		std::size_t Written = 0;
		return EncodeHearingCommand(Command, Payload, Written) == ERuntimeStatus::Ready && SendWire(HearingStageId, HearingCommandSchema, Written);
	}
	[[nodiscard]] bool Send(const FRuntimeAttentionCommand& Command) noexcept
	{
		std::size_t Written = 0;
		return EncodeAttentionCommand(Command, Payload, Written) == ERuntimeStatus::Ready && SendWire(AttentionStageId, AttentionCommandSchema, Written);
	}
	[[nodiscard]] bool Send(const FRuntimeBeliefsCommand& Command) noexcept
	{
		std::size_t Written = 0;
		return EncodeBeliefsCommand(Command, Payload, Written) == ERuntimeStatus::Ready && SendWire(BeliefsStageId, BeliefsCommandSchema, Written);
	}
	[[nodiscard]] bool Send(const FRuntimeBlackboardCommand& Command) noexcept
	{
		std::size_t Written = 0;
		return EncodeBlackboardCommand(Command, Payload, Written) == ERuntimeStatus::Ready && SendWire(BlackboardStageId, BlackboardCommandSchema, Written);
	}
	[[nodiscard]] bool Send(const FRuntimeActionCommand& Command) noexcept
	{
		std::size_t Written = 0;
		return EncodeActionsCommand(Command, Payload, Written) == ERuntimeStatus::Ready && SendWire(ActionsStageId, ActionsCommandSchema, Written);
	}
	[[nodiscard]] bool Send(const FRuntimePlanningCommand& Command) noexcept
	{
		std::size_t Written = 0;
		return EncodePlanningCommand(Command, Payload, Written) == ERuntimeStatus::Ready && SendWire(PlanningStageId, PlanningCommandSchema, Written);
	}
	[[nodiscard]] bool Send(const FUtilityCommandView& Command) noexcept
	{
		FUtilityCommandSizes Sizes;
		return EncodeUtilityCommand(Command, Payload, Snapshot, Sizes) == ERuntimeStatus::Ready
			&& SendWire(UtilityStageId, static_cast<std::uint32_t>(EUtilityWireSchema::Command), Sizes.PayloadBytes, Sizes.SnapshotBytes,
				static_cast<std::uint32_t>(Command.Kind == EUtilityCommand::ReplaceTargets ? EUtilityWireSchema::Targets : EUtilityWireSchema::Profile));
	}
	[[nodiscard]] bool Send(const FSpatialQueryCommandView& Command) noexcept
	{
		FSpatialCommandSizes Sizes;
		return EncodeSpatialQueryCommand(Command, Payload, Snapshot, Sizes) == ERuntimeStatus::Ready
			&& SendWire(SpatialStageId, static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command), Sizes.PayloadBytes, Sizes.SnapshotBytes,
				static_cast<std::uint32_t>(Command.Kind == ESpatialQueryCommand::Submit ? ESpatialQueryWireSchema::Input : ESpatialQueryWireSchema::ProviderResult));
	}
	[[nodiscard]] bool Send(const FStimulusCommandView& Command) noexcept
	{
		std::size_t Written = 0, SnapshotBytes = 0;
		return EncodeStimulusCommand(Command, Payload, Snapshot, Written, SnapshotBytes) == ERuntimeStatus::Ready
			&& SendWire(StimulusStageId, StimulusCommandSchema, Written, SnapshotBytes);
	}
	[[nodiscard]] AITransport::ETransportStatus Receive() noexcept { return Replies.TryReceive(Reply); }
private:
	AITransport::FSnapshotStore Snapshots;
	std::array<std::byte, 4096> Payload{};
	std::array<std::byte, MaxSnapshotBytes> Snapshot{};
	std::uint64_t Sequence = 0, SnapshotRevision = 0;
};
// Bounded fake backend: one copied request is retained across Pump calls before completion.
class FDelayedSpatialProvider
{
public:
	[[nodiscard]] bool Prepare(FRuntimeInstance& Runtime, FRuntimeOwner Owner) noexcept
	{
		AITransport::FOwnedMessageProducer Producer;
		FSpatialProviderHandle Handle;
		const FProviderDescriptor Descriptor{100, EProviderMode::ExternalAsync,
			Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection) | Spatial::ToMask(Spatial::ESpatialProviderCapability::Reachability)
				| Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays),
			EProviderUnits::Metres, {ProviderSource, 1, 1},
			static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest), static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult), 1};
		return Port.Prepare(Runtime, Owner, ProviderSource)
			&& Lane.Prepare({2, 32768, 1024 * 1024}, {26, 99, 1}, {26, ProviderSource, 1}) == AITransport::ETransportStatus::Success
			&& Lane.OpenRoles(Producer, Consumer) == AITransport::ETransportStatus::Success
			&& Runtime.AttachSpatialQueryProvider(Owner, Descriptor, std::move(Producer), Handle).Status == ERuntimeStatus::Ready;
	}
	[[nodiscard]] bool Pump() noexcept
	{
		const auto ReplyStatus = Port.Receive();
		if (ReplyStatus != AITransport::ETransportStatus::Empty)
		{
			FSpatialQueryCommandReply Reply;
			if (ReplyStatus != AITransport::ETransportStatus::Success || Port.Reply.Completion.Outcome != AITransport::ERequestOutcome::Completed
				|| DecodeSpatialQueryReply(Port.Reply.GetPayload(), Reply) != ERuntimeStatus::Ready || Reply.Result.Status != ERuntimeStatus::Ready) { return false; }
		}
		if (!bPending)
		{
			const auto Status = Consumer.TryReceive(Pending);
			if (Status == AITransport::ETransportStatus::Empty) { return true; }
			if (Status != AITransport::ETransportStatus::Success) { return false; }
			bPending = true;
			return true;
		}
		FSpatialLargeProviderRequest Work;
		if (DecodeSpatialLargeProviderRequest(std::span{Pending.Payload}.first(Pending.PayloadBytes), Scratch, Work) != ERuntimeStatus::Ready) { return false; }
		std::size_t Written = 0;
		if (Work.Kind == ESpatialProviderWork::QueryNavigation)
		{
			if (Work.Destinations.size() > Paths.size()) { return false; }
			for (std::size_t Index = 0; Index < Work.Destinations.size(); ++Index)
			{
				const auto& Point = Work.Destinations[Index].Position;
				const double X = Point.X - Work.Origin.Position.X, Y = Point.Y - Work.Origin.Position.Y, Z = Point.Z - Work.Origin.Position.Z;
				const double Distance = std::sqrt(X * X + Y * Y + Z * Z);
				Paths[Index] = {Distance, true, Distance, 0, Spatial::ESpatialExposureCoverage::StaticFallback};
			}
			if (EncodeSpatialNavigationResults(std::span{Paths}.first(Work.Destinations.size()), Body, Written) != ERuntimeStatus::Ready) { return false; }
		}
		else if (!Work.Rays.empty())
		{
			if (Work.Rays.size() > Hits.size()) { return false; }
			for (std::size_t Index = 0; Index < Work.Rays.size(); ++Index) { Hits[Index] = {}; Hits[Index].Position = Work.Rays[Index].End; }
			if (EncodeSpatialQueryRayResults(std::span{Hits}.first(Work.Rays.size()), Body, Written) != ERuntimeStatus::Ready) { return false; }
		}
		else if (EncodeSpatialProjectionResult({Work.Origin.Position, 1}, Body, Written) != ERuntimeStatus::Ready) { return false; }
		FSpatialQueryCommandView Command;
		Command.Kind = ESpatialQueryCommand::ProviderResult; Command.ProviderKey = Work.Key;
		Command.Capability = Work.Capability; Command.ProviderSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult);
		Command.Revision = Work.Revision; Command.Result = std::span{Body}.first(Written);
		bPending = false;
		return Port.Send(Command);
	}
private:
	FValuePort Port;
	AITransport::FOwnedMessageLane Lane;
	AITransport::FOwnedMessageConsumer Consumer;
	AITransport::FOwnedMessage Pending;
	bool bPending = false;
	FSpatialLargeProviderScratch Scratch;
	std::array<Spatial::FSpatialPathResult, SpatialQueryMaxDestinations> Paths{};
	std::array<Spatial::FSpatialRayHit, SpatialQueryMaxDispatchRays> Hits{};
	std::array<std::byte, 8192> Body{};
};
class FScenario
{
public:
	[[nodiscard]] bool Prepare(EVariant Variant, RuntimeSupport::TShared<FRuntimeInstance>& OutRuntime, FRuntimeOwner& OutOwner) noexcept;
	[[nodiscard]] bool PrepareReplay(const FArchive& Archive, RuntimeSupport::TShared<FRuntimeInstance>& OutRuntime, FRuntimeOwner& OutOwner) noexcept;
	[[nodiscard]] bool Pump() noexcept;
	[[nodiscard]] bool IsComplete() const noexcept { return State == EClientState::Complete && !bFailed && Summary.IsExpected(); }
	[[nodiscard]] bool Failed() const noexcept { return bFailed; }
	[[nodiscard]] const FSemanticSummary& SemanticSummary() const noexcept { return Summary; }
	template<typename TReader> [[nodiscard]] bool CaptureStopped(TReader& Reader, FArchive& Archive) noexcept
	{
		return Recorder && Archive.CaptureStopped(Reader) && Recorder->CopyTo(Archive.Publications, Archive.PublicationBytes);
	}
	template<typename TReader> [[nodiscard]] bool PublishNeverVisible(TReader& Reader) noexcept
	{
		FHfsmProgramPublisher Publisher; FRuntimeHfsmProgramKey Key;
		return Programs[3] && Reader.AcquireHfsmProgramPublisher(Publisher) == ERuntimeStatus::Ready
			&& Publisher.TryPublish(Programs[3], Key) == EHfsmProgramPublicationStatus::Ready && Key == Programs[3]->GetKey();
	}
private:
	enum class EClientState : std::uint8_t
	{
		Clock, Listener, Audience, UtilityRegister, BoardSubject, Sound, ListenerRefresh, Knowledge,
		UtilityFacts, Selection, ActionSubject, BindMachine, StartMachine, Intentions, CompleteAction, Acknowledge,
		SpatialSubmit, SpatialRead, SpatialPin, SpatialChunk, SpatialRelease, FactWrite, FactRead,
		PlanningSubject, Goal, Plan, ReadPlan, Complete
	};
	[[nodiscard]] bool PrepareData(EVariant Variant, FRuntimeConfig& Config) noexcept;
	[[nodiscard]] bool InstallRecorder(FRuntimeInstance& Runtime, const FRuntimeConfig& Config) noexcept;
	[[nodiscard]] bool SendCurrent() noexcept;
	[[nodiscard]] bool AcceptReply() noexcept;
	FValuePort Client;
	FDelayedSpatialProvider Provider;
	RuntimeSupport::TShared<FPublicationRecorder> Recorder;
	Utility::FUtilityRuntimeProfileLease UtilityProfile;
	ConditionVM::FConditionBundleLease Conditions;
	std::array<FRuntimeHfsmProgramLease, 4> Programs;
	std::array<FRuntimePlanningProgramLease, 2> PlanningPrograms;
	Spatial::FSpatialExposureLease Exposure;
	Spatial::FSpatialNavLease SpatialSource;
	Beliefs::FBeliefNavigationLease Navigation;
	FRuntimeFoliageSceneLease Scene;
	FSpatialExposureKey ExposureKey;
	FSemanticSummary Summary;
	EClientState State = EClientState::Clock;
	bool bFailed = false, bWaiting = false;
	std::uint32_t Pipeline = 0;
	std::uint64_t LastTick = 0, ListenerRevision = 1, UtilityIncarnation = 0, QueryIncarnation = 0, Pin = 0, Cursor = 0;
	FHearingListenerKey Listener;
	FRuntimeAudienceKey Audience;
	FAgentLogicalKey Subject, ActionSubject;
	FRuntimeBoardKey Board;
	FRuntimeMachineKey Machine;
	FRuntimeActionInvocationKey Invocation;
	FRuntimePlanningGoalKey Goal;
	FRuntimePlanningPlanKey Plan;
	FSpatialQueryArtifactScratch ArtifactScratch;
	std::array<FRuntimeBoardFieldValue, BlackboardMaxFields> BoardFields{};
	std::array<FRuntimeActionIntention, 8> Intentions{};
	std::array<FRuntimeReservationObservation, 8> Reservations{};
};
inline bool FScenario::PrepareData(EVariant Variant, FRuntimeConfig& Config) noexcept
{
	Config.MaxAgents = 4; Config.MaxStages = 11; Config.MaxStageDependencies = 32; Config.StageBudget = 1;
	Config.MaxStageOutputBytes = 262144; Config.MaxReservedBytes = 1024ULL * 1024 * 1024;
	Config.Admission.MaxStreams = 2; Config.Admission.MaxPendingPerStream = Config.Admission.IntakePerStream = Config.Admission.StageAdmissionsPerStream = 8;
	Config.Admission.TraceRecordsPerStream = 128; Config.Admission.MaxReplayRecords = MaxArchiveRecords;
	Config.Admission.MaxSnapshotBytes = MaxSnapshotBytes; Config.Admission.MaxSnapshotClonesPerRequest = 0;
	Config.Utility.bEnabled = true; Config.Utility.Catalog.MaxRevisions = 4; Config.Utility.Catalog.MaxRetainedProfileBytes = 1024 * 1024;
	Config.Stimulus.bEnabled = true; Config.Stimulus.CategoryCount = 1;
	Config.Stimulus.Categories[0] = {7, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
	Config.Stimulus.RecentInputs = 128; Config.Stimulus.RecentPayloadBytes = 4096;
	Config.Hearing.bEnabled = true; Config.Hearing.CategoryCount = 1;
	Config.Hearing.Categories[0] = {2, Hearing::EHearingBand::Low, 1000, 0, 0}; Config.Hearing.PathPolicy = EHearingPathPolicy::Flat;
	Config.Hearing.MaxSampleAgeTicks = 700;
	Config.Attention.bEnabled = true; Config.Beliefs.bEnabled = true;
	const std::array<Attention::FAttentionCategory, 1> Categories{{{2}}};
	Attention::FAttentionProfile AttentionProfile; AttentionProfile.Categories = Categories;
	AttentionProfile.ReflexLatency = {10000, 10000}; AttentionProfile.CognitiveLatency = {40000, 40000};
	if (Attention::FAttention::PrepareProfile(AttentionProfile, Config.Attention.Profile) != Attention::EAttentionStatus::Ok) { return false; }
	Config.Blackboard.bEnabled = true; Config.Blackboard.MaxFields = 2; Config.Blackboard.MaxBoards = 4; Config.Blackboard.MaxBoardsPerSource = 2;
	Config.ConditionBundles.bEnabled = true; Config.HfsmPrograms.bEnabled = true;
	Config.Actions.bHfsmEnabled = true; Config.Actions.MaxBindingsPerMachine = 1; Config.Actions.MaxMachines = Config.Actions.MaxMachinesPerSource = 4;
	Config.Actions.MaxInvocations = Config.Actions.MaxInvocationsPerSource = 8; Config.Actions.BeginJournalPerPeer = 8;
	Config.Planning.bGoapEnabled = Config.Planning.bHtnEnabled = true; Config.PlanningPrograms.bEnabled = true;
	Config.Planning.MaxGoals = Config.Planning.MaxGoalsPerSource = Config.Planning.MaxPendingJobs = 4;
	Config.Spatial.bEnabled = true; Config.Spatial.MaxTiles = 2; Config.Spatial.CoverPublicationSlots = 2; Config.Spatial.TerrainPublicationSlots = 2;
	Config.Spatial.MaxTerrainCells = 4; Config.Spatial.MaxProviderLinks = 1; Config.Spatial.LogicalCreditsPerLink = 2;
	Config.Spatial.Providers.MaxBindings = 1; Config.Spatial.Providers.MaxTicketsPerBinding = 2;
	Config.Spatial.Providers.MaxRetainedDataBytes = 65536; Config.Spatial.Sources.MaxRevisions = 4; Config.Spatial.Sources.MaxRetainedBytes = 1024 * 1024;
	Config.Spatial.Queries.bEnabled = true; Config.Spatial.Queries.MaxQueries = Config.Spatial.Queries.MaxQueriesPerSource = 2;
	Config.Spatial.Queries.DiagnosticsSlots = 2; Config.Spatial.Queries.Exposures.MaxPublications = 4;
	Config.Spatial.Queries.Exposures.MaxRetainedBytes = 1024 * 1024; Config.Spatial.Queries.MaxRetainedPortBytes = 1024 * 1024;
	Config.Spatial.Queries.DispatchTraceBytes = 1024 * 1024;
	if (Variant == EVariant::AllEnabled)
	{
		Config.Vision.bEnabled = true; Config.Foliage.bEnabled = true; Config.BeliefNavigation.bEnabled = true;
		Config.Actions.bReservationsEnabled = true;
		if (FRuntimeReservationResources::Prepare({}, {}, Config.Actions.Resources) != ERuntimeReservationResourceStatus::Ready) { return false; }
	}
	Utility::FUtilityProfileSettings Settings;
	Settings.Id = 26; Settings.FallbackOptionId = 99; Settings.LayoutAbi = 1; Settings.LayoutHash = 0x2601;
	const std::array<Utility::FUtilityProfileFact, 1> Facts{{{.Id = 1, .Type = Utility::EUtilityFactType::Bool,
		.Unit = Utility::EUtilityFactUnit::Unitless, .bHasDefault = true}}};
	const std::array<Utility::FUtilityProfileBucket, 2> Buckets{{{1, 2, 0}, {2, 1, 0}}};
	std::array<Utility::FUtilityProfileOption, 2> Options{};
	Options[0].Id = ExpectedOption; Options[0].BucketId = 1; Options[0].HfsmStateId = 1;
	Options[0].Gate = Utility::EUtilityGateMode::All; Options[0].ClauseCount = 1; Options[0].Clauses[0] = {1, Utility::EUtilityGateComparison::Equal, 1};
	Options[1].Id = 99; Options[1].BucketId = 2; Options[1].HfsmStateId = 2;
	if (Utility::FUtilityRuntimeProfile::Cook({Settings, Facts, Buckets, Options}, UtilityProfile)) { return false; }
	const std::array<Blackboard::FBlackboardKeyDefinition, 2> Fields{{{"SpatialReady", Blackboard::EBlackboardValueType::Bool, false, 1}, {"GoalDone", Blackboard::EBlackboardValueType::Bool, false, 1}}};
	if (ConditionVM::FConditionBundle::Prepare({{26, 1}, Fields, {}, {}}, {}, Conditions).Status != ConditionVM::EConditionBundleStatus::Ready) { return false; }
	const std::array<HFSM::FHfsmState, 1> States{{{HFSM::FHfsmLimits::InvalidId, HFSM::FHfsmLimits::InvalidId, 0, 1}}};
	const std::array<HFSM::FHfsmTaskBinding, 1> Bindings{{{0}}};
	for (std::size_t Index = 0; Index < Programs.size(); ++Index)
	{
		const std::array<FRuntimeHfsmTaskInput, 1> Tasks{{{ERuntimeHfsmTask::ExternalAction, ExpectedActions[(std::min)(Index, std::size_t{2})], 0, {}}}};
		if (FRuntimeHfsmProgram::Prepare({{26, Index + 1}, States, Bindings, {}, Tasks, {}, {}}, {}, Programs[Index]).Status != ERuntimeHfsmProgramStatus::Ready) { return false; }
	}
	const auto* Field = Conditions->GetAgentLayout().FindKey("SpatialReady");
	if (!Field) { return false; }
	const auto* GoalField = Conditions->GetAgentLayout().FindKey("GoalDone");
	if (!GoalField) { return false; }
	const std::array<FRuntimePlanningFactBinding, 2> FactBindings{{{EPlanningBoardRole::Agent, Field->Id, PlanningNoValidityField, 0, Conditions->GetAgentLayout().GetHash()},
		{EPlanningBoardRole::Agent, GoalField->Id, PlanningNoValidityField, 1, Conditions->GetAgentLayout().GetHash()}}};
	std::array<GOAP::FGoapAction, 1> GoapActions{};
	GoapActions[0].Id = ExpectedGoapAction; GoapActions[0].Precondition.RequiredTrue = 1; GoapActions[0].Effect.SetMask = 2;
	FRuntimePlanningProgramInput Input;
	Input.Key = {26, 1}; Input.AllowedFacts = 3; Input.GoapActions = GoapActions; Input.FactBindings = FactBindings; Input.Conditions = Conditions;
	if (FRuntimePlanningProgram::Prepare(Input, {}, PlanningPrograms[0]).Status != EPlanningProgramStatus::Ready) { return false; }
	std::array<HTN::FHtnPrimitive, 1> Primitives{};
	Primitives[0].Condition.RequiredTrue = 1; Primitives[0].OperatorId = ExpectedHtnOperator; Primitives[0].Effects.SetMask = 2;
	Input = {}; Input.Key = {26, 2}; Input.Kind = EPlanningProgramKind::Htn; Input.AllowedFacts = 3;
	Input.Htn = {3, Primitives, {}, {}, {}}; Input.FactBindings = FactBindings; Input.Conditions = Conditions;
	if (FRuntimePlanningProgram::Prepare(Input, {}, PlanningPrograms[1]).Status != EPlanningProgramStatus::Ready) { return false; }
	const Spatial::FSpatialRevision Revision{{1, 1}, 1, 1, 1};
	const std::array<Spatial::FSpatialBoundary, 1> Boundaries{{{1, 1, {-1, -1, 0}, {1, -1, 0}, Spatial::ESpatialBoundaryKind::Unknown}}};
	if (Spatial::FSpatialNavSnapshot::Create(Revision, Boundaries, SpatialSource) != Spatial::ESpatialStatus::Ready) { return false; }
	if (Variant == EVariant::AllEnabled)
	{
		std::array<Beliefs::FBeliefNavigationCell, 1> Cells{};
		Cells[0].State = Beliefs::EBeliefNavigationCellState::Walkable;
		if (Beliefs::FBeliefNavigationSnapshot::Prepare({{26, 1}, 1, 1, 0, 0, 1.5, Cells}, {}, Navigation) != Beliefs::EBeliefStatus::Ok) { return false; }
		Foliage::FFoliageCookedData Geometry;
		Foliage::FFoliageCookedBytes Cooked;
		if (!Geometry.Profiles.TryResize(1) || !Geometry.Placements.TryResize(1) || !Geometry.Tiles.TryResize(1)) { return false; }
		Geometry.Profiles[0].Key = 1; Geometry.Profiles[0].SourceHash = 17; Geometry.Profiles[0].SamplingVersion = 1;
		Geometry.Profiles[0].RadiiMetres = {1, 1, 1}; Geometry.Profiles[0].SigmaLow = Geometry.Profiles[0].SigmaHigh = 1;
		Geometry.Placements[0].Key = 2; Geometry.Placements[0].ProfileKey = 1; Geometry.Placements[0].CentreMetres = {2, 2, 2};
		Geometry.Tiles[0] = {0, 0, true, {}};
		if (Foliage::FFoliageCook::Encode(Geometry, {}, Cooked) != Foliage::EFoliageBuildStatus::Ready) { return false; }
		FRuntimeFoliageSceneView SceneView; SceneView.Key = {26, 1}; SceneView.CookedGeometry = Cooked;
		if (PrepareFoliageScene(SceneView, {}, Scene) != EFoliageSceneStatus::Ready) { return false; }
	}
	const std::array<Spatial::FSpatialExposureCell, 1> Cells{{{0, true}}};
	return Spatial::FSpatialExposureRaster::Build(Revision, {-8, -8, 32, 1, 1}, Cells, Exposure) == Spatial::ESpatialStatus::Ready;
}
inline bool FScenario::InstallRecorder(FRuntimeInstance& Runtime, const FRuntimeConfig& Config) noexcept
{
	Recorder = RuntimeSupport::TryMakeShared<FPublicationRecorder>();
	if (!Recorder || !Recorder->Prepare(Config)) { return false; }
	const FStageRegistration Registration{{ObserverStage, 0, 1, 1, 0, EStageWorkClass::Normal}, Recorder};
	std::array<FStageEdge, 10> Edges{}; std::size_t Count = 0;
	for (const auto Stage : Recorder->StageIds()) { Edges[Count++] = {Stage, ObserverStage, EStageVisibility::SameTick}; }
	return Runtime.Prepare(Config, std::span{&Registration, 1}, std::span{Edges}.first(Count)) == ERuntimeStatus::Ready;
}
inline bool FScenario::Prepare(EVariant Variant, RuntimeSupport::TShared<FRuntimeInstance>& OutRuntime, FRuntimeOwner& OutOwner) noexcept
{
	FRuntimeConfig Config;
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeOwner Owner;
	if (!Candidate || !PrepareData(Variant, Config) || !InstallRecorder(*Candidate, Config)
		|| Candidate->Start(Owner) != ERuntimeStatus::Ready || Candidate->Pause(Owner) != ERuntimeStatus::Ready
		|| !Client.Prepare(*Candidate, Owner, ClientSource) || !Provider.Prepare(*Candidate, Owner)
		|| Candidate->BeginRuntimeRecording(Owner) != ERuntimeStatus::Ready) { return false; }
	FUtilityRevisionPublisher UtilityPublisher; FUtilityRevisionKey UtilityKey;
	FConditionBundlePublisher ConditionPublisher; ConditionVM::FConditionBundleKey ConditionKey;
	FHfsmProgramPublisher ActionPublisher; FRuntimeHfsmProgramKey ActionKey;
	FPlanningProgramPublisher PlanningPublisher; FRuntimePlanningProgramKey PlanningKey;
	FSpatialExposurePublisher ExposurePublisher; FSpatialExposureKey Alias;
	if (Candidate->AcquireUtilityPublisher(Owner, UtilityPublisher) != ERuntimeStatus::Ready
		|| UtilityPublisher.TryPublish(UtilityProfile, UtilityKey) != EUtilityPublicationStatus::Ready
		|| Candidate->AcquireConditionBundlePublisher(Owner, ConditionPublisher) != ERuntimeStatus::Ready
		|| ConditionPublisher.TryPublish(Conditions, ConditionKey) != EConditionBundlePublicationStatus::Ready
		|| Candidate->AcquireHfsmProgramPublisher(Owner, ActionPublisher) != ERuntimeStatus::Ready
		|| Candidate->AcquirePlanningProgramPublisher(Owner, PlanningPublisher) != ERuntimeStatus::Ready
		|| Candidate->AcquireSpatialExposurePublisher(Owner, ExposurePublisher) != ERuntimeStatus::Ready
		|| ExposurePublisher.TryPublish(1, Exposure, ExposureKey) != ESpatialExposurePublicationStatus::Ready
		|| ExposurePublisher.TryPublish(2, Exposure, Alias) != ESpatialExposurePublicationStatus::Ready) { return false; }
	FSpatialSourcePublisher SourcePublisher; FSpatialSourceKey SourceKey;
	if (Candidate->AcquireSpatialSourcePublisher(Owner, SourcePublisher) != ERuntimeStatus::Ready
		|| SourcePublisher.TryPublish(SpatialSource, SourceKey) != ESpatialSourcePublicationStatus::Ready) { return false; }
	if (Variant == EVariant::AllEnabled)
	{
		FRuntimeFoliagePublisher FoliagePublisher; FRuntimeFoliageKey SceneKey;
		FBeliefNavigationPublisher NavigationPublisher; Beliefs::FBeliefNavigationKey NavigationKey;
		if (Candidate->AcquireFoliagePublisher(Owner, FoliagePublisher) != ERuntimeStatus::Ready
			|| FoliagePublisher.TryPublish(Scene, SceneKey) != EFoliageSceneStatus::Ready
			|| Candidate->AcquireBeliefNavigationPublisher(Owner, NavigationPublisher) != ERuntimeStatus::Ready
			|| NavigationPublisher.TryPublish(Navigation, NavigationKey) != EBeliefNavigationPublicationStatus::Ready) { return false; }
	}
	for (std::size_t Index = 0; Index < 3; ++Index)
	{ if (ActionPublisher.TryPublish(Programs[Index], ActionKey) != EHfsmProgramPublicationStatus::Ready) { return false; } }
	for (const auto& Program : PlanningPrograms)
	{ if (PlanningPublisher.TryPublish(Program, PlanningKey) != EPlanningProgramPublicationStatus::Ready) { return false; } }
	OutRuntime = std::move(Candidate); OutOwner = Owner;
	return true;
}
inline bool FScenario::PrepareReplay(const FArchive& Archive, RuntimeSupport::TShared<FRuntimeInstance>& OutRuntime, FRuntimeOwner& OutOwner) noexcept
{
	auto Candidate = RuntimeSupport::TryMakeShared<FRuntimeInstance>(); FRuntimeOwner Owner;
	if (!Candidate || !InstallRecorder(*Candidate, Archive.Setup.Config) || Candidate->Start(Owner) != ERuntimeStatus::Ready
		|| Candidate->Pause(Owner) != ERuntimeStatus::Ready || Candidate->PrepareRuntimeReplay(Owner, Archive.Setup, Archive.Inputs()) != ERuntimeStatus::Ready) { return false; }
	OutRuntime = std::move(Candidate); OutOwner = Owner;
	return true;
}
inline bool FScenario::SendCurrent() noexcept
{
	switch (State)
	{
	case EClientState::Clock:
	{
		FHearingCommandView Command; Command.Kind = EHearingCommand::ReadCounters;
		return Client.Send(Command);
	}
	case EClientState::Listener:
	case EClientState::ListenerRefresh:
	{
		FHearingCommandView Command;
		Command.Kind = State == EClientState::Listener ? EHearingCommand::RegisterListener : EHearingCommand::UpdateListener;
		Command.ListenerId = 7; Command.ListenerIncarnation = Listener.Incarnation;
		Command.Sample.Tick = LastTick; Command.Sample.Revision = ListenerRevision++;
		Command.Sample.Reception.SampleTimeUs = LastTick * 1000000 / 70;
		Command.Sample.Reception.EnvironmentDb = -100; Command.Sample.Reception.ThresholdDb = 0;
		return Client.Send(Command);
	}
	case EClientState::Audience:
	{
		FRuntimeAttentionCommand Command; Command.Kind = ERuntimeAttentionCommand::RegisterAudience;
		Command.Audience.Id = 1; Command.HearingListener = Listener; Command.Sample.Tick = LastTick;
		return Client.Send(Command);
	}
	case EClientState::UtilityRegister:
	case EClientState::UtilityFacts:
	case EClientState::Selection:
	{
		FUtilityCommandView Command; Command.LogicalId = 1; Command.Incarnation = UtilityIncarnation;
		const std::array<Utility::FUtilityFactSample, 1> Facts{{{1, Utility::EUtilityFactType::Bool, Utility::EUtilityFactSource::OwnBody, 1}}};
		if (State == EClientState::UtilityRegister)
		{
			Command.Kind = EUtilityCommand::Register; Command.Revision = {26, UtilityProfile->GetCooked().GetRevision()};
			Command.ProfileBytes = UtilityProfile->GetCooked().GetBytes();
		}
		else if (State == EClientState::UtilityFacts) { Command.Kind = EUtilityCommand::SetFacts; Command.Facts = Facts; }
		else { Command.Kind = EUtilityCommand::ReadObservation; }
		return Client.Send(Command);
	}
	case EClientState::BoardSubject:
	case EClientState::FactWrite:
	case EClientState::FactRead:
	{
		FRuntimeBlackboardCommand Command; Command.Subject = Subject; Command.Board = Board; Command.Bundle = Conditions->GetKey();
		const std::array<FRuntimeBoardWriterBinding, 1> Writers{{{1, EBlackboardWriterBinding::ExternalPeer, Client.Source, 0}}};
		const std::array<FRuntimeBoardFieldValue, 1> Writes{{{Conditions->GetAgentLayout().FindKey("SpatialReady")->Id, {Blackboard::EBlackboardValueType::Bool, 1}}}};
		if (State == EClientState::BoardSubject)
		{
			Command.Kind = ERuntimeBlackboardCommand::RegisterSubject; Command.Subject.Id = 2;
			Command.Board.Id = 1; Command.Writers = Writers;
		}
		else if (State == EClientState::FactWrite) { Command.Kind = ERuntimeBlackboardCommand::WriteBatch; Command.Writes = Writes; }
		else { Command.Kind = ERuntimeBlackboardCommand::ReadBoard; }
		return Client.Send(Command);
	}
	case EClientState::Sound:
	{
		FStimulusCommandView Command; Command.Kind = EStimulusCommand::Emit;
		std::array<std::byte, HearingAcousticPayloadBytes> Acoustic{}; std::size_t Written = 0;
		if (EncodeHearingAcousticPayload({2, 120}, Acoustic, Written) != ERuntimeStatus::Ready) { return false; }
		Command.Event.Emitter = 5; Command.Event.Generation = Command.Event.Sequence = 1;
		Command.Event.EmissionTick = LastTick; Command.Event.Category = 7; Command.Event.Strength = 1;
		Command.Event.Position = {1, 0, 0}; Command.Event.Payload = std::span{Acoustic}.first(Written);
		return Client.Send(Command);
	}
	case EClientState::Knowledge:
	{
		FRuntimeBeliefsCommand Command; Command.Kind = ERuntimeBeliefsCommand::ReadAudience; Command.Audience = Audience;
		return Client.Send(Command);
	}
	case EClientState::ActionSubject:
	case EClientState::BindMachine:
	case EClientState::StartMachine:
	case EClientState::Intentions:
	case EClientState::CompleteAction:
	case EClientState::Acknowledge:
	{
		FRuntimeActionCommand Command; Command.Subject = ActionSubject; Command.Machine = Machine;
		if (State == EClientState::ActionSubject) { Command.Kind = ERuntimeActionCommand::RegisterSubject; Command.Subject.Id = 3; }
		else if (State == EClientState::BindMachine)
		{
			Command.Kind = Pipeline == 0 ? ERuntimeActionCommand::BindMachine : ERuntimeActionCommand::ReplaceMachine;
			Command.Machine.Subject = ActionSubject; Command.Program = Programs[Pipeline]->GetKey(); Command.ActionPeer = Client.Source;
		}
		else if (State == EClientState::StartMachine) { Command.Kind = ERuntimeActionCommand::StartMachine; }
		else if (State == EClientState::Intentions) { Command.Kind = ERuntimeActionCommand::ReadIntentionsAfter; Command.Cursor = Cursor; }
		else if (State == EClientState::CompleteAction) { Command.Kind = ERuntimeActionCommand::CompleteAction; Command.Invocation = Invocation; }
		else { Command.Kind = ERuntimeActionCommand::ReleaseIntentionsThrough; Command.Cursor = Cursor; }
		return Client.Send(Command);
	}
	case EClientState::SpatialSubmit:
	case EClientState::SpatialRead:
	case EClientState::SpatialPin:
	case EClientState::SpatialChunk:
	case EClientState::SpatialRelease:
	{
		FSpatialQueryCommandView Command; Command.Incarnation = QueryIncarnation; Command.Pin = Pin;
		if (State == EClientState::SpatialSubmit)
		{
			Command.Kind = ESpatialQueryCommand::Submit; Command.Query.Source = ESpatialQueryInputSource::NavigationFallback;
			Command.Query.Revision = Exposure->GetSource(); Command.Query.Exposure = ExposureKey;
			Command.Query.Definition.Id = 7; Command.Query.Definition.bAllowsNavFallback = true;
			Command.Query.Definition.Radius = 1; Command.Query.Definition.MinCoverage = 0;
			Command.Query.Definition.ResultLimit = 1; Command.Query.Definition.RayLimit = 1024;
			Command.Query.Origin = {{0, 0, 0}, 1}; Command.Query.Target = {0, 3, 0};
			Command.Query.Sequence = 1; Command.Query.Providers = {100, 100, 100};
		}
		else if (State == EClientState::SpatialRead) { Command.Kind = ESpatialQueryCommand::Read; }
		else if (State == EClientState::SpatialPin) { Command.Kind = ESpatialQueryCommand::PinResult; }
		else if (State == EClientState::SpatialChunk) { Command.Kind = ESpatialQueryCommand::ReadChunk; Command.Length = SpatialQueryMaxChunkBytes; }
		else { Command.Kind = ESpatialQueryCommand::ReleasePin; }
		return Client.Send(Command);
	}
	case EClientState::PlanningSubject:
	case EClientState::Goal:
	case EClientState::Plan:
	case EClientState::ReadPlan:
	{
		FRuntimePlanningCommand Command; Command.Subject = Subject; Command.Goal = Goal;
		if (State == EClientState::PlanningSubject) { Command.Kind = ERuntimePlanningCommand::RegisterSubject; }
		else if (State == EClientState::Goal)
		{
			Command.Kind = ERuntimePlanningCommand::SetGoal; Command.Goal = {Subject, Pipeline, 0};
			Command.Program = PlanningPrograms[Pipeline - 1]->GetKey(); Command.AgentBoard = Board;
			if (Pipeline == 1) { Command.GoapGoal.RequiredTrue = 2; }
			else { Command.HtnRoot = {HTN::EHtnTaskKind::Primitive, 0}; }
		}
		else if (State == EClientState::Plan) { Command.Kind = ERuntimePlanningCommand::Plan; }
		else { Command.Kind = ERuntimePlanningCommand::ReadPlan; Command.Plan = Plan; }
		return Client.Send(Command);
	}
	case EClientState::Complete: return true;
	}
	return false;
}
inline bool FScenario::AcceptReply() noexcept
{
	if (Client.Reply.Completion.Outcome != AITransport::ERequestOutcome::Completed) { return false; }
	const auto Bytes = Client.Reply.GetPayload();
	switch (State)
	{
	case EClientState::Clock:
	{
		FHearingCommandReply Reply;
		if (DecodeHearingReply(Bytes, Reply) != ERuntimeStatus::Ready || Reply.Disposition != EHearingDisposition::Ready) { return false; }
		LastTick = Reply.Tick; State = EClientState::Listener; return true;
	}
	case EClientState::Listener:
	case EClientState::ListenerRefresh:
	{
		FHearingCommandReply Reply;
		if (DecodeHearingReply(Bytes, Reply) != ERuntimeStatus::Ready || Reply.Disposition != EHearingDisposition::Ready) { return false; }
		LastTick = Reply.Tick; Listener = Reply.Listener;
		State = State == EClientState::Listener ? EClientState::Audience : EClientState::Knowledge; return true;
	}
	case EClientState::Audience:
	{
		FRuntimeAttentionReply Reply;
		if (DecodeAttentionReply(Bytes, Reply) != ERuntimeStatus::Ready || Reply.Disposition != ECognitionDisposition::Ready) { return false; }
		LastTick = Reply.Tick; Audience = Reply.Audience; State = EClientState::UtilityRegister; return true;
	}
	case EClientState::UtilityRegister:
	case EClientState::UtilityFacts:
	case EClientState::Selection:
	{
		FUtilityCommandReply Reply;
		if (DecodeUtilityReply(Bytes, Reply) != ERuntimeStatus::Ready || Reply.Status != ERuntimeStatus::Ready) { return false; }
		LastTick = Reply.Tick;
		if (State == EClientState::UtilityRegister) { UtilityIncarnation = Reply.Decision.Key.Incarnation; State = EClientState::BoardSubject; }
		else if (State == EClientState::UtilityFacts) { State = EClientState::Selection; }
		else if (Reply.Decision.Observation.Choice.Identity.Option == ExpectedOption)
		{ Summary.SelectedOption = ExpectedOption; State = EClientState::ActionSubject; }
		return true;
	}
	case EClientState::BoardSubject:
	case EClientState::FactWrite:
	case EClientState::FactRead:
	{
		FRuntimeBlackboardReply Reply;
		if (DecodeBlackboardReply(Bytes, BoardFields, Reply) != ERuntimeStatus::Ready || Reply.Disposition != EBlackboardDisposition::Ready) { return false; }
		LastTick = Reply.Tick;
		if (State == EClientState::BoardSubject) { Subject = Reply.Subject; Board = Reply.Board; State = EClientState::Sound; }
		else if (State == EClientState::FactWrite) { State = EClientState::FactRead; }
		else
		{
			const auto FieldId = Conditions->GetAgentLayout().FindKey("SpatialReady")->Id;
			const auto Field = std::find_if(Reply.Values.begin(), Reply.Values.end(), [FieldId](const auto& Value) { return Value.Field == FieldId; });
			if (Field == Reply.Values.end() || Field->Value.Type != Blackboard::EBlackboardValueType::Bool || Field->Value.Bits != 1
				|| Reply.Revision.CommitTick > Reply.Tick) { return false; }
			State = EClientState::PlanningSubject;
		}
		return true;
	}
	case EClientState::Sound:
	{
		FStimulusCommandReply Reply;
		if (DecodeStimulusReply(Bytes, Reply) != ERuntimeStatus::Ready || Reply.Disposition != EStimulusDisposition::Selected) { return false; }
		LastTick = Reply.Tick; State = EClientState::ListenerRefresh; return true;
	}
	case EClientState::Knowledge:
	{
		FRuntimeBeliefsReply Reply;
		if (DecodeBeliefsReply(Bytes, Reply) != ERuntimeStatus::Ready || Reply.Disposition != ECognitionDisposition::Ready) { return false; }
		LastTick = Reply.Tick; Summary.BeliefTrackHighWater = Reply.State.Counters.TrackHighWater;
		if (Summary.BeliefTrackHighWater != 0) { State = EClientState::UtilityFacts; }
		return true;
	}
	case EClientState::ActionSubject:
	case EClientState::BindMachine:
	case EClientState::StartMachine:
	case EClientState::Intentions:
	case EClientState::CompleteAction:
	case EClientState::Acknowledge:
	{
		FRuntimeActionReply Reply;
		if (DecodeActionsReply(Bytes, {Intentions, Reservations}, Reply) != ERuntimeStatus::Ready
			|| (Reply.Disposition != EActionDisposition::Ready && Reply.Disposition != EActionDisposition::AlreadyOwned)) { return false; }
		LastTick = Reply.Tick;
		if (State == EClientState::ActionSubject) { ActionSubject = Reply.Subject; State = EClientState::BindMachine; }
		else if (State == EClientState::BindMachine) { Machine = Reply.Machine.Key; State = EClientState::StartMachine; }
		else if (State == EClientState::StartMachine) { State = EClientState::Intentions; }
		else if (State == EClientState::Intentions)
		{
			if (Reply.Intentions.empty()) { return true; }
			if (Reply.Intentions.size() != 1 || Reply.Intentions[0].Kind != ERuntimeActionIntentionKind::Begin
				|| Reply.Intentions[0].Action != ExpectedActions[Pipeline] || Reply.Intentions[0].Invocation.Machine != Machine) { return false; }
			const auto& Intention = Reply.Intentions[0]; Invocation = Intention.Invocation; Cursor = Intention.Sequence;
			Summary.BegunActions[Summary.BeginCount++] = Intention.Action; State = EClientState::CompleteAction;
		}
		else if (State == EClientState::CompleteAction) { State = EClientState::Acknowledge; }
		else
		{
			++Summary.AcknowledgedIntentions;
			if (Pipeline == 0) { State = EClientState::SpatialSubmit; }
			else if (Pipeline == 1) { Pipeline = 2; State = EClientState::Goal; }
			else { State = EClientState::Complete; }
		}
		return true;
	}
	case EClientState::SpatialSubmit:
	case EClientState::SpatialRead:
	case EClientState::SpatialPin:
	case EClientState::SpatialChunk:
	case EClientState::SpatialRelease:
	{
		FSpatialQueryCommandReply Reply;
		if (DecodeSpatialQueryReply(Bytes, Reply) != ERuntimeStatus::Ready
			|| Reply.Result.Status != ERuntimeStatus::Ready) { return false; }
		LastTick = Reply.Tick;
		if (State == EClientState::SpatialSubmit) { QueryIncarnation = Reply.Query.Incarnation; State = EClientState::SpatialRead; }
		else if (State == EClientState::SpatialRead)
		{
			if (Reply.Query.Status == Spatial::ESpatialStatus::Ready) { State = EClientState::SpatialPin; }
			else if (Reply.Query.Status != Spatial::ESpatialStatus::Pending) { return false; }
		}
		else if (State == EClientState::SpatialPin) { Pin = Reply.Pin.Generation; State = EClientState::SpatialChunk; }
		else if (State == EClientState::SpatialChunk)
		{
			FSpatialQueryArtifactView Artifact;
			if (Reply.Chunk.size() != Reply.TotalBytes || DecodeSpatialQueryArtifact(Reply.Chunk, ArtifactScratch, Artifact) != ERuntimeStatus::Ready
				|| Artifact.Rows.empty()) { return false; }
			Summary.SpatialRows = Artifact.Rows.size(); State = EClientState::SpatialRelease;
		}
		else { State = EClientState::FactWrite; }
		return true;
	}
	case EClientState::PlanningSubject:
	case EClientState::Goal:
	case EClientState::Plan:
	case EClientState::ReadPlan:
	{
		FRuntimePlanningReply Reply;
		if (DecodePlanningReply(Bytes, Reply) != ERuntimeStatus::Ready) { return false; }
		LastTick = Reply.Tick;
		if (State == EClientState::PlanningSubject)
		{
			if (Reply.Disposition != EPlanningDisposition::Ready && Reply.Disposition != EPlanningDisposition::DuplicateSubject) { return false; }
			Subject = Reply.Subject; Pipeline = 1; State = EClientState::Goal;
		}
		else if (State == EClientState::Goal)
		{
			if (Reply.Disposition != EPlanningDisposition::Ready) { return false; }
			Goal = Reply.Goal; State = EClientState::Plan;
		}
		else if (State == EClientState::Plan)
		{
			if (Reply.Disposition != EPlanningDisposition::Pending && Reply.Disposition != EPlanningDisposition::Found) { return false; }
			Plan = Reply.Value.Key; State = EClientState::ReadPlan;
		}
		else if (Reply.Value.Disposition == EPlanningDisposition::Found)
		{
			if (Reply.Value.StepCount != 1 || !(Reply.Value.Facts.TrueBits & 1) || Reply.Value.Facts.BoardCount != 1
				|| Reply.Value.Facts.Boards[0].Key != Board) { return false; }
			if (Pipeline == 1)
			{
				Summary.GoapAction = Reply.Value.Steps[0].Action;
				if (Summary.GoapAction != ExpectedGoapAction) { return false; }
			}
			else
			{
				Summary.HtnPrimitive = Reply.Value.Steps[0].Primitive; Summary.HtnOperator = Reply.Value.Steps[0].Action;
				if (Summary.HtnPrimitive != 0 || Summary.HtnOperator != ExpectedHtnOperator) { return false; }
			}
			State = EClientState::BindMachine;
		}
		else if (Reply.Value.Disposition != EPlanningDisposition::Pending) { return false; }
		return true;
	}
	case EClientState::Complete: return false;
	}
	return false;
}
inline bool FScenario::Pump() noexcept
{
	if (bFailed || State == EClientState::Complete) { return !bFailed; }
	if (!Provider.Pump()) { bFailed = true; return false; }
	if (bWaiting)
	{
		const auto Received = Client.Receive();
		if (Received == AITransport::ETransportStatus::Empty) { return true; }
		if (Received != AITransport::ETransportStatus::Success || !AcceptReply()) { bFailed = true; return false; }
		bWaiting = false;
	}
	if (State != EClientState::Complete)
	{
		if (!SendCurrent()) { bFailed = true; return false; }
		bWaiting = true;
	}
	return true;
}
}
