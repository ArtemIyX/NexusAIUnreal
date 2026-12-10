#include "AttentionListenerStorage.h"

#include <array>
#include <bit>
#include <cstdint>

namespace Nexus::Attention
{
class FAttentionDigest
{
public:
	explicit FAttentionDigest(const FAttentionBinding& Binding) noexcept;
	void Add(std::uint64_t Word) noexcept;
	void Add(const FAttentionBucket& Bucket) noexcept;
	void Add(const FAttentionReflex& Entry) noexcept;
	void Add(const FAttentionCognitive& Entry) noexcept;
	[[nodiscard]] std::uint64_t Get() const noexcept;

private:
	static constexpr std::uint64_t Offset = 14695981039346656037ULL;
	static constexpr std::uint64_t Prime = 1099511628211ULL;

	std::uint64_t Value = Offset;
};

FAttentionDigest::FAttentionDigest(const FAttentionBinding& Binding) noexcept
{
	Add(Binding.Listener.Id);
	Add(Binding.Listener.Generation);
	Add(Binding.ProfileRevision);
}

void FAttentionDigest::Add(const std::uint64_t Word) noexcept
{
	Value = (Value ^ Word) * Prime;
}

void FAttentionDigest::Add(const FAttentionBucket& Bucket) noexcept
{
	Add(Bucket.LastStimulationUs);
	Add(Bucket.Level);
}

void FAttentionDigest::Add(const FAttentionReflex& Entry) noexcept
{
	Add(FAttentionCognitive{Entry.Listener, Entry.Cue, Entry.ArrivalUs, Entry.ReadyUs, Entry.Band, Entry.Salience});
	Add(static_cast<std::uint64_t>(Entry.Quadrant));
	Add(static_cast<std::uint64_t>(Entry.bMayInterrupt));
}

void FAttentionDigest::Add(const FAttentionCognitive& Entry) noexcept
{
	Add(static_cast<std::uint64_t>(Entry.Cue.Modality));
	Add(Entry.Cue.Ordinal);
	Add(Entry.ArrivalUs);
	Add(Entry.ReadyUs);
	Add(static_cast<std::uint64_t>(Entry.Band));
	for (const std::uint8_t Byte : std::bit_cast<std::array<std::uint8_t, sizeof(double)>>(Entry.Salience))
	{
		Add(Byte);
	}
}

std::uint64_t FAttentionDigest::Get() const noexcept
{
	return Value;
}

std::uint64_t FAttentionListenerStorage::GetStateDigest() const noexcept
{
	FAttentionDigest Digest{Binding};
	Digest.Add(ClockUs);
	Digest.Add(LastSubmitUs);
	Digest.Add(static_cast<std::uint64_t>(bHasSubmitted));
	for (const FAttentionBucket& Bucket : Buckets)
	{
		Digest.Add(Bucket);
	}
	Digest.Add(Reflex.size());
	for (const FAttentionReflex& Entry : Reflex)
	{
		Digest.Add(Entry);
	}
	Digest.Add(Cognitive.size());
	for (const FAttentionCognitive& Entry : Cognitive)
	{
		Digest.Add(Entry);
	}
	return Digest.Get();
}
}
