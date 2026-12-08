#include "StimulusBus/Producer/StimulusLane.h"

#include "StimulusBus/Validation/StimulusValidation.h"

#include <cassert>

namespace Nexus::StimulusBus
{
void FStimulusLane::Prepare(const FStimulusCount InEventLimit, const FStimulusCount InByteLimit)
{
	Rows.reserve(InEventLimit);
	Bytes.reserve(InByteLimit);
	EventLimit = InEventLimit;
	ByteLimit = InByteLimit;
}

void FStimulusLane::Reset() noexcept
{
#ifndef NDEBUG
	AssertIdle();
#endif
	Rows.clear();
	Bytes.clear();
	UnknownCategories = 0;
	Failure = EStimulusStatus::Ok;
}

EStimulusStatus FStimulusLane::Emit(
	const FStimulusInput& Input, const std::span<const std::byte> Payload, const std::int16_t Priority) noexcept
{
	if (Rows.size() >= EventLimit || Payload.size() > ByteLimit - Bytes.size())
	{
		Reject(EStimulusStatus::LaneFull);
		return EStimulusStatus::LaneFull;
	}
	const FStimulusEvent Row{
		Input, static_cast<FStimulusCount>(Bytes.size()), static_cast<FStimulusCount>(Payload.size())};
	if (!Payload.empty())
	{
		Bytes.insert(Bytes.end(), Payload.begin(), Payload.end());
	}
	Rows.push_back({Row, Priority});
	return EStimulusStatus::Ok;
}

void FStimulusLane::Reject(const EStimulusStatus Status) noexcept
{
	// An invalid shape takes precedence over pressure regardless of arrival order.
	if (Failure == EStimulusStatus::Ok || Status == EStimulusStatus::InvalidInput)
	{
		Failure = Status;
	}
}

void FStimulusLane::DropUnknown() noexcept
{
	UnknownCategories = FStimulusValidation::AddSaturating(UnknownCategories, 1);
}

std::span<const std::byte> FStimulusLane::GetPayload(const FStimulusEvent& Event) const noexcept
{
	return std::span<const std::byte>(Bytes).subspan(Event.PayloadOffset, Event.PayloadLength);
}

#ifndef NDEBUG
void FStimulusLane::TakeWriter() noexcept
{
	const bool bIsBusy = WriterActive.test_and_set(std::memory_order_relaxed);
	assert(!bIsBusy);
}

void FStimulusLane::EndWriter() noexcept
{
	WriterActive.clear(std::memory_order_relaxed);
}

void FStimulusLane::AssertIdle() const noexcept
{
	assert(!WriterActive.test(std::memory_order_relaxed));
}
#endif
}
