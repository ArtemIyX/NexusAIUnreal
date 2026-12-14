#pragma once

class UNexusSpatialQuery;

namespace Nexus::Spatial::Tests
{
class FSpatialQueryAssetFixture
{
public:
	static void Author(UNexusSpatialQuery& Asset);

	static constexpr unsigned long long ExpectedRevision = 0x45f64420457528c2ULL;
};
}
