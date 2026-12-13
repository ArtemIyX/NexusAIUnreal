#include "RuntimeBlackboardProjectionState.h"
#include "RuntimeBlackboardState.h"
#include "RuntimePerceptionConditions.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "NexusRuntimeSupport/NexusDiagnostics.h"
#include <bit>
#include <cmath>
#include <limits>
#include <tuple>

namespace Nexus::AIRuntime
{
ERuntimeStatus FRuntimeBlackboardProjectionState::Measure(const FRuntimeConfig& Config, std::uint64_t& Out) noexcept
{
	if (!Config.Blackboard.bEnabled || !Config.BlackboardBindings || !Config.BlackboardBindings->HasBeliefsProjection()) { Out = 0; return ERuntimeStatus::Ready; }
	if (!Config.Beliefs.bEnabled) { return ERuntimeStatus::InvalidConfiguration; }
	const auto Maximum = static_cast<std::uint64_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	std::uint64_t Total = 0;
	const auto Add = [&](std::uint64_t Count, std::uint64_t Size)
	{
		if (Count > (Maximum - Total) / Size) { return false; }
		Total += Count * Size; return true;
	};
	const std::uint64_t Audiences = Config.Beliefs.MaxAudiences;
	if (Audiences && Config.Beliefs.Settings.MaxTracks > Maximum / Audiences) { return ERuntimeStatus::CapacityExceeded; }
	const auto Tracks = Audiences * Config.Beliefs.Settings.MaxTracks;
	if (Tracks && Config.Beliefs.Settings.Particles.PerTrack > Maximum / Tracks) { return ERuntimeStatus::CapacityExceeded; }
	const auto Modes = Tracks * Config.Beliefs.Settings.Particles.PerTrack;
	if (Audiences && Config.Beliefs.Settings.MaxTransitions > Maximum / Audiences) { return ERuntimeStatus::CapacityExceeded; }
	const auto Transitions = Audiences * Config.Beliefs.Settings.MaxTransitions;
	if (!Add(Audiences, sizeof(FRuntimeBeliefAudience)) || !Add(Tracks, sizeof(FRuntimeBeliefTrackRecord))
		|| !Add(Modes, sizeof(Beliefs::FBeliefMode)) || !Add(Modes, sizeof(Beliefs::FBeliefReappearance))
		|| !Add(Transitions, sizeof(FRuntimeBeliefTransition))) { return ERuntimeStatus::CapacityExceeded; }
	Out = Total; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeBlackboardProjectionState::Prepare(const FRuntimeConfig& Config) noexcept
{
	std::uint64_t Bytes = 0; const auto Status = Measure(Config, Bytes);
	if (Status != ERuntimeStatus::Ready || !Bytes) { return Status; }
	const auto AudienceCount = Config.Beliefs.MaxAudiences; const auto TrackCount = AudienceCount * Config.Beliefs.Settings.MaxTracks;
	const auto ModeCount = TrackCount * Config.Beliefs.Settings.Particles.PerTrack;
	if (!Audiences.TryResize(AudienceCount) || !Tracks.TryResize(TrackCount) || !Modes.TryResize(ModeCount)
		|| !Reappearances.TryResize(ModeCount) || !Transitions.TryResize(AudienceCount * Config.Beliefs.Settings.MaxTransitions)) { return ERuntimeStatus::AllocationFailure; }
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeBlackboardProjectionState::Apply(FStageContext& Context, FRuntimeBlackboardState& State,
	const FRuntimeBlackboardBindingsLease& Bindings) noexcept
{
	if (!Bindings || !Bindings->HasBeliefsProjection()) { return ERuntimeStatus::Ready; }
	FRuntimeBeliefsFrame Frame; FStageReadView Read;
	const bool Current = Context.Read(BeliefsStageId, Read) == ERuntimeStatus::Ready && Read.Publication.Tick == Context.Tick();
	if (Current && DecodeBeliefsFrame(Read.Bytes, {Audiences, Tracks, Modes, Reappearances, Transitions}, Frame) != ERuntimeStatus::Ready)
	{
		NEXUS_ENSURE_MSGF(false, "Prepared Beliefs projection frame failed decoding");
		return ERuntimeStatus::AdmissionFailure;
	}
	for (const auto& Template : Bindings->GetTemplates())
	{
		if (Template.Kind != ERuntimeBlackboardBindingKind::BeliefsProjection) { continue; }
		FRuntimeBoardKey Board; ConditionVM::FConditionBundleLease Bundle;
		if (State.ResolveBoard(Template.Source, Template.AgentId, Template.BoardId, Template.BoardKind, Board, Bundle) != EBlackboardDisposition::Ready) { continue; }
		if (!Bundle || Bundle->GetKey() != Template.Bundle) { continue; }
		const FRuntimeBeliefAudience* Audience = nullptr; const FRuntimeBeliefTrackRecord* Selected = nullptr;
		if (Current && Frame.Tick == Context.Tick())
		{
			for (const auto& Value : Frame.Audiences) { if (Value.Key.Source == Template.Source && Value.Key.Id == Template.AudienceId) { Audience = &Value; break; } }
			if (Audience)
			{
				for (const auto& Track : Frame.Tracks)
				{
					if (Track.Audience != Audience->Key || Track.Track.State == Beliefs::EBeliefTrackState::None || Track.Track.State == Beliefs::EBeliefTrackState::Stale
						|| !std::isfinite(Track.Track.Confidence)) { continue; }
					if (!Selected || Track.Track.Confidence > Selected->Track.Confidence
						|| (Track.Track.Confidence == Selected->Track.Confidence && std::tie(Track.Track.Handle.Slot, Track.Track.Handle.Generation)
							< std::tie(Selected->Track.Handle.Slot, Selected->Track.Handle.Generation))) { Selected = &Track; }
				}
			}
		}
		std::array<FRuntimeBoardFieldValue, BlackboardMaxFields> Writes;
		for (std::size_t Index = 0; Index < Template.Rows.size(); ++Index)
		{
			const auto& Row = Template.Rows[Index]; auto& Write = Writes[Index]; Write = {Row.Field, {Row.Type, Row.UnavailableBits}};
			if (Selected)
			{
				switch (Row.Projection)
				{
					case ERuntimeBeliefBoardProjection::Available: Write.Value.Bits = 1; break;
					case ERuntimeBeliefBoardProjection::Confidence: Write.Value.Bits = std::bit_cast<std::uint32_t>(static_cast<float>(Selected->Track.Confidence)); break;
					case ERuntimeBeliefBoardProjection::TrackState: Write.Value.Bits = static_cast<std::uint32_t>(Selected->Track.State); break;
				}
			}
		}
		const auto Applied = State.ApplyProjectionWrites(BeliefsBlackboardProducerId, Board, Template.Bundle, std::span{Writes}.first(Template.Rows.size()));
		NEXUS_ENSURE_MSGF(Applied == EBlackboardDisposition::Ready, "Prepared authoritative projection write failed");
		if (Applied != EBlackboardDisposition::Ready) { return ERuntimeStatus::AdmissionFailure; }
	}
	return ERuntimeStatus::Ready;
}
}
