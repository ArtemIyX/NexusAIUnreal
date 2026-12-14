#include "NexusRuntimeClient.h"

#include <chrono>
#include <cstdio>
#include <thread>

namespace
{
using namespace Nexus::PortableExample;
using namespace Nexus::AIRuntime;

bool Run(EVariant Variant)
{
	auto Scenario = Nexus::RuntimeSupport::TryMakeUnique<FScenario>();
	auto Archive = Nexus::RuntimeSupport::TryMakeUnique<FArchive>();
	Nexus::RuntimeSupport::TShared<FRuntimeInstance> Runtime;
	FRuntimeOwner Owner;
	FRuntimeWorker Worker;
	if (!Scenario || !Archive || !Scenario->Prepare(Variant, Runtime, Owner)
		|| Worker.Start(Runtime, Owner) != ERuntimeWorkerStatus::Ready)
	{
		std::fprintf(stderr, "Portable client preparation failed\n");
		return false;
	}
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
	while (!Scenario->IsComplete() && !Scenario->Failed() && std::chrono::steady_clock::now() < Deadline)
	{
		if (!Scenario->Pump()) { break; }
		std::this_thread::yield();
	}
	bool Success = Scenario->IsComplete();
	if (Success)
	{
		Success = Worker.RequestPause() == ERuntimeWorkerStatus::Ready;
		bool Paused = false;
		while (Success && !Paused && std::chrono::steady_clock::now() < Deadline)
		{
			FRuntimeWorkerObservation Observation;
			const auto Status = Worker.TryObserve(Observation);
			if (Status == ERuntimeWorkerStatus::Ready) { Paused = Observation.Runtime.Clock.bPaused; }
			else if (Status != ERuntimeWorkerStatus::Busy) { Success = false; }
			std::this_thread::yield();
		}
		Success = Success && Paused && Scenario->PublishNeverVisible(Worker);
	}
	const auto Stopped = Worker.RequestStop();
	const auto Joined = Worker.Join();
	Success = Success && Stopped == ERuntimeWorkerStatus::Ready && Joined == ERuntimeWorkerStatus::Ready;
	if (Success)
	{
		Success = Scenario->CaptureStopped(Worker, *Archive) && Archive->SemanticSummary().IsExpected()
			&& Archive->HasNeverVisibleRevision() && Archive->HasExposureAliases();
	}
	if (!Success) { std::fprintf(stderr, "Portable pipeline failed or exceeded its explicit bound\n"); }
	else
	{
		std::printf("%s: option75 -> action2601; spatial fact -> GOAP71/action2602 -> HTN72/action2603; intentions acknowledged\n",
			Variant == EVariant::RequiredOnly ? "Required modules" : "All enabled");
	}
	return Success;
}
}
int main()
{
	return Run(Nexus::PortableExample::EVariant::RequiredOnly) && Run(Nexus::PortableExample::EVariant::AllEnabled) ? 0 : 1;
}
