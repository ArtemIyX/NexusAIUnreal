#pragma once
#include "RuntimeCognitionData.h"
#include "RuntimeBeliefNavigationCatalogState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <cstdio>
#include <thread>
namespace Nexus::AIRuntime::Tests
{
#define COG_REQUIRE(...)                                                                                                                   \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
inline constexpr FAgentSourceKey CognitionOwner{10, 1, 1}, CognitionOther{20, 1, 1}, CognitionEmitter{30, 1, 1};
inline FRuntimeAttentionConfig CognitionAttentionConfig()
{
	FRuntimeAttentionConfig A;
	A.bEnabled = true;
	A.MaxSources = 2;
	A.MaxAudiences = 2;
	A.MaxAudiencesPerSource = 1;
	A.InputPerAudience = A.ReflexPerAudience = A.CognitivePerAudience = A.RetainedCuesPerAudience = 4;
	A.HearingInputReceptions = 4;
	A.HearingInputGroups = 8;
	A.HearingInputSources = 4;
	std::array<Attention::FAttentionCategory, 1> Categories{};
	Categories[0].Id = 2;
	Categories[0].Prior = 1;
	Categories[0].bHasStartle = true;
	Categories[0].StartleThreshold = .5;
	Attention::FAttentionProfile Profile;
	Profile.Categories = Categories;
	Profile.ReflexLatency = {50'000, 50'000};
	Profile.CognitiveLatency = {100'000, 100'000};
	if (Attention::FAttention::PrepareProfile(Profile, A.Profile) != Attention::EAttentionStatus::Ok)
	{
		return A;
	}
	return A;
}
inline FRuntimeBeliefsConfig CognitionBeliefsConfig()
{
	FRuntimeBeliefsConfig B;
	B.bEnabled = true;
	B.MaxSources = 2;
	B.MaxAudiences = 2;
	B.MaxAudiencesPerSource = 1;
	B.Settings.MaxTracks = 4;
	B.Settings.MaxEvidencePerUpdate = 2;
	B.Settings.MaxRetainedEvidence = 16;
	B.Settings.MaxTransitions = 8;
	B.Settings.Particles.MaxParticles = 16;
	B.Settings.Particles.PerTrack = 4;
	B.Settings.Particles.MaxNavQueries = 64;
	B.Settings.Particles.MaxParticleWork = 64;
	B.Settings.Coverage.MaxSamplesPerUpdate = 4;
	B.Settings.Coverage.MaxRetainedSamples = 8;
	B.Settings.Coverage.MaxParticleChecks = 64;
	B.Intake.MaxHearingCues = 4;
	B.Intake.MaxVisionRoutes = 4;
	B.Intake.MaxEvidencePerUpdate = 2;
	B.Intake.MaxProducerRowsPerUpdate = 16;
	B.VisionInputObservations = 4;
	B.VisionInputTransitions = 8;
	B.CoveragePerAudience = 4;
	return B;
}
struct FCognitionFixture
{
	FRuntimeAttentionConfig A = CognitionAttentionConfig();
	FRuntimeBeliefsConfig B = CognitionBeliefsConfig();
	FRuntimeCognitionState State;
	RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> Catalog;
	bool Prepare()
	{
		return State.Prepare(A, B, 1, 1, 70, 1, Catalog) == ERuntimeStatus::Ready;
	}
	void Time(std::uint64_t Tick, std::uint64_t Us)
	{
		auto& D = *State.Data;
		D.LastTick = Tick;
		D.NowUs = Us;
		D.bPristine = false;
		D.AdmissionCount = D.ReflexCount = D.CognitiveCount = 0;
	}
	FRuntimeAttentionReply Register(FAgentSourceKey Source = CognitionOwner, std::uint64_t Id = 1,
									EBeliefAbsenceAuthority Authority = EBeliefAbsenceAuthority::None)
	{
		FRuntimeAttentionCommand C;
		C.Kind = ERuntimeAttentionCommand::RegisterAudience;
		C.Audience.Id = Id;
		C.HearingListener = {Source, 7, 9};
		C.AbsenceAuthority = Authority;
		return State.Data->Command(Source, C);
	}
	FHearingTerminalResult Heard(FRuntimeAudienceKey Owner, std::uint64_t Ordinal = 1, std::uint64_t Arrival = 16'000,
								 std::uint64_t Reception = 20'000)
	{
		FHearingTerminalResult H;
		H.Ordinal = Ordinal;
		H.TerminalTick = State.Data->LastTick;
		H.Sound = {CognitionEmitter, 3, 4, Ordinal};
		H.Listener = {Owner.Source, 7, 9};
		H.AcousticCategory = 2;
		H.InitialSampleRevision = 1;
		H.ReceptionSampleRevision = 2;
		H.ReceptionSampleUs = Reception;
		H.Disposition = EHearingDisposition::Heard;
		H.Propagation.Status = Hearing::EHearingStatus::Ok;
		H.Propagation.ArrivalUs = Arrival;
		H.Propagation.ReceivedDb = 80;
		H.Reception.Status = Hearing::EHearingReceptionStatus::Heard;
		H.Reception.SnrDb = 80;
		H.Localization = Hearing::FHearingLocalizationWedge{{0, 0, 0}, {1, 0, 0}, .2, 1, 3, 1, 0, Arrival};
		return H;
	}
	void Capture(const FHearingTerminalResult& H)
	{
		FHearingFrameView F;
		F.Tick = State.Data->LastTick;
		F.Receptions = {&H, 1};
		State.Data->Capture(F);
	}
	FRuntimeCognitionAudience& Slot(FRuntimeAudienceKey K)
	{
		return *State.Data->Audiences[State.Data->Find(K)];
	}
};
} // namespace Nexus::AIRuntime::Tests
