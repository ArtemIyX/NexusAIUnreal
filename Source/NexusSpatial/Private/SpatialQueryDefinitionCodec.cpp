#include "Spatial/SpatialQueryDefinitionCodec.h"
#include "SpatialQueryWire.h"

#include <algorithm>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialQueryDefinitionCodec::Cook(const FSpatialQueryDefinition& Input, FSpatialQueryDefinitionValue& Out) noexcept
{
	return Input.IsValid() ? Decode(FSpatialQueryWire::Encode(Input), Out) : ESpatialStatus::InvalidInput;
}
ESpatialStatus FSpatialQueryDefinitionCodec::Decode(std::span<const std::byte> Input, FSpatialQueryDefinitionValue& Out) noexcept
{
	FSpatialQueryDefinitionValue Candidate;
	const auto Status = FSpatialQueryWire::Decode(Input, Candidate.Definition);
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	std::ranges::copy(Input, Candidate.Bytes.begin());
	Candidate.Revision = FSpatialQueryWire::ContentRevision(Candidate.Bytes);
	Out = Candidate;
	return ESpatialStatus::Ready;
}
}
