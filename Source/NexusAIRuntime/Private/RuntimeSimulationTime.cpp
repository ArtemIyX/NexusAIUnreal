#include "AIRuntime/RuntimeSimulationTime.h"
#include "AIRuntime/RuntimeClock.h"

namespace Nexus::AIRuntime
{
ERuntimeStatus SimulationTickToMicroseconds(std::uint64_t Tick, std::uint32_t Numerator,
	std::uint32_t Denominator, std::uint64_t& Out) noexcept
{
	if (FRuntimeClock::ValidateConfiguration(Numerator, Denominator, 1) != ERuntimeStatus::Ready)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	constexpr std::uint64_t MicrosecondsPerSecond = 1000000;
	const std::uint64_t Scale = MicrosecondsPerSecond * Denominator;
	const std::uint64_t Whole = Tick / Numerator;
	const std::uint64_t Fraction = (Tick % Numerator) * Scale / Numerator;
	if (Whole > UINT64_MAX / Scale || Fraction > UINT64_MAX - Whole * Scale)
	{
		return ERuntimeStatus::CounterOverflow;
	}
	Out = Whole * Scale + Fraction;
	return ERuntimeStatus::Ready;
}
}
