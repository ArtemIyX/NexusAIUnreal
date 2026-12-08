#include "StimulusBus/Frame/StimulusBusState.h"

namespace Nexus::StimulusBus
{
EStimulusStatus FStimulusBusState::TryPublish() noexcept
{
	if (Mode != EStimulusFrameState::Sealed)
	{
		return EStimulusStatus::WrongState;
	}
	const EStimulusStatus Status = Ring.TryPublish(Sealed);
	if (Status == EStimulusStatus::Ok)
	{
		FinishFrame();
	}
	return Status;
}

EStimulusStatus FStimulusBusState::TryAcquireNext(FStimulusLease& OutLease) noexcept
{
	return Ring.TryAcquireNext(OutLease);
}

bool FStimulusBusState::CanReinitialize() const noexcept
{
	return Mode == EStimulusFrameState::Idle && Ring.IsQuiescentAndEmpty();
}
} // namespace Nexus::StimulusBus
