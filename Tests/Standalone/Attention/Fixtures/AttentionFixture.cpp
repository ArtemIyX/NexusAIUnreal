#include "AttentionFixture.h"

#include "Attention/Data/Structs/AttentionResult.h"

#include <cstdio>

namespace Nexus::Attention::Tests
{
std::array<FAttentionCategory, 3> FAttentionFixture::Categories() noexcept
{
	FAttentionCategory Ordinary;
	Ordinary.Id = OrdinaryId;
	Ordinary.Prior = 0.6;
	Ordinary.HabituationIncrement = 32'768;

	FAttentionCategory Startle;
	Startle.Id = StartleId;
	Startle.Prior = 0.9;
	Startle.bHasStartle = true;
	Startle.StartleThreshold = 0.8;

	FAttentionCategory Curved;
	Curved.Id = CurveId;
	Curved.Snr.Count = 2;
	Curved.Snr.Points[0] = {0.0, 0.0};
	Curved.Snr.Points[1] = {10.0, 1.0};
	Curved.Proximity.Count = 2;
	Curved.Proximity.Points[0] = {0.0, 1.0};
	Curved.Proximity.Points[1] = {100.0, 0.5};
	Curved.Proximity.MissingFactor = 0.4;
	return {Curved, Ordinary, Startle};
}

FAttentionSnapshot FAttentionFixture::Snapshot(const FAttentionTimeUs SimTimeUs) noexcept
{
	FAttentionSnapshot Result;
	Result.Binding = Binding;
	Result.SampleUs = SimTimeUs;
	Result.Heading = Front;
	return Result;
}

FAttentionCue FAttentionFixture::Cue(const std::uint64_t Ordinal) noexcept
{
	FAttentionCue Result;
	Result.Key.Ordinal = Ordinal;
	Result.Category = OrdinaryId;
	Result.Direction = Front;
	return Result;
}

FAttentionProfile FAttentionFixture::Profile(const std::span<const FAttentionCategory> Categories) noexcept
{
	FAttentionProfile Result;
	Result.Categories = Categories;
	return Result;
}

bool FAttentionFixture::Prepare(
	FAttention& Attention, FAttentionListener& Listener, const FAttentionListenerConfig& Config) noexcept
{
	const std::array<FAttentionCategory, 3> Inputs = Categories();
	return Check(Attention.Prepare(Profile(Inputs)) == EAttentionStatus::Ok, "prepare copied profile")
		&& Check(Listener.Prepare(Attention, Config).Status == EAttentionStatus::Ok, "bind listener");
}

bool FAttentionFixture::Check(const bool bIsExpected, const char* const Description) noexcept
{
	if (!bIsExpected)
	{
		std::fprintf(stderr, "FAILED: %s\n", Description);
	}
	return bIsExpected;
}
}
