#include "RuntimeCognitionState.h"
#include "RuntimeCognitionData.h"
#include "RuntimeCognitionWire.h"
#include "RuntimeBeliefNavigationCatalogState.h"
#include <algorithm>
#include <bit>
#include <tuple>
namespace Nexus::AIRuntime
{
Attention::FAttentionProfile CognitionProfileView(const FRuntimeAttentionProfile& P) noexcept
{
	if (const auto* V = P.ReadProfile())
	{
		return *V;
	}
	Attention::FAttentionProfile Empty;
	Empty.Revision = 0;
	return Empty;
}
namespace RuntimeCognitionPreparation
{
constexpr std::uint32_t MaxAudiences = 64, MaxSources = 64, MaxCues = 4096, MaxTracks = 64, MaxTransitions = 256;
constexpr std::uint32_t MaxHearingReceptions = 128, MaxHearingGroups = 1024, MaxHearingSources = 64;
constexpr std::uint32_t MaxProfileCategories = 256, MaxVisionObservations = 64, MaxVisionTransitions = 640, MaxClockRate = 1'000'000;
bool RealEqual(double A, double B) noexcept
{
	return std::bit_cast<std::uint64_t>(A) == std::bit_cast<std::uint64_t>(B);
}
bool CurveEqual(const Attention::FAttentionCurve& A, const Attention::FAttentionCurve& B) noexcept
{
	if (A.Count != B.Count || A.Count > A.Points.size() || !RealEqual(A.MissingFactor, B.MissingFactor))
	{
		return false;
	}
	for (std::size_t I = 0; I < A.Count; ++I)
	{
		if (!RealEqual(A.Points[I].Input, B.Points[I].Input) || !RealEqual(A.Points[I].Factor, B.Points[I].Factor))
		{
			return false;
		}
	}
	return true;
}
bool CategoryEqual(const Attention::FAttentionCategory& A, const Attention::FAttentionCategory& B) noexcept
{
	return A.Id == B.Id && RealEqual(A.Prior, B.Prior) && RealEqual(A.Onset, B.Onset) && CurveEqual(A.Snr, B.Snr) &&
		   CurveEqual(A.Proximity, B.Proximity) && A.bHasStartle == B.bHasStartle && RealEqual(A.StartleThreshold, B.StartleThreshold) &&
		   RealEqual(A.StartleDistanceMetres, B.StartleDistanceMetres) && A.HabituationIncrement == B.HabituationIncrement;
}
struct FMeasure
{
	std::uint64_t Common = sizeof(FRuntimeCognitionData) + sizeof(FRuntimeCognitionState), Attention = 0, Beliefs = 0;
	bool bGood = true;
	void Add(std::uint64_t& Sum, std::uint64_t Count, std::uint64_t Size) noexcept
	{
		constexpr auto Limit = std::uint64_t(PTRDIFF_MAX);
		if (!Size)
		{
			return;
		}
		if (Sum > Limit || Count > (Limit - Sum) / Size)
		{
			bGood = false;
			return;
		}
		Sum += Count * Size;
	}
};
template <class T, class F> std::size_t WireSize(F Operation) noexcept
{
	T V;
	RuntimeCognitionWire::FArchive W;
	W.bMeasure = true;
	Operation(W, V);
	return W.Position;
}
bool SeedsValid(FRuntimeCognitionSeeds S) noexcept
{
	return S.NextAudience && S.NextAudience != UINT64_MAX && S.NextCue && S.NextCue != UINT64_MAX && S.NextVisionEvidence &&
		   S.NextVisionEvidence != UINT64_MAX;
}
} // namespace RuntimeCognitionPreparation
bool CognitionProfilesEqual(const FRuntimeAttentionProfile& Left, const FRuntimeAttentionProfile& Right) noexcept
{
	if (Left.IsValid() != Right.IsValid())
	{
		return false;
	}
	const auto A = CognitionProfileView(Left), B = CognitionProfileView(Right);
	if (A.Categories.size() != B.Categories.size())
	{
		return false;
	}
	const std::array ScalarsA{A.NoticeThreshold, A.RelaxedOrientThreshold, A.CombatOrientThreshold,
							  A.FocusConeCosine, A.FocusInsideBonus,	   A.FocusOutsidePenalty};
	const std::array ScalarsB{B.NoticeThreshold, B.RelaxedOrientThreshold, B.CombatOrientThreshold,
							  B.FocusConeCosine, B.FocusInsideBonus,	   B.FocusOutsidePenalty};
	for (std::size_t I = 0; I < ScalarsA.size(); ++I)
	{
		if (!RuntimeCognitionPreparation::RealEqual(ScalarsA[I], ScalarsB[I]))
		{
			return false;
		}
	}
	if (std::tie(A.Revision, A.HabituationRecoveryUs, A.ReflexLatency.MinUs, A.ReflexLatency.MaxUs, A.CognitiveLatency.MinUs,
				 A.CognitiveLatency.MaxUs, A.NearInboxSlots, A.FarInboxSlots, A.bIsFarCognitiveEnabled) !=
		std::tie(B.Revision, B.HabituationRecoveryUs, B.ReflexLatency.MinUs, B.ReflexLatency.MaxUs, B.CognitiveLatency.MinUs,
				 B.CognitiveLatency.MaxUs, B.NearInboxSlots, B.FarInboxSlots, B.bIsFarCognitiveEnabled))
	{
		return false;
	}
	for (std::size_t I = 0; I < A.Categories.size(); ++I)
	{
		if (!RuntimeCognitionPreparation::CategoryEqual(A.Categories[I], B.Categories[I]))
		{
			return false;
		}
	}
	return true;
}
bool FRuntimeAttentionConfig::operator==(const FRuntimeAttentionConfig& V) const noexcept
{
	return std::tie(bEnabled, MaxSources, MaxAudiences, MaxAudiencesPerSource, InputPerAudience, ReflexPerAudience, CognitivePerAudience,
					RetainedCuesPerAudience, HearingInputReceptions, HearingInputGroups, HearingInputSources, MaxInputBytes,
					MaxPublicationBytes, MaxReservedBytes) ==
			   std::tie(V.bEnabled, V.MaxSources, V.MaxAudiences, V.MaxAudiencesPerSource, V.InputPerAudience, V.ReflexPerAudience,
						V.CognitivePerAudience, V.RetainedCuesPerAudience, V.HearingInputReceptions, V.HearingInputGroups,
						V.HearingInputSources, V.MaxInputBytes, V.MaxPublicationBytes, V.MaxReservedBytes) &&
		   CognitionProfilesEqual(Profile, V.Profile);
}
bool FRuntimeBeliefsConfig::operator==(const FRuntimeBeliefsConfig& V) const noexcept
{
	const auto& S = Settings;
	const auto& T = V.Settings;
	return std::tie(bEnabled, MaxSources, MaxAudiences, MaxAudiencesPerSource, HearingPolicy, VisionInputObservations,
					VisionInputTransitions, MaxInputBytes, MaxPublicationBytes, CoveragePerAudience, MaxReservedBytes) ==
			   std::tie(V.bEnabled, V.MaxSources, V.MaxAudiences, V.MaxAudiencesPerSource, V.HearingPolicy, V.VisionInputObservations,
						V.VisionInputTransitions, V.MaxInputBytes, V.MaxPublicationBytes, V.CoveragePerAudience, V.MaxReservedBytes) &&
		   Intake == V.Intake &&
		   std::tie(S.MaxTracks, S.MaxEvidencePerUpdate, S.MaxRetainedEvidence, S.MaxTransitions, S.MaxPreparedBytes, S.MaxLatenessUs,
					S.FreshVisionUs) == std::tie(T.MaxTracks, T.MaxEvidencePerUpdate, T.MaxRetainedEvidence, T.MaxTransitions,
												 T.MaxPreparedBytes, T.MaxLatenessUs, T.FreshVisionUs) &&
		   std::tie(S.Filter.LostAfterUs, S.Filter.StaleAfterUs, S.Filter.RetireAfterUs, S.Filter.MaxSpeedMps, S.Filter.SigmaGrowthMps,
					S.Filter.LostSigmaM, S.Filter.ConfidenceDecaySeconds, S.Filter.TravelSigmas, S.Filter.MinimumLogLikelihood,
					S.Filter.AmbiguityMargin, S.Filter.IdentityBonus, S.Filter.DescriptorBonus, S.Filter.VisualContinuityBonus,
					S.Filter.RecognizedMergeDistanceM) ==
			   std::tie(T.Filter.LostAfterUs, T.Filter.StaleAfterUs, T.Filter.RetireAfterUs, T.Filter.MaxSpeedMps, T.Filter.SigmaGrowthMps,
						T.Filter.LostSigmaM, T.Filter.ConfidenceDecaySeconds, T.Filter.TravelSigmas, T.Filter.MinimumLogLikelihood,
						T.Filter.AmbiguityMargin, T.Filter.IdentityBonus, T.Filter.DescriptorBonus, T.Filter.VisualContinuityBonus,
						T.Filter.RecognizedMergeDistanceM) &&
		   std::tie(S.Particles.MaxParticles, S.Particles.PerTrack, S.Particles.MaxNavQueries, S.Particles.MaxParticleWork,
					S.Particles.MaxCatchupSteps, S.Particles.IntervalUs, S.Particles.ProjectionRadiusM, S.Particles.StayProbability,
					S.Particles.ResampleFraction, S.Particles.Seed) ==
			   std::tie(T.Particles.MaxParticles, T.Particles.PerTrack, T.Particles.MaxNavQueries, T.Particles.MaxParticleWork,
						T.Particles.MaxCatchupSteps, T.Particles.IntervalUs, T.Particles.ProjectionRadiusM, T.Particles.StayProbability,
						T.Particles.ResampleFraction, T.Particles.Seed) &&
		   std::tie(S.Coverage.MaxSamplesPerUpdate, S.Coverage.MaxRetainedSamples, S.Coverage.MaxParticleChecks, S.Coverage.MaxReinjections,
					S.Coverage.CollapseThreshold) == std::tie(T.Coverage.MaxSamplesPerUpdate, T.Coverage.MaxRetainedSamples,
															  T.Coverage.MaxParticleChecks, T.Coverage.MaxReinjections,
															  T.Coverage.CollapseThreshold);
}
FRuntimeCognitionState::FRuntimeCognitionState() noexcept = default;
FRuntimeCognitionState::~FRuntimeCognitionState() noexcept
{
	static_cast<void>(Shutdown(Data ? Data->LastTick : 0));
}
ERuntimeStatus FRuntimeCognitionState::Measure(const FRuntimeAttentionConfig& A, const FRuntimeBeliefsConfig& B,
											   std::uint64_t& Out) noexcept
{
	using RuntimeCognitionPreparation::FMeasure;
	namespace Limits = RuntimeCognitionPreparation;
	if (!A.bEnabled && !B.bEnabled)
	{
		const auto Retained = A.Profile.GetPreparedStorageBytes();
		if (Retained > A.MaxReservedBytes)
		{
			return ERuntimeStatus::CapacityExceeded;
		}
		Out = Retained;
		return ERuntimeStatus::Ready;
	}
	const auto Count = A.bEnabled ? A.MaxAudiences : B.MaxAudiences;
	const auto Sources = A.bEnabled ? A.MaxSources : B.MaxSources;
	const auto PerSource = A.bEnabled ? A.MaxAudiencesPerSource : B.MaxAudiencesPerSource;
	const auto Cues = A.bEnabled ? A.RetainedCuesPerAudience : B.Intake.MaxHearingCues;
	if (!Count || Count > Limits::MaxAudiences || !Sources || Sources > Limits::MaxSources || !PerSource || PerSource > Count || !Cues ||
		Cues > Limits::MaxCues || Cues > Limits::MaxCues / Count ||
		(A.bEnabled && B.bEnabled &&
		 (A.MaxAudiences != B.MaxAudiences || A.MaxSources != B.MaxSources || A.MaxAudiencesPerSource != B.MaxAudiencesPerSource)) ||
		A.MaxInputBytes > RuntimeCognitionWire::MaxWireBytes || B.MaxInputBytes > RuntimeCognitionWire::MaxWireBytes ||
		!A.HearingInputReceptions || A.HearingInputReceptions > Limits::MaxHearingReceptions ||
		A.HearingInputGroups > Limits::MaxHearingGroups || A.HearingInputSources > Limits::MaxHearingSources)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	FMeasure M;
	M.Add(M.Common, 1, A.Profile.GetPreparedStorageBytes());
	M.Add(M.Common, Count, sizeof(RuntimeSupport::TUnique<FRuntimeCognitionAudience>) + sizeof(FRuntimeCognitionAudience));
	M.Add(M.Common, std::uint64_t(Count) * Cues, sizeof(FRuntimeCognitionCue));
	const bool Hearing = A.bEnabled || (B.bEnabled && B.HearingPolicy == EBeliefHearingPolicy::Immediate);
	if (Hearing)
	{
		M.Add(M.Common, A.HearingInputSources, sizeof(FAgentSourceKey));
		M.Add(M.Common, A.HearingInputGroups, sizeof(FHearingGroupDisposition));
		M.Add(M.Common, A.HearingInputReceptions, sizeof(FHearingTerminalResult));
	}
	if (A.bEnabled)
	{
		std::size_t ProfileBytes = 0, ListenerBytes = 0;
		const auto Profile = CognitionProfileView(A.Profile);
		if (!A.Profile.IsValid() || Profile.Categories.size() > Limits::MaxProfileCategories ||
			Attention::FAttention::MeasurePreparation(Profile, ProfileBytes) != Attention::EAttentionStatus::Ok ||
			Attention::FAttentionListener::MeasurePreparation(Profile,
															  {{1, 1}, A.InputPerAudience, A.ReflexPerAudience, A.CognitivePerAudience},
															  ListenerBytes) != Attention::EAttentionStatus::Ok ||
			std::uint64_t(Count) * A.ReflexPerAudience > Limits::MaxCues ||
			std::uint64_t(Count) * A.CognitivePerAudience > Limits::MaxCues || A.MaxPublicationBytes > RuntimeCognitionWire::MaxWireBytes)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		M.Add(M.Attention, Count, ListenerBytes);
		M.Add(M.Attention, std::uint64_t(Count) * A.InputPerAudience, sizeof(Attention::FAttentionCue));
		M.Add(M.Attention, std::uint64_t(Count) * A.ReflexPerAudience,
			  sizeof(Attention::FAttentionReflex) + sizeof(FRuntimeAttentionReflex));
		M.Add(M.Attention, std::uint64_t(Count) * A.CognitivePerAudience,
			  sizeof(Attention::FAttentionCognitive) + sizeof(FRuntimeAttentionCognitive));
		M.Add(M.Attention, std::uint64_t(Count) * Cues, sizeof(FRuntimeCueAdmission));
		M.Add(M.Attention, A.MaxPublicationBytes, 1);
		const auto Worst = 84ULL + std::uint64_t(Count) * Cues * 49 + std::uint64_t(Count) * A.ReflexPerAudience * 75 +
						   std::uint64_t(Count) * A.CognitivePerAudience *
							   RuntimeCognitionPreparation::WireSize<FRuntimeAttentionCognitive>([](auto& W, auto& V) { W.Cognitive(V); });
		if (Worst > A.MaxPublicationBytes)
		{
			return ERuntimeStatus::CapacityExceeded;
		}
	}
	if (B.bEnabled)
	{
		std::size_t KernelBytes = 0;
		Beliefs::FBeliefIntakeCapacity IntakeBytes;
		if (B.HearingPolicy > EBeliefHearingPolicy::Disabled || B.Settings.MaxTracks > Limits::MaxTracks ||
			B.Settings.MaxTransitions > Limits::MaxTransitions || B.Settings.Particles.PerTrack > RuntimeBeliefMaxTrackModes ||
			B.VisionInputObservations > Limits::MaxVisionObservations || B.VisionInputTransitions > Limits::MaxVisionTransitions ||
			B.Intake.MaxEvidencePerUpdate > B.Settings.MaxEvidencePerUpdate ||
			B.VisionInputObservations > B.Intake.MaxProducerRowsPerUpdate ||
			(B.HearingPolicy != EBeliefHearingPolicy::Disabled &&
			 Cues > B.Intake.MaxProducerRowsPerUpdate) ||
			B.CoveragePerAudience > B.Settings.Coverage.MaxSamplesPerUpdate || B.MaxPublicationBytes > RuntimeCognitionWire::MaxWireBytes ||
			Beliefs::FBeliefs::MeasurePreparation(B.Settings, KernelBytes) != Beliefs::EBeliefStatus::Ok ||
			Beliefs::FBeliefIntake::MeasurePreparation(B.Intake, IntakeBytes) != Beliefs::EBeliefStatus::Ok)
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
		M.Add(M.Beliefs, Count, KernelBytes + IntakeBytes.ReservedBytes - sizeof(Beliefs::FBeliefIntake));
		M.Add(M.Beliefs, std::uint64_t(Count) * Cues, sizeof(Beliefs::FBeliefIntakeRelease));
		M.Add(M.Beliefs, std::uint64_t(Count) * B.VisionInputObservations, sizeof(Beliefs::FBeliefIntakeVisual));
		M.Add(M.Beliefs, std::uint64_t(Count) * B.CoveragePerAudience, sizeof(Beliefs::FBeliefCoverageSample));
		M.Add(M.Beliefs, B.VisionInputObservations, sizeof(Vision::FVisionObservation));
		M.Add(M.Beliefs, B.VisionInputTransitions, sizeof(Vision::FVisionTransition));
		M.Add(M.Beliefs, Count, sizeof(FRuntimeBeliefAudience));
		const auto Tracks = std::uint64_t(Count) * B.Settings.MaxTracks, Particles = Tracks * B.Settings.Particles.PerTrack,
				   Transitions = std::uint64_t(Count) * B.Settings.MaxTransitions;
		M.Add(M.Beliefs, Tracks, sizeof(FRuntimeBeliefTrackRecord));
		M.Add(M.Beliefs, Particles, sizeof(Beliefs::FBeliefMode) + sizeof(Beliefs::FBeliefReappearance));
		M.Add(M.Beliefs, Transitions, sizeof(FRuntimeBeliefTransition));
		M.Add(M.Beliefs, B.MaxPublicationBytes, 1);
		const auto Worst =
			36ULL + Count * RuntimeCognitionPreparation::WireSize<FRuntimeBeliefAudience>([](auto& W, auto& V) { W.BeliefAudience(V); }) +
			Tracks * RuntimeCognitionPreparation::WireSize<FRuntimeBeliefTrackRecord>([](auto& W, auto& V) { W.TrackRecord(V); }) +
			Particles * 96 +
			Transitions * RuntimeCognitionPreparation::WireSize<FRuntimeBeliefTransition>([](auto& W, auto& V) { W.Transition(V); });
		if (Worst > B.MaxPublicationBytes)
		{
			return ERuntimeStatus::CapacityExceeded;
		}
	}
	if (!M.bGood || M.Common > UINT64_MAX - M.Attention || M.Common + M.Attention > UINT64_MAX - M.Beliefs)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if ((A.bEnabled && M.Common + M.Attention > A.MaxReservedBytes) || (B.bEnabled && M.Common + M.Beliefs > B.MaxReservedBytes))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Out = M.Common + M.Attention + M.Beliefs;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeCognitionState::Prepare(const FRuntimeAttentionConfig& A, const FRuntimeBeliefsConfig& B, std::uint64_t Instance,
											   std::uint64_t Epoch, std::uint32_t N, std::uint32_t D,
											   const RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState>& Catalog,
											   FRuntimeCognitionSeeds Seeds) noexcept
{
	std::uint64_t Bytes = 0;
	const auto Status = Measure(A, B, Bytes);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (!Instance || !Epoch || !N || !D || N > RuntimeCognitionPreparation::MaxClockRate || D > RuntimeCognitionPreparation::MaxClockRate ||
		!RuntimeCognitionPreparation::SeedsValid(Seeds))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (!A.bEnabled && !B.bEnabled)
	{
		Data.reset();
		return ERuntimeStatus::Ready;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimeCognitionData>();
	if (!Candidate)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	auto& V = *Candidate;
	V.A = A;
	V.B = B;
	V.Numerator = N;
	V.Denominator = D;
	V.Seeds = Seeds;
	V.Catalog = Catalog.get();
	const auto Count = A.bEnabled ? A.MaxAudiences : B.MaxAudiences;
	const auto Cues = A.bEnabled ? A.RetainedCuesPerAudience : B.Intake.MaxHearingCues;
	if (!V.Audiences.TryResize(Count))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	if (A.bEnabled && V.Evaluator.BindProfile(A.Profile) != Attention::EAttentionStatus::Ok)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	for (std::size_t I = 0; I < Count; ++I)
	{
		auto Slot = RuntimeSupport::TryMakeUnique<FRuntimeCognitionAudience>();
		if (!Slot)
		{
			return ERuntimeStatus::AllocationFailure;
		}
		if (!Slot->Cues.TryResize(Cues))
		{
			return ERuntimeStatus::AllocationFailure;
		}
		if (A.bEnabled &&
			(Slot->Listener.Prepare(V.Evaluator, {{I + 1, 1}, A.InputPerAudience, A.ReflexPerAudience, A.CognitivePerAudience}).Status !=
				 Attention::EAttentionStatus::Ok ||
			 !Slot->Submit.TryResize(A.InputPerAudience) || !Slot->Reflex.TryResize(A.ReflexPerAudience) ||
			 !Slot->Cognitive.TryResize(A.CognitivePerAudience)))
		{
			return ERuntimeStatus::AllocationFailure;
		}
		if (B.bEnabled &&
			(Slot->Kernel.Prepare(I + 1, B.Settings) != Beliefs::EBeliefStatus::Ok ||
			 Slot->Intake.Prepare({I + 1, I + 1, 1, 0}, B.Intake) != Beliefs::EBeliefStatus::Ok ||
			 Slot->Intake.SetInitialSeeds({Seeds.NextVisionEvidence}) != Beliefs::EBeliefStatus::Ok || !Slot->Released.TryResize(Cues) ||
			 !Slot->Visual.TryResize(B.VisionInputObservations) || !Slot->Coverage.TryResize(B.CoveragePerAudience)))
		{
			return ERuntimeStatus::AllocationFailure;
		}
		V.Audiences[I] = std::move(Slot);
	}
	const bool Hearing = A.bEnabled || (B.bEnabled && B.HearingPolicy == EBeliefHearingPolicy::Immediate);
	if (Hearing && (!V.HearingSources.TryResize(A.HearingInputSources) || !V.HearingGroups.TryResize(A.HearingInputGroups) ||
					!V.HearingReceptions.TryResize(A.HearingInputReceptions)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	if (A.bEnabled &&
		(!V.Admissions.TryResize(Count * Cues) || !V.ReflexOutput.TryResize(std::size_t(Count) * A.ReflexPerAudience) ||
		 !V.CognitiveOutput.TryResize(std::size_t(Count) * A.CognitivePerAudience) || !V.AttentionBytes.TryResize(A.MaxPublicationBytes)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	if (B.bEnabled &&
		(!V.VisionObservations.TryResize(B.VisionInputObservations) || !V.VisionTransitions.TryResize(B.VisionInputTransitions) ||
		 !V.BeliefAudiences.TryResize(Count) || !V.Tracks.TryResize(Count * B.Settings.MaxTracks) ||
		 !V.Modes.TryResize(Count * B.Settings.MaxTracks * B.Settings.Particles.PerTrack) || !V.Reappearances.TryResize(V.Modes.size()) ||
		 !V.Transitions.TryResize(Count * B.Settings.MaxTransitions) || !V.BeliefsBytes.TryResize(B.MaxPublicationBytes)))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	static_cast<void>(Shutdown(Data ? Data->LastTick : 0));
	Data = std::move(Candidate);
	return ERuntimeStatus::Ready;
}
void FRuntimeCognitionState::SetNavigationVisibility(std::uint32_t Prefix) noexcept
{
	if (Data)
	{
		Data->NavigationPrefix = Prefix;
	}
}
FRuntimeCognitionSeeds FRuntimeCognitionState::GetSeeds() const noexcept
{
	if (!Data)
	{
		return {};
	}
	auto S = Data->Seeds;
	if (Data->B.bEnabled)
	{
		for (const auto& P : Data->Audiences)
		{
			S.NextVisionEvidence = (std::max)(S.NextVisionEvidence, P->Intake.GetSeeds().NextVisionOrdinal);
		}
	}
	return S;
}
bool FRuntimeCognitionState::IsPristine() const noexcept
{
	return !Data || Data->bPristine;
}
ERuntimeStatus FRuntimeCognitionState::SetSeeds(FRuntimeCognitionSeeds Seeds) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (!Data->bPristine || !RuntimeCognitionPreparation::SeedsValid(Seeds))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Seeds.NextAudience < Data->Seeds.NextAudience || Seeds.NextCue < Data->Seeds.NextCue ||
		Seeds.NextVisionEvidence < Data->Seeds.NextVisionEvidence)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (Data->B.bEnabled)
	{
		for (const auto& P : Data->Audiences)
		{
			if (P->Intake.SetInitialSeeds({Seeds.NextVisionEvidence}) != Beliefs::EBeliefStatus::Ok)
			{
				return ERuntimeStatus::InvalidTransition;
			}
		}
	}
	Data->Seeds = Seeds;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
