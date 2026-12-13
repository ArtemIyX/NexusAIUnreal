#include "AIRuntime/RuntimeSimulationTime.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"

#include <array>
#include <cstdio>

int main()
{
	using namespace Nexus::AIRuntime;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (false)
	std::uint64_t Out = 91;
	for (const auto Rate : {std::array<std::uint32_t, 2>{0, 1}, {1, 0}, {1000001, 1}, {1, 1000001}})
	{
		REQUIRE(SimulationTickToMicroseconds(1, Rate[0], Rate[1], Out) == ERuntimeStatus::InvalidConfiguration && Out == 91);
	}
	for (std::uint64_t Tick = 0; Tick <= 1400; ++Tick)
	{
		std::uint64_t Equivalent = 0;
		REQUIRE(SimulationTickToMicroseconds(Tick, 70, 1, Out) == ERuntimeStatus::Ready && Out == Tick * 1000000 / 70
			&& SimulationTickToMicroseconds(Tick, 140, 2, Equivalent) == ERuntimeStatus::Ready && Equivalent == Out);
	}
	REQUIRE(SimulationTickToMicroseconds(UINT64_MAX, 1000000, 1, Out) == ERuntimeStatus::Ready && Out == UINT64_MAX);
	for (const auto Denominator : {1u, 1000000u})
	{
		const std::uint64_t Scale = 1000000ULL * Denominator;
		const std::uint64_t Last = UINT64_MAX / Scale;
		REQUIRE(SimulationTickToMicroseconds(Last, 1, Denominator, Out) == ERuntimeStatus::Ready && Out == Last * Scale);
		const auto Preserved = Out;
		REQUIRE(SimulationTickToMicroseconds(Last + 1, 1, Denominator, Out) == ERuntimeStatus::CounterOverflow && Out == Preserved);
	}
	REQUIRE(SimulationTickToMicroseconds(2, 3, 2, Out) == ERuntimeStatus::Ready && Out == 1333333);
	constexpr std::uint64_t AdditionOverflowTick = 3 * (UINT64_MAX / 1000000) + 2;
	REQUIRE(SimulationTickToMicroseconds(AdditionOverflowTick - 1, 3, 1, Out) == ERuntimeStatus::Ready && Out == 18446744073709333333ULL);
	const auto BeforeAdditionOverflow = Out;
	REQUIRE(SimulationTickToMicroseconds(AdditionOverflowTick, 3, 1, Out) == ERuntimeStatus::CounterOverflow && Out == BeforeAdditionOverflow);
	REQUIRE(Nexus::AITransport::Tests::AllocationProbe::Calibrate());
	const auto Before = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	bool Good = true;
	std::size_t Heap = 1;
	{
		Nexus::RuntimeSupport::FAllocationFailureScope Failure(0);
		Nexus::AITransport::Tests::AllocationProbe::Begin();
		for (std::uint64_t Tick = 0; Tick < 1100; ++Tick)
		{
			Good = Good && SimulationTickToMicroseconds(Tick, 70, 1, Out) == ERuntimeStatus::Ready;
		}
		Heap = Nexus::AITransport::Tests::AllocationProbe::End();
	}
	REQUIRE(Good && Heap == 0 && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return 0;
}
