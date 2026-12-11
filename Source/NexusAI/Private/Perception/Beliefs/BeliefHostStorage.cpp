#include "BeliefHostStorage.h"

#include "BeliefHostTrace.h"

#include "Attention/Data/Structs/AttentionCognitive.h"
#include "Beliefs/Beliefs.h"
#include "Perception/Beliefs/BeliefHostFrame.h"

#include <array>

namespace Nexus::Perception
{
using Beliefs::EBeliefStatus;
using Beliefs::FBeliefTimeUs;

EBeliefStatus FBeliefHostStorage::Measure(const FBeliefHostSettings& Settings, std::size_t& OutBytes) noexcept
{
	constexpr std::size_t MaxRetainedRows = 4096;
	constexpr std::size_t MaxScanRows = 32768;
	if (Settings.Audience == 0 || Settings.Listener.Id == 0 || Settings.Listener.Generation == 0
		|| Settings.VisionEpoch == 0 || Settings.MaxHearingCues == 0 || Settings.MaxHearingCues > MaxRetainedRows
		|| Settings.MaxVisionRoutes == 0 || Settings.MaxVisionRoutes > MaxRetainedRows
		|| Settings.MaxProducerRowsPerFrame == 0 || Settings.MaxProducerRowsPerFrame > MaxScanRows)
	{
		return EBeliefStatus::InvalidSettings;
	}
	std::size_t RuntimeBytes = 0;
	const EBeliefStatus RuntimeStatus = Beliefs::FBeliefs::MeasurePreparation(Settings.Runtime, RuntimeBytes);
	if (RuntimeStatus != EBeliefStatus::Ok)
	{
		return RuntimeStatus;
	}
	if (Settings.MaxPreparedBytes < sizeof(FBeliefHostStorage)
		|| RuntimeBytes > Settings.MaxPreparedBytes - sizeof(FBeliefHostStorage))
	{
		return EBeliefStatus::CapacityExceeded;
	}

	const std::array<std::size_t, 3> Counts{
		Settings.MaxHearingCues, Settings.MaxVisionRoutes, Settings.Runtime.MaxEvidencePerUpdate};
	constexpr std::size_t VisualBuffers = 3;
	const std::array<std::size_t, Counts.size()> Strides{
		sizeof(FBeliefPendingHearing), VisualBuffers * sizeof(FBeliefPendingVision), sizeof(Beliefs::FBeliefEvidence)};
	std::size_t Available = Settings.MaxPreparedBytes - sizeof(FBeliefHostStorage) - RuntimeBytes;
	for (std::size_t Index = 0; Index < Counts.size(); ++Index)
	{
		if (Counts[Index] > Available / Strides[Index])
		{
			return EBeliefStatus::CapacityExceeded;
		}
		Available -= Counts[Index] * Strides[Index];
	}
	OutBytes = Settings.MaxPreparedBytes - Available;
	return EBeliefStatus::Ok;
}

bool FBeliefHostStorage::TryPrepare(const FBeliefHostSettings& Config, const std::size_t Bytes) noexcept
{
	if (!HearingCues.TryReserve(Config.MaxHearingCues) || !VisionRoutes.TryReserve(Config.MaxVisionRoutes)
		|| !CandidateVision.TryReserve(Config.MaxVisionRoutes) || !VisualInput.TryReserve(Config.MaxVisionRoutes)
		|| !Batch.TryReserve(Config.Runtime.MaxEvidencePerUpdate))
	{
		return false;
	}
	Settings = Config;
	Counters.PreparedBytes = Bytes;
	return true;
}

EBeliefStatus FBeliefHostStorage::Stage(const FBeliefHostFrame& Frame) noexcept
{
	NEXUS_BELIEFS_HOST_SCOPE(NexusBeliefsHost_Stage);
	if (Frame.NowUs < LastAttemptUs)
	{
		return EBeliefStatus::ClockRewind;
	}
	if (Frame.Observations.size() > Settings.MaxProducerRowsPerFrame
		|| Frame.Released.size() > Settings.MaxProducerRowsPerFrame)
	{
		++Counters.CapacityFailures;
		return EBeliefStatus::CapacityExceeded;
	}

	if (!Frame.Observations.empty() && Frame.VisionEpoch != Settings.VisionEpoch)
	{
		return EBeliefStatus::InvalidEvidence;
	}
	const EBeliefStatus VisionStatus = StageVision(Frame);
	if (VisionStatus == EBeliefStatus::InvalidEvidence)
	{
		return VisionStatus;
	}
	LastAttemptUs = Frame.NowUs;
	PruneHearing(Frame.NowUs);
	for (const Attention::FAttentionCognitive& Release : Frame.Released)
	{
		MarkReleased(Release, Frame.NowUs);
	}
	Batch.clear();
	if (VisionStatus != EBeliefStatus::Ok)
	{
		++Counters.CapacityFailures;
		return VisionStatus;
	}
	AppendReadyHearing(Frame.NowUs);
	AppendReadyVision();
	return EBeliefStatus::Ok;
}

void FBeliefHostStorage::Commit(const FBeliefTimeUs NowUs) noexcept
{
	NEXUS_BELIEFS_HOST_SCOPE(NexusBeliefsHost_Commit);
	std::size_t Remaining = Batch.size();
	for (FBeliefPendingHearing& Pending : HearingCues)
	{
		if (Remaining != 0 && !Pending.bIsClosed && Pending.ReleasedUs && *Pending.ReleasedUs <= NowUs)
		{
			Pending.bIsClosed = true;
			--Remaining;
		}
	}
	for (FBeliefPendingVision& Pending : VisionRoutes)
	{
		if (Remaining != 0 && !Pending.bIsDelivered)
		{
			Pending.bIsDelivered = true;
			--Remaining;
		}
	}
}

bool FBeliefHostStorage::Expired(const FBeliefTimeUs SampleUs, const FBeliefTimeUs NowUs) const noexcept
{
	return SampleUs <= NowUs && NowUs - SampleUs > Settings.Runtime.MaxLatenessUs;
}
}
