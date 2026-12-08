#include "StimulusBus/Producer/StimulusBurstCoalescer.h"

#include "StimulusBus/Producer/StimulusBurstState.h"

#include <new>
#include <stdexcept>
#include <utility>

namespace Nexus::StimulusBus
{
FStimulusBurstCoalescer::FStimulusBurstCoalescer() noexcept = default;

FStimulusBurstCoalescer::~FStimulusBurstCoalescer() = default;

EStimulusStatus FStimulusBurstCoalescer::Initialize(
	const FStimulusBurstConfig& Config, const std::span<const FStimulusBurstCategory> Categories) noexcept
{
	if (State && !State->IsEmpty())
	{
		return EStimulusStatus::WrongState;
	}
	if (!FStimulusBurstState::IsConfigValid(Config, Categories))
	{
		return EStimulusStatus::InvalidConfig;
	}
	try
	{
		std::unique_ptr<FStimulusBurstState> Candidate = std::make_unique<FStimulusBurstState>();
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

EStimulusStatus FStimulusBurstCoalescer::TrySubmit(const FStimulusInput& Input) noexcept
{
	return State ? State->Submit(Input) : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBurstCoalescer::TryFlush(const FStimulusTime WatermarkUs) noexcept
{
	return State ? State->Flush(WatermarkUs) : EStimulusStatus::WrongState;
}

EStimulusStatus FStimulusBurstCoalescer::TryFinish() noexcept
{
	return State ? State->Finish() : EStimulusStatus::WrongState;
}

std::span<const FStimulusInput> FStimulusBurstCoalescer::GetPending() const noexcept
{
	return State ? State->GetPending() : std::span<const FStimulusInput>();
}

EStimulusStatus FStimulusBurstCoalescer::ConsumePending(const std::size_t Count) noexcept
{
	return State ? State->ConsumePending(Count) : EStimulusStatus::WrongState;
}

std::uint64_t FStimulusBurstCoalescer::GetCountSplits() const noexcept
{
	return State ? State->GetCountSplits() : 0;
}
} // namespace Nexus::StimulusBus
