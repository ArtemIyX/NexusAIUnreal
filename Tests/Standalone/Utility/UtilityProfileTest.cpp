#include "UtilityProfileFixture.h"

#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Utility/Profile/UtilityProfileCodec.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace Nexus::Utility::Tests
{
class FUtilityProfileTest
{
public:
	[[nodiscard]] static bool CheckDeterminism();
	[[nodiscard]] static bool CheckInvalid();
	[[nodiscard]] static bool CheckFaults();

private:
	using FAllocation = RuntimeSupport::FFallibleAllocation;

	[[nodiscard]] static bool CheckLoadFaults(const FUtilityCookedLease& Existing,
		const FUtilityCookedLease& Replacement);
	[[nodiscard]] static bool SameBytes(const FUtilityCookedProfile& First, const FUtilityCookedProfile& Second);
};

bool FUtilityProfileTest::CheckDeterminism()
{
	FUtilityProfileFixture Fixture;
	FUtilityCookedLease First;
	FUtilityCookedLease Second;
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), First))
	{
		return false;
	}
	std::reverse(Fixture.Facts.begin(), Fixture.Facts.end());
	std::reverse(Fixture.Buckets.begin(), Fixture.Buckets.end());
	std::swap(Fixture.Options[0].Clauses[0], Fixture.Options[0].Clauses[1]);
	std::reverse(Fixture.Options.begin(), Fixture.Options.end());
	Fixture.Settings.SwitchMargin = -0.0F;
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), Second) || !SameBytes(*First, *Second))
	{
		return false;
	}

	FUtilityCookedLease Loaded;
	if (FUtilityProfileCodec::Load(First->GetBytes(), Loaded) || !SameBytes(*First, *Loaded)
		|| Loaded->GetRevision() != First->GetRevision() || Loaded->GetSchemaFingerprint() != First->GetSchemaFingerprint()
		|| Loaded->GetOptions().front().Id != 75 || Loaded->GetOptions().front().Clauses[0].FactId != 11)
	{
		return false;
	}

	Fixture.Options[1].Weight = 0.5F;
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), Second) || SameBytes(*First, *Second)
		|| Second->GetSchemaFingerprint() != First->GetSchemaFingerprint()
		|| Second->GetRevision() == First->GetRevision())
	{
		return false;
	}
	Fixture.Facts[1].DefaultValue = 0.5F;
	return !FUtilityProfileCodec::Cook(Fixture.Definition(), Second)
		&& Second->GetSchemaFingerprint() != First->GetSchemaFingerprint()
		&& First->GetFacts().front().DefaultValue == 0.25
		&& Second->GetSettings().LayoutHash == First->GetSettings().LayoutHash;
}

bool FUtilityProfileTest::CheckInvalid()
{
	FUtilityProfileFixture Fixture;
	FUtilityCookedLease Active;
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), Active))
	{
		return false;
	}
	const FUtilityCookedProfile* Original = Active.get();
	Fixture.Options[0].Considerations[0].FactId = 14;
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), Active).Status != EUtilityProfileStatus::InvalidConsideration
		|| Active.get() != Original)
	{
		return false;
	}
	Fixture.Options[0].Considerations[0].FactId = 11;
	Fixture.Options[1].CooldownTicks = 1;
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), Active).Status != EUtilityProfileStatus::InvalidFallback
		|| Active.get() != Original)
	{
		return false;
	}

	const std::span<const std::byte> Bytes = Active->GetBytes();
	const std::size_t Before = FAllocation::AllocationAttempts();
	for (FUtilityIndex Length = 0; Length < Bytes.size(); ++Length)
	{
		if (!FUtilityProfileCodec::Load(Bytes.first(Length), Active) || Active.get() != Original)
		{
			return false;
		}
	}
	if (Before != FAllocation::AllocationAttempts())
	{
		return false;
	}
	std::vector<std::byte> Invalid(Bytes.begin(), Bytes.end());
	constexpr FUtilityIndex VersionOffset = sizeof(std::uint32_t);
	Invalid[VersionOffset] ^= std::byte{1};
	if (FUtilityProfileCodec::Load(Invalid, Active).Status != EUtilityProfileStatus::InvalidHeader
		|| Active.get() != Original)
	{
		return false;
	}
	Invalid[VersionOffset] = Bytes[VersionOffset];
	Invalid.push_back(std::byte{});
	return FUtilityProfileCodec::Load(Invalid, Active).Status == EUtilityProfileStatus::InvalidBytes
		&& Active.get() == Original && FAllocation::AllocationAttempts() == Before;
}

bool FUtilityProfileTest::CheckFaults()
{
	FUtilityProfileFixture Fixture;
	FUtilityCookedLease Existing;
	FUtilityCookedLease Replacement;
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), Existing))
	{
		return false;
	}
	Fixture.Options[0].Weight = 0.625F;
	const std::size_t Before = FAllocation::AllocationAttempts();
	if (FUtilityProfileCodec::Cook(Fixture.Definition(), Replacement))
	{
		return false;
	}
	const std::size_t CookAllocations = FAllocation::AllocationAttempts() - Before;
	for (std::size_t Index = 0; Index < CookAllocations; ++Index)
	{
		const RuntimeSupport::FAllocationFailureScope Failure(Index);
		FUtilityCookedLease Published = Existing;
		if (FUtilityProfileCodec::Cook(Fixture.Definition(), Published).Status != EUtilityProfileStatus::AllocationFailure
			|| Published.get() != Existing.get())
		{
			return false;
		}
	}
	std::printf("Injected and recovered from %zu cook allocation failures\n", CookAllocations);
	return CookAllocations > 0 && CheckLoadFaults(Existing, Replacement);
}

bool FUtilityProfileTest::CheckLoadFaults(const FUtilityCookedLease& Existing, const FUtilityCookedLease& Replacement)
{
	FUtilityCookedLease Published;
	const std::size_t Before = FAllocation::AllocationAttempts();
	if (FUtilityProfileCodec::Load(Replacement->GetBytes(), Published))
	{
		return false;
	}
	const std::size_t LoadAllocations = FAllocation::AllocationAttempts() - Before;
	for (std::size_t Index = 0; Index < LoadAllocations; ++Index)
	{
		const RuntimeSupport::FAllocationFailureScope Failure(Index);
		Published = Existing;
		if (FUtilityProfileCodec::Load(Replacement->GetBytes(), Published).Status != EUtilityProfileStatus::AllocationFailure
			|| Published.get() != Existing.get())
		{
			return false;
		}
	}
	std::printf("Injected and recovered from %zu load allocation failures\n", LoadAllocations);
	return LoadAllocations > 0 && !FUtilityProfileCodec::Load(Replacement->GetBytes(), Published)
		&& SameBytes(*Replacement, *Published) && !SameBytes(*Existing, *Published);
}

bool FUtilityProfileTest::SameBytes(const FUtilityCookedProfile& First, const FUtilityCookedProfile& Second)
{
	return std::ranges::equal(First.GetBytes(), Second.GetBytes());
}
}

int main()
{
	using FTest = Nexus::Utility::Tests::FUtilityProfileTest;
	if (!FTest::CheckDeterminism() || !FTest::CheckInvalid() || !FTest::CheckFaults())
	{
		std::fputs("Cooked Utility profile determinism or recovery failed\n", stderr);
		return 1;
	}
	return 0;
}
