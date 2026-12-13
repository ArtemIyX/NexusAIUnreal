#include "VisionFixture.h"
#include "Vision/Integration/VisionTransmittancePort.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <cstdio>
#include <limits>
#include <thread>
namespace Nexus::Vision::Tests
{
#define REQUIRE(Expression)                                                                                                                \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(Expression))                                                                                                                 \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression);                                                                \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
bool Preparation()
{
	const auto Profile = FVisionFixture::MakeProfile(2, 3);
	FVisionPreparation Measured{7, 8, 9, 10};
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FVision::MeasurePreparation(Profile, Measured) == EVisionStatus::Ok);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before && Measured.MaxObservations == Profile.Limits.MaxPairs &&
			Measured.MaxTransitions == Measured.MaxObservations * 10);
	FVision Core;
	const auto Start = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Core.Prepare(Profile) == EVisionStatus::Ok && Core.GetReservedBytes() == Measured.ReservedBytes);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Start == Measured.AllocationCount);
	for (std::size_t Index = 0; Index < Measured.AllocationCount; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Core.Prepare(Profile) == EVisionStatus::AllocationFailure && Core.GetReservedBytes() == Measured.ReservedBytes);
	}
	auto Invalid = Profile;
	Invalid.Limits.MaxObservers = 0;
	auto Out = Measured;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FVision::MeasurePreparation(Invalid, Out) == EVisionStatus::InvalidInput && Out.ReservedBytes == Measured.ReservedBytes);
	REQUIRE(Core.Prepare(Invalid) == EVisionStatus::InvalidInput && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	auto Exact = Profile;
	Exact.Limits.MaxReservedBytes = Measured.ReservedBytes;
	REQUIRE(Core.Prepare(Exact) == EVisionStatus::Ok);
	--Exact.Limits.MaxReservedBytes;
	REQUIRE(Core.Prepare(Exact) == EVisionStatus::CapacityExceeded && Core.GetReservedBytes() == Measured.ReservedBytes);
	FVisionTransmittanceLimits Limits;
	Limits.MaxOutstandingBatches = 2;
	Limits.MaxRaysPerBatch = 128;
	FVisionPortPreparation PortMeasured;
	REQUIRE(FVisionTransmittancePort::MeasurePreparation(Limits, PortMeasured) == EVisionStatus::Ok);
	FVisionTransmittancePort Port;
	const auto PortStart = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Port.Prepare(Limits) == EVisionStatus::Ok && Port.GetStats().ReservedBytes == PortMeasured.ReservedBytes);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() - PortStart == PortMeasured.AllocationCount);
	for (std::size_t Index = 0; Index < PortMeasured.AllocationCount; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Port.Prepare(Limits) == EVisionStatus::AllocationFailure && Port.GetStats().ReservedBytes == PortMeasured.ReservedBytes);
	}
	std::fprintf(stdout, "Vision storage=%zu allocs=%zu; composer=%zu allocs=%zu\n", Measured.ReservedBytes, Measured.AllocationCount,
				 PortMeasured.ReservedBytes, PortMeasured.AllocationCount);
	return true;
}
bool ClockAndReset()
{
	FVisionFixture F(1, 1);
	F.Profile.Thresholds = {0, .01, .02, .03, .04};
	F.Profile.Hysteresis = .005;
	F.Profile.MinimumHoldUs = 0;
	REQUIRE(F.Prepare());
	REQUIRE(F.Vision.SetInitialIdentitySeeds({10, 20}) == EVisionStatus::Ok);
	const FVisionFrame Input{1, 0, F.Observers, F.Targets};
	REQUIRE(F.Vision.ValidateFrame(Input, F.Port) == EVisionStatus::Ok);
	REQUIRE(F.Tick(0) == EVisionStatus::Ok);
	const auto Submitted = F.Vision.ReadIdentitySeeds().NextSequence;
	REQUIRE(F.Port.GetLastRequests().size() == 1 && F.Port.GetLastRequests()[0].SampleUs == 0);
	REQUIRE(F.Vision.ResetAfterDrain() == EVisionStatus::Pending);
	REQUIRE(F.Vision.AdvanceWithoutFrame(++F.Frame, 1000, F.Port) == EVisionStatus::Ok);
	REQUIRE(F.Vision.AdvanceWithoutFrame(++F.Frame, 50000, F.Port) == EVisionStatus::Ok);
	REQUIRE(!F.Vision.GetObservations().empty() && F.Vision.GetCounters().ActivePairs == 1);
	for (const auto& Observation : F.Vision.GetObservations())
	{
		REQUIRE(Observation.bHasFreshVisibility && Observation.PositionEstimate && Observation.PositionEstimate->SampleUs == 0);
	}
	REQUIRE(F.Vision.AdvanceWithoutFrame(++F.Frame, 900000, F.Port) == EVisionStatus::Ok);
	REQUIRE(F.Vision.ReadIdentitySeeds().NextSequence == Submitted && F.Port.GetLastRequests()[0].SampleUs == 0);
	for (const auto& Observation : F.Vision.GetObservations())
	{
		REQUIRE(!Observation.bHasFreshVisibility && !Observation.PositionEstimate);
	}
	const auto Seeds = F.Vision.ReadIdentitySeeds();
	REQUIRE(F.Vision.ResetAfterDrain() == EVisionStatus::Ok && F.Vision.GetObservations().empty() && F.Vision.ReadIdentitySeeds() == Seeds);
	REQUIRE(F.Vision.SetInitialIdentitySeeds({100, 100}) == EVisionStatus::InvalidInput);
	REQUIRE(F.Vision.AdvanceWithoutFrame(F.Frame, 900000, F.Port) == EVisionStatus::InvalidInput);
	REQUIRE(F.Vision.AdvanceWithoutFrame(++F.Frame, 899999, F.Port) == EVisionStatus::InvalidInput);
	REQUIRE(F.Vision.AdvanceWithoutFrame(F.Frame, 900000, F.Port) == EVisionStatus::Ok);
	return true;
}
bool TimeoutAndHot()
{
	FVisionFixture F(1, 1);
	REQUIRE(F.Prepare());
	F.Port.SetRule({std::numeric_limits<std::size_t>::max()});
	REQUIRE(F.Tick(0) == EVisionStatus::Ok);
	const auto Next = F.Vision.ReadIdentitySeeds().NextSequence;
	bool Good = false;
	std::size_t Attempts = 99, Ordinary = 99;
	std::thread Owner(
		[&]
		{
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				AITransport::Tests::AllocationProbe::Begin();
				Good = Good && F.Vision.AdvanceWithoutFrame(++F.Frame, F.Profile.BatchTimeoutUs, F.Port) == EVisionStatus::Ok;
				Good = Good && F.Port.GetCancelCalls() == 1 && F.Vision.GetCounters().InFlight == 0 &&
					   F.Vision.ReadIdentitySeeds().NextSequence == Next;
				Good = Good && F.Vision.Shutdown(F.Port) == EVisionStatus::Ok && F.Vision.ResetAfterDrain() == EVisionStatus::Ok;
				Ordinary = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	REQUIRE(Good && Attempts == 0 && Ordinary == 0);
	return true;
}
} // namespace Nexus::Vision::Tests
int main()
{
	using namespace Nexus::Vision::Tests;
	return Preparation() && ClockAndReset() && TimeoutAndHot() ? 0 : 1;
}
