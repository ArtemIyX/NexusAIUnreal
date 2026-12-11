#include "UtilityProfileFixture.h"

namespace Nexus::Utility::Tests
{
FUtilityProfileFixture::FUtilityProfileFixture() noexcept
{
	Settings = {.Id = 10, .FallbackOptionId = 99, .LayoutAbi = 1, .LayoutHash = 0xDEADBEEF};
	Facts[0] = {.Id = 11, .bHasDefault = true, .DefaultValue = 0.25};
	Facts[1] = {.Id = 14, .Type = EUtilityFactType::Bool, .Unit = EUtilityFactUnit::Unitless, .bIsSafety = true};
	Buckets = {{{21, 2, 0.25}, {22, 1, 0.0}}};
	Options[0] = {.Id = 75, .BucketId = 21, .HfsmStateId = 501, .Weight = 0.75F, .MinWeight = 0.25F,
		.Gate = EUtilityGateMode::All, .ClauseCount = 2, .ConsiderationCount = 1};
	Options[0].Clauses[0] = {14, EUtilityGateComparison::NotEqual, 1.0};
	Options[0].Clauses[1] = {11, EUtilityGateComparison::LessEqual, 0.5};
	Options[0].Considerations[0].FactId = 11;
	Options[0].Considerations[0].Samples.fill(0.75F);
	Options[1] = {.Id = 99, .BucketId = 22, .HfsmStateId = 502};
}
}
