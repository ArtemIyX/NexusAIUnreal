#include "StimulusBus/Consumer/StimulusConsumer.h"

#include "StimulusBus/StimulusBus.h"

namespace Nexus::StimulusBus
{
FStimulusConsumer::FStimulusConsumer(FStimulusBus& InBus) noexcept
	: Bus(InBus)
{
}

EStimulusStatus FStimulusConsumer::TryAcquireNext(FStimulusLease& OutLease) noexcept
{
	return Bus.TryAcquireNext(OutLease);
}
} // namespace Nexus::StimulusBus
