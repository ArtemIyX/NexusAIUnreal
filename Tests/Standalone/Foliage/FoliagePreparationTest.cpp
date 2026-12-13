#include "Foliage/GridTransmittancePort.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <cstdio>
#include <limits>

using namespace Nexus::Foliage;
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (false)
int main()
{
	FGridTransmittanceConfig C; C.MaxOutstandingBatches = 3; C.MaxQueriesPerBatch = 17;
	FGridTransmittanceCapacity Capacity;
	const auto Before = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FGridTransmittancePort::Measure(C, Capacity) == EFoliageBuildStatus::Ready
		&& Capacity.AllocationCount == 4 && Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	FGridTransmittancePort Port;
	REQUIRE(Port.Prepare(C) == EFoliageBuildStatus::Ready && Port.GetStats().ReservedBytes == Capacity.ReservedBytes
		&& Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == Capacity.AllocationCount);
	auto Small = C; Small.MaxProviderBytes = Capacity.ReservedBytes - 1;
	auto Preserved = Capacity;
	REQUIRE(FGridTransmittancePort::Measure(Small, Capacity) == EFoliageBuildStatus::Capacity && Capacity == Preserved);
	const auto Attempts = Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Port.Prepare(Small) == EFoliageBuildStatus::Capacity
		&& Port.GetStats().ReservedBytes == Preserved.ReservedBytes
		&& Nexus::RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	for (std::size_t Index = 0; Index < Preserved.AllocationCount; ++Index)
	{
		EFoliageBuildStatus Status;
		{ Nexus::RuntimeSupport::FAllocationFailureScope Fault(Index); Status = Port.Prepare(C); }
		REQUIRE(Status == EFoliageBuildStatus::Capacity && Port.GetStats().ReservedBytes == Preserved.ReservedBytes);
	}
	Small = C; Small.MaxOutstandingBatches = (std::numeric_limits<std::size_t>::max)();
	REQUIRE(FGridTransmittancePort::Measure(Small, Capacity) == EFoliageBuildStatus::Capacity && Capacity == Preserved);
	Small = C; Small.March.FogStepMetres = std::numeric_limits<double>::quiet_NaN();
	REQUIRE(FGridTransmittancePort::Measure(Small, Capacity) == EFoliageBuildStatus::Capacity && Capacity == Preserved);
	std::printf("grid prepared bytes=%zu allocation sites=%zu\n", Preserved.ReservedBytes, Preserved.AllocationCount);
	return 0;
}
