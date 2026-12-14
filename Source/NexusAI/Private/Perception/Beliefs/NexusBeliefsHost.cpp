#include "Perception/Beliefs/NexusBeliefsHost.h"

#include "BeliefHostStorage.h"
#include "BeliefHostTrace.h"
#include "Beliefs/BeliefUpdate.h"
#include "Perception/Beliefs/BeliefAcousticSample.h"
#include "Perception/Beliefs/BeliefHostFrame.h"
#include "CoreGlobals.h"

#include <utility>

namespace Nexus::Perception
{
using Beliefs::EBeliefStatus;

FNexusBeliefsHost::FNexusBeliefsHost() noexcept = default;
FNexusBeliefsHost::~FNexusBeliefsHost() = default;

EBeliefStatus FNexusBeliefsHost::Prepare(const FBeliefHostSettings& Settings) noexcept
{
	if (!IsInGameThread())
	{
		return EBeliefStatus::InvalidSettings;
	}
	if (Storage
		&& (Settings.Listener.Id != Storage->Settings.Listener.Id
			|| Settings.Listener.Generation <= Storage->Settings.Listener.Generation
			|| Settings.VisionEpoch <= Storage->Settings.VisionEpoch))
	{
		return EBeliefStatus::InvalidSettings;
	}
	std::size_t Bytes = 0;
	const EBeliefStatus Measured = FBeliefHostStorage::Measure(Settings, Bytes);
	if (Measured != EBeliefStatus::Ok)
	{
		return Measured;
	}
	RuntimeSupport::TUnique<FBeliefHostStorage> Candidate = RuntimeSupport::TryMakeUnique<FBeliefHostStorage>();
	if (!Candidate || !Candidate->TryPrepare(Settings, Bytes))
	{
		return EBeliefStatus::AllocationFailure;
	}

	const EBeliefStatus Prepared = Runtime.Prepare(Settings.Audience, Settings.Runtime);
	if (Prepared != EBeliefStatus::Ok)
	{
		return Prepared;
	}
	Candidate->LastAttemptUs = Storage ? Storage->LastAttemptUs : 0;
	Storage = std::move(Candidate);
	return EBeliefStatus::Ok;
}

EBeliefCaptureStatus FNexusBeliefsHost::CaptureHeardSound(const FBeliefAcousticSample& Sample) noexcept
{
	return IsInGameThread() && Storage ? Storage->CaptureHearing(Sample) : EBeliefCaptureStatus::Rejected;
}

bool FNexusBeliefsHost::CancelHearing(const FBeliefAcousticKey& Key) noexcept
{
	return IsInGameThread() && Storage && Storage->CancelHearing(Key);
}

EBeliefStatus FNexusBeliefsHost::Update(const FBeliefHostFrame& Frame) noexcept
{
	NEXUS_BELIEFS_HOST_SCOPE(NexusBeliefsHost_Update);
	if (!IsInGameThread())
	{
		return EBeliefStatus::InvalidEvidence;
	}
	if (!Storage)
	{
		return EBeliefStatus::NotPrepared;
	}
	const EBeliefStatus Staged = Storage->Stage(Frame);
	if (Staged != EBeliefStatus::Ok)
	{
		return Staged;
	}
	const EBeliefStatus Status =
		Runtime.Update({Frame.NowUs, Storage->Batch, Frame.Navigation, Frame.Coverage, Frame.RuntimeTiming});
	if (Status == EBeliefStatus::Ok)
	{
		Storage->Commit(Frame.NowUs);
	}
	else if (Status == EBeliefStatus::CapacityExceeded)
	{
		++Storage->Counters.CapacityFailures;
	}
	return Status;
}

FBeliefHostCounters FNexusBeliefsHost::GetCounters() const noexcept
{
	return Storage ? Storage->Counters : FBeliefHostCounters{};
}
}
