#include "SpatialQueryTestScene.h"
#include "Spatial/SpatialCookedQuery.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>

namespace Nexus::Spatial::Tests
{
class FSpatialCookedQueryTest
{
public:
	[[nodiscard]] static bool Run() noexcept;

private:
	[[nodiscard]] static FSpatialQueryDefinition Author() noexcept;
	[[nodiscard]] static bool MatchesGolden(const FSpatialCookedQuery& Query) noexcept;
	[[nodiscard]] static bool RejectsBadPayload(const FSpatialCookedQueryLease& Original) noexcept;
	[[nodiscard]] static bool MatchesEvaluation(const FSpatialCookedQuery& Query) noexcept;

	static constexpr std::string_view Golden =
		"4e5351540100000079050000000000000001400002000400500000020000000000"
		"0034400000000000003c400000000000000000000000000000e83f000000000000"
		"e03f000000000000d03f000000000000f03f000000000000e03f";
	static constexpr std::uint64_t Revision = 0x45f64420457528c2ULL;
	static constexpr std::size_t VersionOffset = 4;
	static constexpr std::size_t FlagsOffset = 17;
	static constexpr std::size_t LastMinCoverageByte = 51;
};

FSpatialQueryDefinition FSpatialCookedQueryTest::Author() noexcept
{
	FSpatialQueryDefinition Definition;
	Definition.Id = 1401;
	Definition.Radius = 20.0;
	Definition.MaxPathCost = 28.0;
	Definition.MinCoverage = -0.0;
	Definition.Weights = {0.75, 0.5, 0.25, 1.0, 0.5};
	Definition.CandidateLimit = 64;
	Definition.ResultLimit = 2;
	Definition.TopK = 4;
	Definition.RayLimit = 80;
	Definition.SearchNodeLimit = 512;
	Definition.bAllowsNavFallback = true;
	return Definition;
}

bool FSpatialCookedQueryTest::MatchesGolden(const FSpatialCookedQuery& Query) noexcept
{
	static_assert(Golden.size() == FSpatialCookedQuery::PayloadSize * 2);
	constexpr std::string_view Hex = "0123456789abcdef";
	const std::span<const std::byte> Bytes = Query.GetBytes();
	for (std::size_t Index = 0; Index < Bytes.size(); ++Index)
	{
		const unsigned int Byte = std::to_integer<unsigned int>(Bytes[Index]);
		if (Hex[Byte >> 4] != Golden[Index * 2] || Hex[Byte & 0xF] != Golden[Index * 2 + 1])
		{
			return false;
		}
	}
	return Query.GetRevision() == Revision && !std::signbit(Query.GetDefinition().MinCoverage);
}

bool FSpatialCookedQueryTest::RejectsBadPayload(const FSpatialCookedQueryLease& Original) noexcept
{
	FSpatialCookedQueryLease Active = Original;
	FSpatialCookedQuery::FPayload Bytes;
	std::ranges::copy(Original->GetBytes(), Bytes.begin());
	const RuntimeSupport::FAllocationFailureScope Fault(0);
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	if (FSpatialCookedQuery::Decode(std::span{Bytes}.first(Bytes.size() - 1), Active) != ESpatialStatus::InvalidInput
		|| Active.get() != Original.get())
	{
		return false;
	}
	Bytes[VersionOffset] = std::byte{2};
	if (FSpatialCookedQuery::Decode(Bytes, Active) != ESpatialStatus::UnsupportedVersion || Active.get() != Original.get())
	{
		return false;
	}
	std::ranges::copy(Original->GetBytes(), Bytes.begin());
	Bytes[FlagsOffset] |= std::byte{0x80};
	if (FSpatialCookedQuery::Decode(Bytes, Active) != ESpatialStatus::InvalidInput || Active.get() != Original.get())
	{
		return false;
	}
	std::ranges::copy(Original->GetBytes(), Bytes.begin());
	Bytes[LastMinCoverageByte] = std::byte{0x80};
	return FSpatialCookedQuery::Decode(Bytes, Active) == ESpatialStatus::InvalidInput && Active.get() == Original.get()
		&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before;
}

bool FSpatialCookedQueryTest::MatchesEvaluation(const FSpatialCookedQuery& Query) noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryRequest Request = Scene.Input();
	Request.Definition = Author();
	FSpatialQueryResult Authored;
	if (Scene.Run(Request, Authored) != ESpatialStatus::Ready || Authored.Count != 2)
	{
		return false;
	}
	Request.Definition = Query.GetDefinition();
	FSpatialQueryResult Decoded;
	return Scene.Run(Request, Decoded) == ESpatialStatus::Ready && Decoded.Count == Authored.Count
		&& Decoded.DefinitionId == Authored.DefinitionId && Decoded.Rows[0].Key == Authored.Rows[0].Key
		&& Decoded.Rows[1].Key == Authored.Rows[1].Key && Decoded.Rows[0].Score == Authored.Rows[0].Score
		&& Decoded.Rows[1].Score == Authored.Rows[1].Score;
}

bool FSpatialCookedQueryTest::Run() noexcept
{
	FSpatialCookedQueryLease First;
	if (FSpatialCookedQuery::Cook(Author(), First) != ESpatialStatus::Ready || !First || !MatchesGolden(*First)
		|| !RejectsBadPayload(First))
	{
		return false;
	}
	FSpatialCookedQueryLease Reloaded;
	if (FSpatialCookedQuery::Decode(First->GetBytes(), Reloaded) != ESpatialStatus::Ready || !Reloaded
		|| Reloaded.get() == First.get() || !MatchesGolden(*Reloaded) || !MatchesEvaluation(*Reloaded))
	{
		return false;
	}
	FSpatialQueryDefinition Changed = Author();
	Changed.Radius += 1.0;
	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		if (FSpatialCookedQuery::Cook(Changed, Reloaded) != ESpatialStatus::AllocationFailure || !Reloaded || !MatchesGolden(*Reloaded))
		{
			return false;
		}
	}
	if (FSpatialCookedQuery::Cook(Changed, Reloaded) != ESpatialStatus::Ready || Reloaded->GetRevision() == Revision
		|| First->GetRevision() != Revision)
	{
		return false;
	}
	const FSpatialCookedQuery* Published = Reloaded.get();
	Changed.CandidateLimit = 0;
	return FSpatialCookedQuery::Cook(Changed, Reloaded) == ESpatialStatus::InvalidInput && Reloaded.get() == Published;
}
}

int main()
{
	if (!Nexus::Spatial::Tests::FSpatialCookedQueryTest::Run())
	{
		std::fputs("Spatial cooked query golden payload, round trip or revision preservation failed.\n", stderr);
		return 1;
	}
	return 0;
}
