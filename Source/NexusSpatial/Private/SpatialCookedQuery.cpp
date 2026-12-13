#include "Spatial/SpatialCookedQuery.h"
#include "Spatial/SpatialQueryDefinitionCodec.h"
#include <algorithm>

namespace Nexus::Spatial
{
FSpatialCookedQuery::FSpatialCookedQuery(FConstructionToken, const FSpatialQueryDefinition& InDefinition,
	const FPayload& InBytes, std::uint64_t InRevision) noexcept
	: Definition(InDefinition), Bytes(InBytes), Revision(InRevision)
{
}

ESpatialStatus FSpatialCookedQuery::Cook(const FSpatialQueryDefinition& Input, FSpatialCookedQueryLease& Out) noexcept
{
	FSpatialQueryDefinitionValue Value;
	const auto Status = FSpatialQueryDefinitionCodec::Cook(Input, Value);
	return Status == ESpatialStatus::Ready ? Decode(Value.Bytes, Out) : Status;
}

ESpatialStatus FSpatialCookedQuery::Decode(std::span<const std::byte> Input, FSpatialCookedQueryLease& Out) noexcept
{
	FSpatialQueryDefinitionValue Value;
	const ESpatialStatus Decoded = FSpatialQueryDefinitionCodec::Decode(Input, Value);
	if (Decoded != ESpatialStatus::Ready)
	{
		return Decoded;
	}
	if (Out && std::ranges::equal(Input, Out->GetBytes()))
	{
		return ESpatialStatus::Ready;
	}
	FPayload Bytes;
	std::ranges::copy(Input, Bytes.begin());
	RuntimeSupport::TShared<FSpatialCookedQuery> Candidate =
		RuntimeSupport::TryMakeShared<FSpatialCookedQuery>(FConstructionToken{}, Value.Definition, Bytes, Value.Revision);
	if (!Candidate)
	{
		return ESpatialStatus::AllocationFailure;
	}
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}
}
