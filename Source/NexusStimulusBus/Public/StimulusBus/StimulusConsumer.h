#pragma once

#include "StimulusBus/Data/Enums/EStimulusStatus.h"
#include "StimulusBus/StimulusBusApi.h"

namespace Nexus::StimulusBus
{
class FStimulusBus;
class FStimulusLease;

// Use this facade from one intake thread. The bus must outlive the facade and
// all leases. Quiesce the consumer before initializing or destroying the bus.
class NEXUSSTIMULUSBUS_API FStimulusConsumer
{
public:
	[[nodiscard]] EStimulusStatus TryAcquireNext(FStimulusLease& OutLease) noexcept;

private:
	friend class FStimulusBus;

	explicit FStimulusConsumer(FStimulusBus& InBus) noexcept;

	FStimulusBus& Bus;
};
} // namespace Nexus::StimulusBus
