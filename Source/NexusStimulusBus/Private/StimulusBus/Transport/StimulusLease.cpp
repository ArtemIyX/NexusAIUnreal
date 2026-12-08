#include "StimulusBus/Consumer/StimulusLease.h"

#include "StimulusBus/Transport/StimulusRing.h"

#include <utility>

namespace Nexus::StimulusBus
{
FStimulusLease::FStimulusLease() noexcept = default;

FStimulusLease::~FStimulusLease()
{
	Release();
}

FStimulusLease::FStimulusLease(FStimulusLease&& Other) noexcept
	: Ring(std::exchange(Other.Ring, nullptr))
	, Batch(std::exchange(Other.Batch, nullptr))
	, Cursor(Other.Cursor)
{
}

FStimulusLease& FStimulusLease::operator=(FStimulusLease&& Other) noexcept
{
	if (this != &Other)
	{
		Release();
		Ring = std::exchange(Other.Ring, nullptr);
		Batch = std::exchange(Other.Batch, nullptr);
		Cursor = Other.Cursor;
	}
	return *this;
}

void FStimulusLease::Release() noexcept
{
	FStimulusRing* const Owner = std::exchange(Ring, nullptr);
	Batch = nullptr;
	if (Owner != nullptr)
	{
		Owner->Release(Cursor);
	}
}

const FStimulusFrameInfo* FStimulusLease::GetFrame() const noexcept
{
	return Batch != nullptr ? &Batch->Frame : nullptr;
}

std::span<const FStimulusEvent> FStimulusLease::GetEvents() const noexcept
{
	return Batch != nullptr ? std::span<const FStimulusEvent>(Batch->Events) : std::span<const FStimulusEvent>();
}

std::span<const std::byte> FStimulusLease::GetPayload() const noexcept
{
	return Batch != nullptr ? std::span<const std::byte>(Batch->Bytes) : std::span<const std::byte>();
}
std::span<const FAmbientMessage> FStimulusLease::GetAmbient() const noexcept
{
	return Batch != nullptr ? std::span<const FAmbientMessage>(Batch->Ambient) : std::span<const FAmbientMessage>();
}
} // namespace Nexus::StimulusBus
