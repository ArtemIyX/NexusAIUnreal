#include "StimulusBus/Frame/StimulusBusState.h"

#include "StimulusBus/Validation/StimulusValidation.h"
#include "StimulusBus/StimulusBusInsights.h"

#include <algorithm>

namespace Nexus::StimulusBus
{
EStimulusStatus FStimulusBusState::SealFrame() noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_Seal);
	if (Mode != EStimulusFrameState::Open)
	{
		return EStimulusStatus::WrongState;
	}
	const EStimulusStatus Result = BuildSealedBatch();
	Mode = Result == EStimulusStatus::Ok ? EStimulusFrameState::Sealed : EStimulusFrameState::Rejected;
	if (Result != EStimulusStatus::Ok)
	{
		RejectedFrames = FStimulusValidation::AddSaturating(RejectedFrames, 1);
	}
	return Result;
}

EStimulusStatus FStimulusBusState::BuildSealedBatch() noexcept
{
	const EStimulusStatus LaneStatus = ValidateLanes();
	if (LaneStatus != EStimulusStatus::Ok)
	{
		return LaneStatus;
	}
	const EStimulusStatus CandidateStatus = CollectCandidates();
	if (CandidateStatus != EStimulusStatus::Ok)
	{
		return CandidateStatus;
	}

	const EStimulusStatus AmbientStatus = SealAmbient();
	if (AmbientStatus != EStimulusStatus::Ok)
	{
		return AmbientStatus;
	}
	if (!DoAllCandidatesFit())
	{
		SelectCandidates();
	}
	PackEvents();
	return EStimulusStatus::Ok;
}

EStimulusStatus FStimulusBusState::ValidateLanes() const noexcept
{
	bool bHasInvalidInput =
		InvalidLane.load(std::memory_order_relaxed) || AmbientFailure == EStimulusStatus::InvalidInput;
	bool bHasPressure = false;
	for (FStimulusLaneId Lane = 0; Lane < Config.WriterLanes; ++Lane)
	{
#if NEXUS_CHECKS_ENABLED
		Lanes[Lane].AssertIdle();
#endif
		const EStimulusStatus Status = Lanes[Lane].GetFailure();
		bHasInvalidInput = bHasInvalidInput || Status == EStimulusStatus::InvalidInput;
		bHasPressure = bHasPressure || Status == EStimulusStatus::LaneFull;
	}
	if (bHasInvalidInput)
	{
		return EStimulusStatus::InvalidInput;
	}
	return bHasPressure ? EStimulusStatus::LaneFull : AmbientFailure;
}

EStimulusStatus FStimulusBusState::CollectCandidates() noexcept
{
	{
		NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_Collect);
		FStimulusFrameStats& Stats = Sealed.Frame.Stats;
		for (FStimulusLaneId LaneIndex = 0; LaneIndex < Config.WriterLanes; ++LaneIndex)
		{
			const FStimulusLane& Lane = Lanes[LaneIndex];
			const std::span<const FStimulusLaneRow> Rows = Lane.GetRows();
			if (Rows.size() > Config.CandidateEvents - Candidates.size())
			{
				return EStimulusStatus::CandidateLimit;
			}

			Stats.UnknownCategories =
				FStimulusValidation::AddSaturating(Stats.UnknownCategories, Lane.GetUnknownCategories());
			for (const FStimulusLaneRow& Row : Rows)
			{
				Candidates.push_back({&Lane, &Row});
				Stats.RepresentedInputs =
					FStimulusValidation::AddSaturating(Stats.RepresentedInputs, Row.Event.Input.Count);
			}
		}
		Stats.Candidates = static_cast<FStimulusCount>(Candidates.size());
	}
	{
		NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_ChronologicalSort);
		std::sort(Candidates.begin(), Candidates.end(), IsEarlier);
	}
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_DuplicateScan);
	for (std::size_t Index = 1; Index < Candidates.size(); ++Index)
	{
		if (Candidates[Index - 1].Row->Event.Input.Key == Candidates[Index].Row->Event.Input.Key)
		{
			return EStimulusStatus::DuplicateKey;
		}
	}
	return EStimulusStatus::Ok;
}

bool FStimulusBusState::IsEarlier(const FStimulusCandidate& Left, const FStimulusCandidate& Right) noexcept
{
	return Left.Row->Event.Input.Key < Right.Row->Event.Input.Key;
}

bool FStimulusBusState::DoAllCandidatesFit() const noexcept
{
	if (Candidates.size() > Config.OutputEvents)
	{
		return false;
	}
	std::size_t RemainingBytes = Config.OutputBytes;
	for (FStimulusLaneId Lane = 0; Lane < Config.WriterLanes; ++Lane)
	{
		const std::size_t LaneBytes = Lanes[Lane].GetPayloadSize();
		if (LaneBytes > RemainingBytes)
		{
			return false;
		}
		RemainingBytes -= LaneBytes;
	}
	return true;
}

void FStimulusBusState::PackEvents() noexcept
{
	NEXUSSTIMULUSBUS_CPU_SCOPE(NexusStimulusBus_Pack);
	for (const FStimulusCandidate& Candidate : Candidates)
	{
		FStimulusEvent Event = Candidate.Row->Event;
		const std::span<const std::byte> Payload = Candidate.Lane->GetPayload(Event);
		Event.PayloadOffset = static_cast<FStimulusCount>(Sealed.Bytes.size());
		if (!Payload.empty())
		{
			Sealed.Bytes.insert(Sealed.Bytes.end(), Payload.begin(), Payload.end());
		}
		Sealed.Events.push_back(Event);
	}
}
}
