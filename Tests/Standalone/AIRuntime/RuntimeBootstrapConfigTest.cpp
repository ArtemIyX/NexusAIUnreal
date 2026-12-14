#include "Runtime/UnrealRuntimeBootstrap.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <cstdio>
#include <string_view>

namespace Nexus::AIRuntime::Tests
{
#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__); return false; } } while (false)

bool BootstrapDefaults(bool bPreview)
{
	const auto Config = bPreview ? MakePreviewRuntimeBootstrapConfig() : MakeGameplayRuntimeBootstrapConfig();
	FRuntimeCapacity Runtime;
	AITransport::FChannelCapacity Registry, Lane;
	FSpatialClientCapacity Client;
	std::uint64_t UtilityBytes = 0;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimeInstance::Measure(Config.Runtime, Runtime) == ERuntimeStatus::Ready
		&& AITransport::FEndpointRegistry::Measure(Config.Transport, Registry) == AITransport::ETransportStatus::Success
		&& AITransport::FOwnedMessageLane::Measure(Config.ProviderLane, Lane) == AITransport::ETransportStatus::Success
		&& FSpatialClientSession::Measure(Config.SpatialClient, Config.Transport.Requests, Client).Status == ESpatialClientStatus::Ready);
	if (!bPreview)
	{
		REQUIRE(Utility::FUtilityClientSession::Measure(Config.UtilityClient, UtilityBytes).Status == Utility::EUtilityClientStatus::Ready);
	}
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	REQUIRE(Config.Runtime.Spatial.Queries.MaxQueries == (bPreview ? 1u : 16u)
		&& Config.Runtime.Spatial.Queries.MaxQueriesPerSource == Config.Runtime.Spatial.Queries.MaxQueries
		&& Config.SpatialClient.MaxQueries == Config.Runtime.Spatial.Queries.MaxQueries
		&& Config.Runtime.Utility.bEnabled == !bPreview && Config.Runtime.Spatial.bEnabled
		&& Config.Runtime.Spatial.Queries.bEnabled && Config.Transport.Requests.MaxSnapshotBytes == 262144
		&& Config.ProviderLane.QueueSlots == 8 && Config.Runtime.Spatial.LogicalCreditsPerLink == 8);
	const auto Sum = Runtime.ReservedBytes + Registry.ReservedBytes + UtilityBytes + Client.OwnedBytes
		+ 2 * Lane.ReservedBytes + Config.BridgeReservedBytes;
	REQUIRE(Sum < Config.MaxReservedBytes);
	std::printf("%s runtime=%llu registry=%llu utility=%llu spatial=%llu lanes=%llu bridge=%llu structural-subtotal=%llu\n",
		bPreview ? "preview" : "gameplay", static_cast<unsigned long long>(Runtime.ReservedBytes),
		static_cast<unsigned long long>(Registry.ReservedBytes), static_cast<unsigned long long>(UtilityBytes),
		static_cast<unsigned long long>(Client.OwnedBytes), static_cast<unsigned long long>(2 * Lane.ReservedBytes),
		static_cast<unsigned long long>(Config.BridgeReservedBytes), static_cast<unsigned long long>(Sum));
	FRuntimeInstance Instance;
	FRuntimeOwner Owner;
	FRuntimeAdvanceResult Advanced;
	REQUIRE(Instance.Prepare(Config.Runtime) == ERuntimeStatus::Ready && Instance.Start(Owner) == ERuntimeStatus::Ready
		&& Instance.StepTicks(Owner, 1, Advanced) == ERuntimeStatus::Ready && Advanced.FirstFailure == ERuntimeStatus::Ready);
	return true;
}
}

int main(int Argc, char** Argv)
{
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	return Nexus::AIRuntime::Tests::BootstrapDefaults(Case == "preview") ? 0 : 1;
}
