#include "RuntimeVisionData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <array>
#include <cstdio>
#include <string_view>
#include <thread>
namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(...)                                                                                                                       \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
constexpr FAgentSourceKey VisionOwner{10, 1, 1}, VisionForeign{11, 1, 1};
FRuntimeVisionConfig VisionTestConfig()
{
	FRuntimeVisionConfig C;
	C.bEnabled = true;
	C.MaxDispatchRecords = 16;
	C.MaxDispatchBytes = 65536;
	C.Profile.Limits = {2, 2, 4, 8, 8, 0, 2, 1, 1024 * 1024};
	C.Profile.NearCandidates = 2;
	C.Profile.FarCandidates = 1;
	C.Profile.PointWeights.fill(0);
	C.Profile.PointWeights[0] = 1;
	C.Profile.Thresholds = {0, .001, .002, .003, .004};
	C.Profile.Hysteresis = .0001;
	C.Profile.MinimumHoldUs = 0;
	return C;
}
struct FVisionTestFixture
{
	FRuntimeVisionConfig Config = VisionTestConfig();
	FRuntimeVisionState State;
	std::array<AITransport::FOwnedMessageLane, 4> Lanes;
	std::array<AITransport::FOwnedMessageConsumer, 4> Readers;
	std::array<FProviderDataLease, 4> Contexts;
	std::array<FProviderDescriptor, 4> Descriptors;
	std::array<FVisionProviderHandle, 4> Handles;
	std::array<Vision::FVisionObserver, 1> Observers;
	std::array<Vision::FVisionTarget, 1> Targets;
	std::array<Vision::FVisionCandidateRef, 1> Discoveries;
	std::array<std::byte, 4096> Payload;
	std::array<std::byte, 32768> Snapshot;
	AITransport::FOwnedMessage Message;
	std::array<Vision::FVisionRayRequest, 128> Rays;
	std::array<Foliage::FTransmittanceQuery, 128> Queries;
	std::array<Vision::FVisionRayResult, 128> SolidResults;
	std::array<Foliage::FTransmittanceResult, 128> MediaResults;
	bool Prepare()
	{
		Observers[0].Entity = {1, 1};
		Observers[0].Audience = 7;
		Targets[0].Entity = {2, 1};
		Targets[0].Points[0] = {10, 0, 0};
		Targets[0].bHasRecognitionCue = true;
		Discoveries[0] = {Targets[0].Entity, 0, Vision::EVisionPrefilter::Unknown};
		Observers[0].Nearby = Discoveries;
		return State.Prepare(Config, 1, 1, 70, 1, {}, {}) == ERuntimeStatus::Ready;
	}
	bool Attach(std::uint32_t Index, bool Media = false)
	{
		const auto Id = 100ULL + Index;
		Descriptors[Index] = {Id,
							  EProviderMode::ExternalAsync,
							  Media ? 2ULL : 1ULL,
							  EProviderUnits::Metres,
							  {20 + Index, 1, 1},
							  Media ? VisionMediaRequestSchema : VisionSolidRequestSchema,
							  Media ? VisionMediaResultSchema : VisionSolidResultSchema,
							  4};
		const std::array<std::byte, 2> Revision{std::byte{1}, std::byte{static_cast<unsigned char>(Index)}};
		AITransport::FOwnedMessageProducer Producer;
		return FProviderData::Prepare(VisionProviderContextSchema, Revision, {}, Contexts[Index]) == EProviderStatus::Ready &&
			   Lanes[Index].Prepare({4, 32768, 1024 * 1024}, {1, 90, 1}, {1, 20 + Index, 1}) == AITransport::ETransportStatus::Success &&
			   Lanes[Index].OpenRoles(Producer, Readers[Index]) == AITransport::ETransportStatus::Success &&
			   State.AttachProvider(Descriptors[Index], Contexts[Index], std::move(Producer), Handles[Index]) == ERuntimeStatus::Ready;
	}
	FVisionCommandReply Frame(std::uint64_t Tick, std::uint64_t Sequence, FAgentSourceKey Source = VisionOwner, bool Media = false,
							  std::uint32_t Solid = 0, std::uint32_t Medium = 1, std::uint64_t Revision = 1)
	{
		FVisionCommandView Input;
		Input.Kind = EVisionCommand::SubmitFrame;
		Input.Frame.Sequence = Sequence;
		Input.Frame.SampleTick = Tick;
		Input.Frame.Mode = Media ? EVisionBackendMode::SolidAndMedia : EVisionBackendMode::SolidOnly;
		Input.Frame.SolidProvider = Descriptors[Solid].Id;
		Input.Frame.MediaProvider = Media ? Descriptors[Medium].Id : 0;
		Input.Frame.SceneRevision = Media ? Revision : 0;
		Input.Frame.Observers = Observers;
		Input.Frame.Targets = Targets;
		std::size_t PayloadBytes = 0, SnapshotBytes = 0;
		if (EncodeVisionCommand(Input, Payload, Snapshot, PayloadBytes, SnapshotBytes) != ERuntimeStatus::Ready)
		{
			return {};
		}
		auto& D = *State.Data;
		auto& Bank = D.Banks[1 - D.ActiveBank];
		FVisionCommandView Command;
		if (DecodeVisionCommand(std::span{Payload}.first(PayloadBytes), std::span{Snapshot}.first(SnapshotBytes),
								{Bank.Observers, Bank.Targets, Bank.Discoveries}, Command) != ERuntimeStatus::Ready)
		{
			return {};
		}
		return D.Command(Source, Command, Tick);
	}
	bool Tick(std::uint64_t Tick)
	{
		auto& D = *State.Data;
		D.LastTick = Tick;
		D.bPristine = false;
		std::uint64_t Time = 0;
		if (SimulationTickToMicroseconds(Tick, 70, 1, Time) != ERuntimeStatus::Ready || D.Ledger.Tick(Tick) != EProviderStatus::Ready)
		{
			return false;
		}
		if (D.bFreshFrame)
		{
			const auto& Frame = D.Banks[D.ActiveBank].Frame;
			if (D.Composer)
			{
				D.Composer->SetAdmission({Tick, Time, Frame.SceneRevision});
			}
			D.LastStatus = D.Core.Update({Tick, Time, Frame.Observers, Frame.Targets, nullptr}, D.CurrentPort());
			D.bFreshFrame = false;
		}
		else
		{
			D.LastStatus = D.Core.AdvanceWithoutFrame(Tick, Time, D.CurrentPort());
		}
		return D.LastStatus == Vision::EVisionStatus::Ok || D.LastStatus == Vision::EVisionStatus::Backpressure ||
			   D.LastStatus == Vision::EVisionStatus::AdapterUnavailable;
	}
	bool Receive(std::uint32_t Index, FVisionProviderRequestView& Request)
	{
		return Readers[Index].TryReceive(Message) == AITransport::ETransportStatus::Success &&
			   DecodeVisionProviderRequest(std::span{Message.Payload}.first(Message.PayloadBytes),
										   {Rays, Queries, SolidResults, MediaResults}, Request) == ERuntimeStatus::Ready;
	}
	EVisionDisposition Reply(std::uint32_t Index, const FVisionProviderRequestView& Request, std::uint64_t Tick,
							 Foliage::ETransmittanceStatus Accuracy = Foliage::ETransmittanceStatus::Exact, FProviderPeerKey Peer = {})
	{
		FVisionProviderResultView Result;
		Result.Key = Request.Record.Key;
		Result.Capability = Request.Record.Capability;
		Result.Schema = Descriptors[Index].ResultSchema;
		Result.ContextRevision = Contexts[Index]->GetRevision();
		Result.Outcome = EProviderStatus::Ready;
		if (Result.Capability == 1)
		{
			for (std::size_t I = 0; I < Request.Solid.size(); ++I)
			{
				SolidResults[I] = {Request.Solid[I].Sequence, Vision::EVisionRayOutcome::Clear, 1};
			}
			Result.Solid = std::span{SolidResults}.first(Request.Solid.size());
		}
		else
		{
			for (std::size_t I = 0; I < Request.Media.size(); ++I)
			{
				MediaResults[I] = {Request.Media[I].Sequence, Request.Media[I].Revision, Accuracy, 1, 0, {}};
			}
			Result.Media = std::span{MediaResults}.first(Request.Media.size());
		}
		if (!Peer.Source)
		{
			Peer = Descriptors[Index].Peer;
		}
		EProviderStatus Status;
		return State.Data->AdmitResult(Peer, Result, Tick, Status);
	}
};
bool VisionPreparation()
{
	auto C = VisionTestConfig();
	std::uint64_t Bytes = 0;
	REQUIRE(FRuntimeVisionState::Measure(C, 0, Bytes) == ERuntimeStatus::Ready);
	C.MaxReservedBytes = Bytes;
	FRuntimeVisionState State;
	REQUIRE(State.Prepare(C, 1, 1, 70, 1, {}, {}) == ERuntimeStatus::Ready);
	const auto Old = State.Data.get();
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	auto Short = C;
	--Short.MaxReservedBytes;
	REQUIRE(State.Prepare(Short, 1, 2, 70, 1, {}, {}) == ERuntimeStatus::CapacityExceeded && State.Data.get() == Old &&
			RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FRuntimeVisionState Probe;
	const auto Start = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Probe.Prepare(C, 2, 1, 70, 1, {}, {}) == ERuntimeStatus::Ready);
	const auto Count = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Start;
	for (std::size_t I = 0; I < Count; ++I)
	{
		RuntimeSupport::FAllocationFailureScope Failure(I);
		REQUIRE(State.Prepare(C, 1, 2, 70, 1, {}, {}) == ERuntimeStatus::AllocationFailure && State.Data.get() == Old);
	}
	auto Invalid = C;
	Invalid.Profile.Limits.MaxTargets = SIZE_MAX;
	auto Out = Bytes;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeVisionState::Measure(Invalid, 0, Out) == ERuntimeStatus::CapacityExceeded && Out == Bytes &&
			RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	FRuntimeVisionConfig Default;
	Default.bEnabled = true;
	std::uint64_t DefaultBytes = 0;
	REQUIRE(FRuntimeVisionState::Measure(Default, 0, DefaultBytes) == ERuntimeStatus::Ready);
	std::fprintf(stdout, "Vision bytes=%llu allocations=%zu default=%llu\n", static_cast<unsigned long long>(Bytes), Count,
				 static_cast<unsigned long long>(DefaultBytes));
	return true;
}
bool VisionOwnership()
{
	FVisionTestFixture F;
	REQUIRE(F.Prepare() && F.Attach(0));
	REQUIRE(F.Frame(1, 1).Disposition == EVisionDisposition::Ready && F.Tick(1));
	auto& D = *F.State.Data;
	const auto Sequence = D.Banks[D.ActiveBank].Frame.Sequence, Domain = D.DomainIncarnation;
	REQUIRE(F.Frame(2, 2, VisionForeign).Disposition == EVisionDisposition::Forbidden && D.Banks[D.ActiveBank].Frame.Sequence == Sequence &&
			D.DomainIncarnation == Domain);
	F.Observers[0].Forward = {};
	REQUIRE(F.Frame(2, 2).Disposition == EVisionDisposition::Invalid && D.Banks[D.ActiveBank].Frame.Sequence == 1);
	F.Observers[0].Forward = {1, 0, 0};
	FVisionProviderRequestView Request;
	REQUIRE(F.Receive(0, Request));
	REQUIRE(F.Reply(0, Request, 2, {}, {99, 1, 1}) == EVisionDisposition::Invalid);
	REQUIRE(F.Reply(0, Request, 2) == EVisionDisposition::Ready && F.Tick(2) && F.Tick(3));
	REQUIRE(!D.Core.GetObservations().empty() && D.Core.GetObservations()[0].PositionEstimate->SampleUs == 14285);
	const auto Next = D.Core.ReadIdentitySeeds().NextSequence;
	REQUIRE(F.Tick(4) && D.Core.ReadIdentitySeeds().NextSequence == Next);
	F.State.CloseSource(VisionForeign, 4);
	REQUIRE(D.Owner == VisionOwner);
	F.State.CloseSource(VisionOwner, 4);
	REQUIRE(!D.Owner.Id && D.Core.GetObservations().empty());
	REQUIRE(F.Frame(5, 1, VisionForeign).Disposition == EVisionDisposition::Ready && D.DomainIncarnation > Domain && F.Tick(5));
	return true;
}
bool VisionProviders()
{
	FVisionTestFixture F;
	REQUIRE(F.Prepare() && F.Attach(0) && F.Attach(2));
	REQUIRE(F.Frame(1, 1).Disposition == EVisionDisposition::Ready && F.Tick(1));
	FVisionProviderRequestView Old;
	REQUIRE(F.Receive(0, Old));
	const auto Key = Old.Record.Key;
	auto& D = *F.State.Data;
	FVisionCommandView Active;
	Active.Kind = EVisionCommand::SetProviderActive;
	Active.Provider = F.Descriptors[0].Id;
	Active.bActive = true;
	Active.bReplace = true;
	REQUIRE(D.Command(VisionForeign, Active, 2).Disposition == EVisionDisposition::Forbidden);
	const auto P = F.Descriptors[0].Peer;
	REQUIRE(D.Command({P.Source, P.Generation, P.Connection}, Active, 2).Disposition == EVisionDisposition::Ready);
	REQUIRE(F.Reply(0, Old, 2) == EVisionDisposition::StaleFrame);
	REQUIRE(F.Frame(2, 2, VisionOwner, false, 2).Disposition == EVisionDisposition::Ready && F.Tick(2));
	FVisionProviderRequestView New;
	REQUIRE(F.Receive(2, New) && New.Record.Key.Provider != Key.Provider);
	REQUIRE(F.Reply(2, New, 3) == EVisionDisposition::Ready && F.Tick(3) && F.Tick(4) && !D.Core.GetObservations().empty());
	return true;
}
bool VisionCredits()
{
	FVisionTestFixture F;
	REQUIRE(F.Prepare() && F.Attach(0) && F.Attach(2));
	auto& D = *F.State.Data;
	for (std::uint64_t Tick = 1; Tick <= 4; ++Tick)
	{
		REQUIRE(F.Frame(Tick, Tick).Disposition == EVisionDisposition::Ready && F.Tick(Tick));
		FVisionCommandView Cancel;
		Cancel.Kind = EVisionCommand::CancelFrame;
		Cancel.ExpectedSequence = Tick;
		REQUIRE(D.Command(VisionOwner, Cancel, Tick).Disposition == EVisionDisposition::Cancelled);
	}
	std::size_t Held = 0;
	for (const auto& Credit : D.Credits)
	{
		Held += Credit.bHeld ? 1 : 0;
	}
	REQUIRE(Held == 4);
	REQUIRE(F.Frame(5, 5).Disposition == EVisionDisposition::Ready && F.Tick(5) && D.LastStatus == Vision::EVisionStatus::Backpressure);
	FVisionProviderRequestView Request;
	REQUIRE(F.Receive(0, Request));
	REQUIRE(D.AdmitAck(F.Descriptors[0].Peer, Request.Record.Key, 5) == EVisionDisposition::Ready);
	REQUIRE(F.Frame(6, 6).Disposition == EVisionDisposition::Ready && F.Tick(6));
	REQUIRE(F.Frame(7, 7, VisionOwner, false, 2).Disposition == EVisionDisposition::Ready && F.Tick(7));
	REQUIRE(F.State.Shutdown(7) == ERuntimeStatus::Ready);
	return true;
}
bool VisionPressure()
{
	FVisionTestFixture Live;
	REQUIRE(Live.Prepare() && Live.Attach(0) && Live.Attach(2) && Live.State.BeginRecording() == ERuntimeStatus::Ready);
	auto Schedule = [](FVisionTestFixture& F, bool Physical)
	{
		auto& D = *F.State.Data;
		for (std::uint64_t Tick = 1; Tick <= 8; ++Tick)
		{
			if (Physical && Tick == 6)
			{
				FVisionProviderRequestView Consumed;
				REQUIRE(F.Receive(0, Consumed));
			}
			if (Physical && Tick == 8)
			{
				F.Lanes[0].Close();
			}
			REQUIRE(F.Frame(Tick, Tick, VisionOwner, false, Tick == 7 ? 2 : 0).Disposition == EVisionDisposition::Ready);
			REQUIRE(F.Tick(Tick) && !D.bDispatchMismatch && D.DispatchUsed == Tick);
			const auto& Attempt = D.Dispatches[Tick - 1];
			const auto Expected =
				Tick == 5 ? EVisionDispatchOutcome::Full : (Tick == 8 ? EVisionDispatchOutcome::Closed : EVisionDispatchOutcome::Published);
			REQUIRE(Attempt.Outcome == Expected);
			if (Tick <= 4)
			{
				REQUIRE(D.AdmitAck(F.Descriptors[0].Peer, Attempt.Key, Tick) == EVisionDisposition::Ready);
			}
			if (Tick == 5)
			{
				REQUIRE(D.LastStatus == Vision::EVisionStatus::Backpressure);
			}
			FVisionCommandView Cancel;
			Cancel.Kind = EVisionCommand::CancelFrame;
			Cancel.ExpectedSequence = Tick;
			REQUIRE(D.Command(VisionOwner, Cancel, Tick).Disposition == EVisionDisposition::Cancelled);
		}
		REQUIRE(D.Dispatches[4].Key == D.Dispatches[5].Key);
		REQUIRE(D.Dispatches[4].Tick == 5 && D.Dispatches[5].Tick == 6);
		REQUIRE(D.Dispatches[4].ExpiryTick != D.Dispatches[5].ExpiryTick);
		return true;
	};
	std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		const bool Good = Schedule(Live, true);
		const auto Allocations = AITransport::Tests::AllocationProbe::End();
		REQUIRE(Good && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	}
	std::array<FVisionReplayDispatch, 8> Entries;
	for (std::uint32_t I = 0; I < Entries.size(); ++I)
	{
		REQUIRE(Live.State.ReadDispatch(I, Entries[I].Record, Entries[I].Bytes) == ERuntimeStatus::Ready);
	}
	FVisionTestFixture Replay;
	REQUIRE(Replay.Prepare());
	for (auto Index : {0U, 2U})
	{
		FVisionProviderSetup Setup;
		REQUIRE(Live.State.ReadProviderSetup(Index == 0 ? 0 : 1, Setup) == ERuntimeStatus::Ready);
		Replay.Descriptors[Index] = Setup.Descriptor;
		Replay.Contexts[Index] = Live.Contexts[Index];
		REQUIRE(Replay.State.AttachReplayProvider(Setup, Replay.Contexts[Index]) == ERuntimeStatus::Ready);
	}
	Entries[4].Record.Outcome = static_cast<EVisionDispatchOutcome>(255);
	REQUIRE(Replay.State.PrepareReplayDispatches(Entries) == ERuntimeStatus::InvalidReplay);
	Entries[4].Record.Outcome = EVisionDispatchOutcome::Published;
	REQUIRE(Replay.State.PrepareReplayDispatches(Entries) == ERuntimeStatus::InvalidReplay);
	Entries[4].Record.Outcome = EVisionDispatchOutcome::Full;
	REQUIRE(Replay.State.PrepareReplayDispatches(Entries) == ERuntimeStatus::Ready);
	Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		AITransport::Tests::AllocationProbe::Begin();
		const bool Good = Schedule(Replay, false);
		const auto Allocations = AITransport::Tests::AllocationProbe::End();
		REQUIRE(Good && Allocations == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	}
	for (std::uint32_t I = 0; I < Entries.size(); ++I)
	{
		FVisionDispatchRecord Record;
		std::span<const std::byte> Bytes;
		REQUIRE(Replay.State.ReadDispatch(I, Record, Bytes) == ERuntimeStatus::Ready);
		REQUIRE(Record == Entries[I].Record && std::equal(Bytes.begin(), Bytes.end(), Entries[I].Bytes.begin(), Entries[I].Bytes.end()));
	}
	REQUIRE(Live.State.Shutdown(8) == ERuntimeStatus::Ready && Replay.State.Shutdown(8) == ERuntimeStatus::Ready);
	REQUIRE(Live.State.DispatchReplayComplete() && Replay.State.DispatchReplayComplete());
	return true;
}
bool VisionExpiry()
{
	for (std::uint64_t Tick : {3ULL, 4ULL})
	{
		FVisionTestFixture F;
		F.Config.DefaultLifetimeTicks = 2;
		F.Config.Profile.BatchTimeoutUs = 10000000;
		REQUIRE(F.Prepare() && F.Attach(0) && F.Frame(1, 1).Disposition == EVisionDisposition::Ready && F.Tick(1));
		FVisionProviderRequestView Request;
		REQUIRE(F.Receive(0, Request));
		REQUIRE(F.Tick(Tick));
		const auto Outcome = F.Reply(0, Request, Tick);
		if (Tick == 3)
		{
			REQUIRE(Outcome == EVisionDisposition::Ready && F.Tick(4) && F.Tick(5) && !F.State.Data->Core.GetObservations().empty());
		}
		else
		{
			REQUIRE(Outcome == EVisionDisposition::Invalid || Outcome == EVisionDisposition::StaleFrame);
			REQUIRE(F.State.Data->Core.GetObservations().empty());
		}
	}
	return true;
}
bool VisionMedia()
{
	for (auto Policy : {EVisionMediaAccuracyPolicy::ExactOnly, EVisionMediaAccuracyPolicy::AllowRegionalFallback})
	{
		FVisionTestFixture F;
		F.Config.MediaSupport = EVisionMediaSupport::ExternalOnly;
		F.Config.MediaAccuracy = Policy;
		REQUIRE(F.Prepare() && F.Attach(0) && F.Attach(1, true) &&
				F.Frame(1, 1, VisionOwner, true).Disposition == EVisionDisposition::Ready && F.Tick(1));
		FVisionProviderRequestView Solid, Media;
		REQUIRE(F.Receive(0, Solid));
		REQUIRE(F.Reply(0, Solid, 2) == EVisionDisposition::Ready);
		REQUIRE(F.Receive(1, Media));
		REQUIRE(F.Reply(1, Media, 2, Foliage::ETransmittanceStatus::RegionalFallback) == EVisionDisposition::Ready);
		REQUIRE(F.Tick(2) && F.Tick(3));
		REQUIRE(F.State.Data->Core.GetObservations().empty() == (Policy == EVisionMediaAccuracyPolicy::ExactOnly));
	}
	return true;
}
bool VisionShutdown()
{
	FVisionTestFixture F;
	F.Config.MediaSupport = EVisionMediaSupport::ExternalOnly;
	REQUIRE(F.Prepare() && F.Attach(0) && F.Attach(1, true) && F.Frame(1, 1, VisionOwner, true).Disposition == EVisionDisposition::Ready &&
			F.Tick(1));
	REQUIRE(F.State.Data->Core.GetCounters().InFlight != 0);
	REQUIRE(F.State.Shutdown(1) == ERuntimeStatus::Ready && F.State.Shutdown(1) == ERuntimeStatus::Ready);
	REQUIRE(F.State.Data->Composer->GetStats().Outstanding == 0);
	for (const auto& Credit : F.State.Data->Credits)
	{
		REQUIRE(!Credit.bUsed);
	}
	return true;
}
bool VisionHot()
{
	FVisionTestFixture F;
	F.Config.MediaSupport = EVisionMediaSupport::ExternalOnly;
	F.Config.MaxDispatchRecords = 64;
	REQUIRE(F.Prepare() && F.Attach(0) && F.Attach(1, true) && F.State.BeginRecording() == ERuntimeStatus::Ready);
	bool Good = false;
	std::size_t Attempts = 99, Ordinary = 99;
	std::thread Owner(
		[&]
		{
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Calibration = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				void* Value = RuntimeSupport::FFallibleAllocation::TryAllocate(16, alignof(std::max_align_t));
				Good = Good && !Value && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Calibration + 1;
				RuntimeSupport::FFallibleAllocation::Free(Value, alignof(std::max_align_t));
			}
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				AITransport::Tests::AllocationProbe::Begin();
				std::uint64_t LastTick = 0;
				for (std::uint64_t Cycle = 0; Cycle < 32 && Good; ++Cycle)
				{
					const auto Tick = Cycle * 3 + 1;
					LastTick = Tick + 2;
					const bool WithMedia = Cycle % 2 != 0;
					Good = F.Frame(Tick, Cycle + 1, VisionOwner, WithMedia).Disposition == EVisionDisposition::Ready && F.Tick(Tick);
					FVisionProviderRequestView Solid, Media;
					Good = Good && F.Receive(0, Solid);
					if (Cycle % 4 < 2)
					{
						Good =
							Good && F.State.Data->AdmitAck(F.Descriptors[0].Peer, Solid.Record.Key, Tick + 1) == EVisionDisposition::Ready;
						if (WithMedia)
						{
							Good = Good && F.Receive(1, Media) &&
								   F.State.Data->AdmitAck(F.Descriptors[1].Peer, Media.Record.Key, Tick + 1) == EVisionDisposition::Ready;
						}
					}
					else
					{
						Good = Good && F.Reply(0, Solid, Tick + 1) == EVisionDisposition::Ready;
						if (WithMedia)
						{
							Good = Good && F.Receive(1, Media) && F.Reply(1, Media, Tick + 1) == EVisionDisposition::Ready;
						}
						Good = Good && F.Tick(Tick + 1) && F.Tick(Tick + 2) && !F.State.Data->Core.GetObservations().empty();
						auto& D = *F.State.Data;
						FRuntimeVisionOutputView Output;
						Output.Owner = VisionOwner;
						Output.DomainIncarnation = D.DomainIncarnation;
						Output.FrameSequence = Cycle + 1;
						Output.Tick = Tick + 2;
						Output.SampleTick = Tick;
						Output.Mode = WithMedia ? EVisionBackendMode::SolidAndMedia : EVisionBackendMode::SolidOnly;
						Output.SceneRevision = WithMedia ? 1 : 0;
						Output.SolidContextRevision = F.Contexts[0]->GetRevision();
						if (WithMedia)
						{
							Output.MediaContextRevision = F.Contexts[1]->GetRevision();
						}
						Output.DomainStatus = D.LastStatus;
						Output.Counters = D.Core.GetCounters();
						Output.Observations = D.Core.GetObservations();
						Output.Transitions = D.Core.GetTransitions();
						std::size_t Written = 0;
						Good = Good && EncodeVisionOutput(Output, D.OutputBytes, Written) == ERuntimeStatus::Ready;
					}
					FVisionCommandView Cancel;
					Cancel.Kind = EVisionCommand::CancelFrame;
					Cancel.ExpectedSequence = Cycle + 1;
					Good = Good && F.State.Data->Command(VisionOwner, Cancel, LastTick).Disposition == EVisionDisposition::Cancelled;
				}
				F.State.CloseSource(VisionOwner, LastTick);
				const auto Shutdown = F.State.Shutdown(LastTick);
				Good = Good && Shutdown == ERuntimeStatus::Ready;
				Ordinary = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	REQUIRE(Good && Attempts == 0 && Ordinary == 0);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2)
	{
		return 2;
	}
	const std::string_view Case = Argv[1];
	bool Good = false;
	if (Case == "preparation")
	{
		Good = VisionPreparation();
	}
	else if (Case == "ownership")
	{
		Good = VisionOwnership();
	}
	else if (Case == "providers")
	{
		Good = VisionProviders();
	}
	else if (Case == "credits")
	{
		Good = VisionCredits();
	}
	else if (Case == "pressure")
	{
		Good = VisionPressure();
	}
	else if (Case == "expiry")
	{
		Good = VisionExpiry();
	}
	else if (Case == "media")
	{
		Good = VisionMedia();
	}
	else if (Case == "shutdown")
	{
		Good = VisionShutdown();
	}
	else if (Case == "hot")
	{
		Good = VisionHot();
	}
	return Good ? 0 : 1;
}
