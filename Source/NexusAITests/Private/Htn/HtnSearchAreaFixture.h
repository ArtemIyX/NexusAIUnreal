#pragma once

#include "Htn/HtnDomain.h"
#include "Htn/HtnPlanner.h"
#include "Htn/HtnWorkspace.h"

#include <array>

namespace Nexus::HTN::Tests
{
class FHtnSearchAreaFixture
{
public:
	static constexpr FHtnFactMask Reserved = 1;
	static constexpr FHtnFactMask ScanReady = 2;
	static constexpr FHtnFactMask Surveyed = 4;
	static constexpr FHtnFactMask Arrived = 8;
	static constexpr FHtnFactMask AllowedFacts = Reserved | ScanReady | Surveyed | Arrived;
	static constexpr FHtnTaskRef SearchArea{EHtnTaskKind::Compound, 0};
	static constexpr FHtnTaskRef WaitOnSite{EHtnTaskKind::Compound, 1};
	static constexpr FHtnTaskRef ReserveSector{EHtnTaskKind::Primitive, 0};
	static constexpr FHtnTaskRef SearchSector{EHtnTaskKind::Primitive, 1};
	static constexpr FHtnTaskRef SearchTogether{EHtnTaskKind::Primitive, 2};
	static constexpr FHtnMethodId SplitSectors = 0;
	static constexpr FHtnMethodId SearchTogetherMethod = 1;
	static constexpr FHtnMethodId WaitOnSiteMethod = 2;
	static constexpr FHtnPlanStep WinningOrder{SearchTogether.Index, 12, 22};
	static constexpr FHtnMethodTraceEntry WinningTrace{SearchArea.Index, SearchTogetherMethod, 1};
	static constexpr FHtnPlanStep UnwrittenStep{71, 72, 73};
	static constexpr FHtnMethodTraceEntry UnwrittenTrace{74, 75, 76};
	static constexpr FHtnOperationCount WinningOperations = 6;
	static constexpr FHtnWorkspaceLimits Capacity{3, 1, 1, 1};

	[[nodiscard]] static FHtnDomainDefinition MakeDefinition() noexcept
	{
		return {AllowedFacts, Primitives, Compounds, Methods, Subtasks};
	}

private:
	static constexpr std::array<FHtnPrimitive, 3> Primitives{
		{{{Arrived, 0}, {Reserved, Arrived}, 10, 20}, {{ScanReady, 0}, {}, 11, 21},
			{{Arrived, Reserved}, {Surveyed, 0}, WinningOrder.OperatorId, WinningOrder.PayloadId}}};
	static constexpr std::array<FHtnCompound, 2> Compounds{{{SplitSectors, 2}, {WaitOnSiteMethod, 1}}};
	static constexpr std::array<FHtnMethod, 3> Methods{
		{{{}, 2, 0, 2}, {{Arrived, Reserved}, 1, 2, 1}, {{Arrived, 0}, 0, 3, 0}}};
	static constexpr std::array<FHtnTaskRef, 3> Subtasks{ReserveSector, SearchSector, SearchTogether};
};
}
