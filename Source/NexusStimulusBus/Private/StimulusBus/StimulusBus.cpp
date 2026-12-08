#include "StimulusBus/StimulusBus.h"

#include "StimulusBus/Frame/StimulusBusState.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"

#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace Nexus::StimulusBus
{
static_assert(std::is_standard_layout_v<FStimulusEvent> && std::is_trivially_copyable_v<FStimulusEvent>);

FStimulusBus::FStimulusBus() noexcept = default;

FStimulusBus::~FStimulusBus() = default;

EStimulusStatus FStimulusBus::Initialize(
	const FStimulusBusConfig& Config, const std::span<const FStimulusCategory> Categories) noexcept
{
	if (State && !State->CanReinitialize())
	{
		return EStimulusStatus::WrongState;
	}
	if (!FStimulusBusState::IsConfigValid(Config, Categories))
	{
		return EStimulusStatus::InvalidConfig;
	}
	try
	{
		std::unique_ptr<FStimulusBusState> Candidate = std::make_unique<FStimulusBusState>();
		const EStimulusStatus Status = Candidate->Prepare(Config, Categories);
		if (Status == EStimulusStatus::Ok)
		{
			State = std::move(Candidate);
		}
		return Status;
	}
	catch (const std::bad_alloc&)
	{
		return EStimulusStatus::AllocationFailure;
	}
	catch (const std::length_error&)
	{
		return EStimulusStatus::InvalidConfig;
	}
}

EStimulusStatus FStimulusBus::BeginFrame(const FStimulusFrameId Id, const FStimulusTime PublicationTimeUs) noexcept
{
	return State ? State->BeginFrame(Id, PublicationTimeUs) : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBus::TryEmit(
	const FStimulusLaneId Lane, const FStimulusInput& Input, const std::span<const std::byte> Payload) noexcept
{
	return State ? State->Emit(Lane, Input, Payload) : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBus::TryEmitAmbient(const FAmbientMessage& Message) noexcept
{
	return State ? State->EmitAmbient(Message) : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBus::TryReplaceAmbient(const FAmbientReplacement& Replacement) noexcept
{
	return State ? State->ReplaceAmbient(Replacement) : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBus::SealFrame() noexcept
{
	return State ? State->SealFrame() : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBus::TryPublish() noexcept
{
	return State ? State->TryPublish() : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBus::TryAcquireNext(FStimulusLease& OutLease) noexcept
{
	return State ? State->TryAcquireNext(OutLease) : EStimulusStatus::WrongState;
}

FStimulusConsumer FStimulusBus::GetConsumer() noexcept
{
	return FStimulusConsumer(*this);
}

EStimulusStatus FStimulusBus::DiscardFrame() noexcept
{
	return State ? State->DiscardFrame() : EStimulusStatus::WrongState;
}
} // namespace Nexus::StimulusBus
