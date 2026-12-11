#include "StimulusBus/Frame/StimulusBatch.h"

#include "StimulusBus/Data/Structs/StimulusBusConfig.h"

namespace Nexus::StimulusBus
{
bool FStimulusBatch::TryReserve(const FStimulusBusConfig& Config) noexcept
{
	return Events.TryReserve(Config.OutputEvents) && Bytes.TryReserve(Config.OutputBytes)
		&& Ambient.TryReserve(Config.AmbientOperations);
}
}
