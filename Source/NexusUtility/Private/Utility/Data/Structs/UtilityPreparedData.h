#pragma once

#include "UtilityPreparedBucket.h"
#include "UtilityPreparedCandidate.h"
#include "UtilityPreparedConsideration.h"

#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Utility
{
struct FUtilityPreparedData
{
	RuntimeSupport::FBuffer<FUtilityPreparedBucket> Buckets;
	RuntimeSupport::FBuffer<FUtilityPreparedCandidate> Candidates;
	RuntimeSupport::FBuffer<FUtilityIndex> BucketOrder;
	RuntimeSupport::FBuffer<FUtilityPreparedConsideration> Considerations;
	RuntimeSupport::FBuffer<FUtilityValue> CurveSamples;
};
}
