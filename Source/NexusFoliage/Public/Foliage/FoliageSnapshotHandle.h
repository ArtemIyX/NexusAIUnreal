#pragma once

#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::Foliage
{
class FFoliageSnapshot;

using FFoliageSnapshotHandle = RuntimeSupport::TShared<const FFoliageSnapshot>;
}
