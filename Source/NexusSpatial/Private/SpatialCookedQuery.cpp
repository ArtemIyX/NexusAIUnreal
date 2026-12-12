#include "Spatial/SpatialCookedQuery.h"
#include "SpatialQueryWire.h"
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
	return Input.IsValid() ? Decode(FSpatialQueryWire::Encode(Input), Out) : ESpatialStatus::InvalidInput;
}

ESpatialStatus FSpatialCookedQuery::Decode(std::span<const std::byte> Input, FSpatialCookedQueryLease& Out) noexcept
{
	FSpatialQueryDefinition Definition;
	const ESpatialStatus Decoded = FSpatialQueryWire::Decode(Input, Definition);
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
		RuntimeSupport::TryMakeShared<FSpatialCookedQuery>(FConstructionToken{}, Definition, Bytes, FSpatialQueryWire::ContentRevision(Bytes));
	if (!Candidate)
	{
		return ESpatialStatus::AllocationFailure;
	}
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}
}
