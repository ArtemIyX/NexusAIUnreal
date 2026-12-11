#include "StimulusBus/Producer/StimulusLane.h"

#include "StimulusBus/Validation/StimulusValidation.h"

namespace Nexus::StimulusBus
{
bool FStimulusLane::Prepare(const FStimulusCount InEventLimit, const FStimulusCount InByteLimit) noexcept
{
	if (!Rows.TryReserve(InEventLimit) || !Bytes.TryReserve(InByteLimit))
	{
		return false;
	}
	EventLimit = InEventLimit;
	ByteLimit = InByteLimit;
	return true;
}

void FStimulusLane::Reset() noexcept
{
#if NEXUS_CHECKS_ENABLED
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

#if NEXUS_CHECKS_ENABLED
void FStimulusLane::TakeWriter() noexcept
{
	const bool bIsBusy = WriterActive.test_and_set(std::memory_order_relaxed);
	NEXUS_CHECKF(!bIsBusy, "A stimulus lane already has an active writer");
}

void FStimulusLane::EndWriter() noexcept
{
	WriterActive.clear(std::memory_order_relaxed);
}

void FStimulusLane::AssertIdle() const noexcept
{
	NEXUS_CHECKF(!WriterActive.test(std::memory_order_relaxed), "A stimulus lane must be idle");
}
#endif
}
