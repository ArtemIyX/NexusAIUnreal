#include "AIRuntime/RuntimeWorker.h"
#include "../Portable/NexusRuntimeClient.h"

#include <cstdio>

int main()
{
	using namespace Nexus;
	using namespace Nexus::AIRuntime;
	auto Scenario = RuntimeSupport::TryMakeUnique<PortableExample::FScenario>();
	RuntimeSupport::TShared<FRuntimeInstance> Runtime;
	FRuntimeOwner Owner;
	if (!Scenario || !Scenario->Prepare(PortableExample::EVariant::AllEnabled, Runtime, Owner))
	{
		std::fprintf(stderr, "All-stage portable preparation failed\n");
		return 1;
	}

	FRuntimeWorker Worker;
	const auto Started = Worker.Start(Runtime, Owner);
	if (Started != ERuntimeWorkerStatus::Ready)
	{
		std::fprintf(stderr, "Portable worker start failed: %u\n", static_cast<unsigned>(Started));
		return 1;
	}

	// Shutdown remains independent of endpoint clients and their acknowledgments.
	const auto Stopped = Worker.RequestStop();
	const auto Joined = Worker.Join();
	if (Stopped != ERuntimeWorkerStatus::Ready || Joined != ERuntimeWorkerStatus::Ready)
	{
		std::fprintf(stderr, "Portable worker shutdown failed: stop=%u join=%u\n",
			static_cast<unsigned>(Stopped), static_cast<unsigned>(Joined));
		return 1;
	}
	std::puts("All owned stages configured; portable worker stopped and joined.");
	return 0;
}
