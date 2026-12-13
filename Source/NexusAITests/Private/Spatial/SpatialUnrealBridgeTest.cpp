#include "Spatial/SpatialUnrealProviderClient.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeWorld.h"
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/NexusSpatialPhysicsFactory.h"
#include "Spatial/Providers/SpatialExposureCodec.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "AIRuntime/SpatialClientSession.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Misc/AutomationTest.h"
#include "Features/IModularFeatures.h"
#include "Engine/Engine.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include <algorithm>
#include <array>

namespace Nexus::Spatial::Tests
{
namespace
{
using namespace AIRuntime;
using namespace AITransport;
constexpr auto BridgeRequestSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest);
constexpr auto BridgeResultSchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult);
struct FBridgeServer
{
	FRequestChannel Flow;
	FRequestReader Reader;
	FReplyWriter Writer;
	FOwnedMessageProducer Producer;
	std::array<std::byte, SpatialQueryMaxResultBytes> Result{};
	std::size_t ResultBytes = 0;
	std::uint32_t Acks = 0, Results = 0;
	EProviderStatus Outcome = EProviderStatus::Invalid;
	bool bWrongNextReply = false;
	bool Prepare(std::uint64_t Id, std::uint64_t Capabilities, FSpatialUnrealProviderLinkPorts& Out)
	{
		FRequestLimits Limits;
		Limits.MaxOutstanding = 32; Limits.RequestQueueSlots = 2; Limits.CancelQueueSlots = 32;
		Limits.TraceRecords = 0; Limits.MaxRequestBytes = 4096; Limits.MaxReplyBytes = 4096; Limits.MaxSnapshotBytes = 8192;
		const FEndpointHandle Provider{19, Id, 1}, Runtime{19, 999, 1};
		Out.Controller = RuntimeSupport::TryMakeShared<FOwnedMessageLane>();
		if (!Out.Controller || Flow.Prepare(Limits, {19, Id, 0}, Provider, Runtime) != ETransportStatus::Success
			|| Flow.OpenRoles(Out.Requests, Out.Replies, Reader, Writer) != ETransportStatus::Success
			|| Out.Controller->Prepare({8, MaxOwnedMessageBytes, 1024 * 1024}, Runtime, Provider) != ETransportStatus::Success
			|| Out.Controller->OpenRoles(Producer, Out.Consumer) != ETransportStatus::Success) { return false; }
		Out.Descriptor = {Id, EProviderMode::ExternalAsync, Capabilities, EProviderUnits::Metres,
			{Id, 1, Id}, BridgeRequestSchema, BridgeResultSchema, 8};
		return true;
	}
	bool Send(FSpatialLargeProviderRequest Request)
	{
		std::array<std::byte, MaxOwnedMessageBytes> Bytes;
		std::size_t Written = 0;
		return EncodeSpatialLargeProviderRequest(Request, Bytes, Written) == ERuntimeStatus::Ready
			&& Producer.TrySend(BridgeRequestSchema, std::span{Bytes}.first(Written)) == ETransportStatus::Success;
	}
	bool Drain()
	{
		FRequestCutoff Cutoff;
		if (Reader.CaptureCutoff(Cutoff) != ETransportStatus::Success) { return false; }
		for (;;)
		{
			FOwnedRequest Request;
			const auto Status = Reader.TryTakeThrough(Cutoff, Request);
			if (Status == ETransportStatus::Empty) { return true; }
			if (Status != ETransportStatus::Success) { return false; }
			std::array<std::byte, 4096> Bytes;
			std::size_t Written = 0;
			std::uint32_t ReplySchema = 0;
			if (Request.GetMetadata().Schema == static_cast<std::uint32_t>(ESpatialWireSchema::Command))
			{
				FSpatialCommandScratch Scratch; FSpatialCommandView Command; FSpatialCommandReply Reply;
				if (DecodeSpatialCommand(Request.GetPayload(), {}, Scratch, Command) != ERuntimeStatus::Ready
					|| Command.Kind != ESpatialCommand::ActivateProvider) { return false; }
				Reply.Kind = Command.Kind;
				if (EncodeSpatialReply(Reply, Bytes, Written) != ERuntimeStatus::Ready) { return false; }
				ReplySchema = static_cast<std::uint32_t>(ESpatialWireSchema::Reply);
			}
			else
			{
				FSpatialQueryCommandScratch Scratch; FSpatialQueryCommandView Command; FSpatialQueryCommandReply Reply;
				if (DecodeSpatialQueryCommand(Request.GetPayload(), Request.GetSnapshotBytes(), Scratch, Command) != ERuntimeStatus::Ready) { return false; }
				if (Command.Kind == ESpatialQueryCommand::ProviderAck) { ++Acks; }
				else if (Command.Kind == ESpatialQueryCommand::ProviderResult)
				{
					++Results; Outcome = Command.Outcome; ResultBytes = Command.Result.size();
					std::ranges::copy(Command.Result, Result.begin());
				}
				else { return false; }
				Reply.Kind = Command.Kind;
				if (EncodeSpatialQueryReply(Reply, Bytes, Written) != ERuntimeStatus::Ready) { return false; }
				ReplySchema = static_cast<std::uint32_t>(ESpatialQueryWireSchema::Reply);
			}
			if (bWrongNextReply) { ReplySchema = 123; bWrongNextReply = false; }
			if (Writer.Complete(std::move(Request), {1, 1, 1, ERequestOutcome::Completed, ReplySchema},
				std::span{Bytes}.first(Written)) != ETransportStatus::Success) { return false; }
		}
	}
};
struct FBridgeFixture
{
	FBridgeFixture() noexcept {}
	FSpatialNativeWorld World;
	FRuntimeInstance Catalog;
	FRuntimeOwner Owner;
	std::array<FBridgeServer, 2> Servers;
	FSpatialUnrealClientHandle Client;
	FSpatialUnrealSourceAddress Address;
	FSpatialUnrealClientProgress Progress;
	~FBridgeFixture()
	{
		BeginCloseSpatialUnrealClient(Client);
		static_cast<void>(Catalog.Stop());
		FinishCloseSpatialUnrealClientAfterRuntimeStopped(Client);
	}
	bool Prepare(bool bCapture = true)
	{
		if (!World.Start()) { return false; }
		FRuntimeConfig Config;
		Config.MaxAgents = 0; Config.MaxReservedBytes = 512ULL * 1024 * 1024;
		Config.Spatial.bEnabled = true; Config.Spatial.Queries.bEnabled = true;
		FSpatialSourcePublisher Sources; FSpatialExposurePublisher Exposures;
		FSpatialUnrealClientPorts Ports;
		if (Catalog.Prepare(Config, {}) != ERuntimeStatus::Ready || Catalog.Start(Owner) != ERuntimeStatus::Ready
			|| Catalog.Pause(Owner) != ERuntimeStatus::Ready
			|| Catalog.AcquireSpatialSourcePublisher(Owner, Sources) != ERuntimeStatus::Ready
			|| Catalog.AcquireSpatialExposurePublisher(Owner, Exposures) != ERuntimeStatus::Ready
			|| !Servers[0].Prepare(100, ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::Reachability), Ports.Navigation)
			|| !Servers[1].Prepare(200, ToMask(ESpatialProviderCapability::SolidRays), Ports.Rays)
			|| PrepareSpatialUnrealClient(*World.GetWorld(), {19}, std::move(Ports), std::move(Sources), std::move(Exposures), Client) != ESpatialStatus::Ready) { return false; }
		if (!bCapture) { return Tick(false); }
		FSpatialSourceKey Key;
		return FindSpatialUnrealSource(Client, FVector(-200, 150, 20), Address) == ESpatialStatus::Ready
			&& PublishSpatialUnrealSource(Client, Address.Revision, Key) == ESpatialStatus::Ready
			&& Key.Revision == Address.Revision && IsSpatialUnrealSourceCurrent(Client, Address) && Tick(false);
	}
	bool Tick(bool bWorld = true, std::uint64_t RuntimeTick = 1)
	{
		if (PumpSpatialUnrealNativeIO(Client, RuntimeTick, Progress) != ESpatialStatus::Ready
			|| !Servers[0].Drain() || !Servers[1].Drain()) { return false; }
		if (bWorld) { World.Step(); }
		return true;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgeNativeTest, "NexusAI.Spatial.Native.Bridge.Transport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgeNativeTest::RunTest(const FString&)
{
	auto* NavFactory = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	auto* PhysicsFactory = FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>();
	if (!NavFactory || !PhysicsFactory)
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		AddInfo(TEXT("Enable native companions to exercise the real provider bridge.")); return true;
	}
	auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
	if (!TestTrue(TEXT("Prepare native bridge and publish genuine Recast source"), Fixture && Fixture->Prepare())) { return false; }
	RuntimeSupport::TShared<INavQuery> Reference;
	FSpatialNavLease Nav;
	FSpatialNavLocation Origin, Goal;
	const auto Revision = Fixture->Address.Revision;
	if (!TestTrue(TEXT("Reference native provider uses the identical full revision"),
		NavFactory->Create(*Fixture->World.GetWorld(), Reference) == ESpatialStatus::Ready
		&& Reference->AcquireTile(Revision, Nav) == ESpatialStatus::Ready
		&& Reference->Project(Revision, {{-2, 1.5, 0.2}, 0.8}, Origin) == ESpatialStatus::Ready
		&& Reference->Project(Revision, {{2, 1.5, 0.2}, 0.8}, Goal) == ESpatialStatus::Ready)) { return false; }
	std::array<FSpatialNavLocation, 256> Goals;
	Goals.fill(Goal);
	std::array<FSpatialExposureCell, FSpatialExposureRaster::MaxCells> Cells;
	Cells.fill({0.5F, true});
	FSpatialExposureLease Exposure;
	const FSpatialExposureGrid Grid{-16, -16, 0.5, 64, 64};
	if (!TestTrue(TEXT("Build full canonical exposure raster"), FSpatialExposureRaster::Build(Revision, Grid, Cells, Exposure) == ESpatialStatus::Ready)) { return false; }
	FSpatialExposureKey ExposureKey;
	if (!TestTrue(TEXT("Publish external exposure"), PublishSpatialUnrealExposure(Fixture->Client, 991, Exposure, ExposureKey) == ESpatialStatus::Ready)) { return false; }
	std::array<std::byte, FSpatialExposureCodec::MaxEncodedBytes> ExposureBytes;
	std::size_t ExposureWritten = 0;
	if (!TestTrue(TEXT("Encode full exposure"), FSpatialExposureCodec::Write(*Exposure, ExposureBytes, ExposureWritten) == ESpatialStatus::Ready)) { return false; }
	std::array<FSpatialPathResult, 256> Paths;
	FSpatialReachabilityRequest Reach{Origin, Goals, 80, 2048};
	Reach.Path.Exposure = Exposure;
	if (!TestTrue(TEXT("Reference 256-goal one-search routes"), Reference->TestReachability(Revision, Reach, Paths) == ESpatialStatus::Ready
		&& Paths[0].bIsReachable && Paths[0].Cost > 4)) { return false; }
	FSpatialLargeProviderRequest Request;
	Request.Kind = ESpatialProviderWork::QueryNavigation; Request.Key = {100, 1, 1};
	Request.Capability = ToMask(ESpatialProviderCapability::Reachability); Request.Revision = Revision;
	Request.ExpiryTick = 100; Request.Origin = Origin; Request.Destinations = Goals;
	Request.MaxCost = Reach.MaxCost; Request.MaxSearchNodes = 2048; Request.Path = Reach.Path.Profile;
	Request.Exposure = ExposureKey; Request.ExposureBytes = std::span{ExposureBytes}.first(ExposureWritten);
	if (!TestTrue(TEXT("Send union through real 32768-byte owned lane"), Fixture->Servers[0].Send(Request))) { return false; }
	if (!TestTrue(TEXT("Pop precedes ACK and native result"), Fixture->Tick(false) && Fixture->Servers[0].Acks == 1 && Fixture->Servers[0].Results == 0)) { return false; }
	for (unsigned Index = 0; Index < 8 && Fixture->Servers[0].Results == 0; ++Index)
	{
		if (!Fixture->Tick(false)) { AddError(TEXT("Native bridge navigation exchange failed.")); return false; }
	}
	std::array<std::byte, SpatialQueryMaxResultBytes> Expected;
	std::size_t ExpectedBytes = 0;
	if (!TestTrue(TEXT("Native bridge route metrics exactly match direct native results"),
		EncodeSpatialNavigationResults(Paths, Expected, ExpectedBytes) == ERuntimeStatus::Ready
		&& Fixture->Servers[0].Results == 1 && Fixture->Servers[0].Outcome == EProviderStatus::Ready
		&& Fixture->Servers[0].ResultBytes == ExpectedBytes
		&& std::equal(Expected.begin(), Expected.begin() + ExpectedBytes, Fixture->Servers[0].Result.begin()))) { return false; }
	std::array<FSpatialRay, 64> Rays;
	for (std::size_t Index = 0; Index < Rays.size(); ++Index)
	{
		Rays[Index] = Index % 2 == 0 ? FSpatialRay{{-2, 0, 1}, {2, 0, 1}} : FSpatialRay{{-2, 0, 4}, {2, 0, 4}};
	}
	Request = {}; Request.Kind = ESpatialProviderWork::QueryRays; Request.Key = {200, 1, 1};
	Request.Capability = ToMask(ESpatialProviderCapability::SolidRays); Request.Revision = Revision; Request.ExpiryTick = 100; Request.Rays = Rays;
	if (!TestTrue(TEXT("Send real 64-ray batch"), Fixture->Servers[1].Send(Request))) { return false; }
	for (unsigned Index = 0; Index < 12 && Fixture->Servers[1].Results == 0; ++Index)
	{
		if (!Fixture->Tick()) { AddError(TEXT("Native bridge ray exchange failed.")); return false; }
	}
	TestTrue(TEXT("64 ordered native ray results use the 8192 result snapshot path"),
		Fixture->Servers[1].Acks == 1 && Fixture->Servers[1].Results == 1
		&& Fixture->Servers[1].Outcome == EProviderStatus::Ready && Fixture->Servers[1].ResultBytes == 2 + 64 * 73);
	BeginCloseSpatialUnrealClient(Fixture->Client);
	TestTrue(TEXT("BeginClose detaches native tickets without another world tick or AI ACK"),
		IsSpatialUnrealClientNativeQuiescent(Fixture->Client)
		&& PumpSpatialUnrealNativeIO(Fixture->Client, 1, Fixture->Progress) == ESpatialStatus::Cancelled
		&& Fixture->Progress.bClosing && Exposure->GetSource() == Revision);
	return !HasAnyErrors();
}

namespace
{
struct FBridgeReentryProbe
{
	FSpatialUnrealClientHandle Client;
	unsigned Depth = 0, Destroyed = 0;
	bool bDestroyedDuringCall = false, bQuiescentDuringCall = false, bUnregistered = false;
	IModularFeature* Factory = nullptr;
};
class FBridgeReentryNav final : public INavQuery
{
public:
	FBridgeReentryNav(RuntimeSupport::TShared<INavQuery> InNative, FBridgeReentryProbe& InProbe) noexcept
		: Native(std::move(InNative)), Probe(InProbe) {}
	~FBridgeReentryNav() override { ++Probe.Destroyed; Probe.bDestroyedDuringCall |= Probe.Depth != 0; }
	ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override
	{
		return Native->AcquireTile(Revision, Out);
	}
	ESpatialStatus Project(const FSpatialRevision& Revision, const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept override
	{
		++Probe.Depth;
		const auto Status = Native->Project(Revision, Request, Out);
		if (Probe.Factory && !Probe.bUnregistered)
		{
			Probe.bUnregistered = true;
			IModularFeatures::Get().UnregisterModularFeature(INexusSpatialNavFactory::GetFeatureName(), Probe.Factory);
		}
		BeginCloseSpatialUnrealClient(Probe.Client);
		Probe.bQuiescentDuringCall = IsSpatialUnrealClientNativeQuiescent(Probe.Client);
		--Probe.Depth;
		return Status;
	}
	ESpatialStatus TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Out) noexcept override { return Native->TestReachability(Revision, Request, Out); }
private:
	RuntimeSupport::TShared<INavQuery> Native;
	FBridgeReentryProbe& Probe;
};
class FBridgeReentryFactory final : public INexusSpatialNavFactory
{
public:
	FBridgeReentryFactory(INexusSpatialNavFactory& InOriginal, FBridgeReentryProbe& InProbe) noexcept
		: Original(InOriginal), Probe(InProbe)
	{
		IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), &Original);
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), this);
		Probe.Factory = this;
	}
	~FBridgeReentryFactory()
	{
		if (!Probe.bUnregistered) { IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), this); }
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), &Original);
	}
	ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<INavQuery>& Out) noexcept override
	{
		RuntimeSupport::TShared<INavQuery> Native;
		const auto Status = Original.Create(World, Native);
		if (Status != ESpatialStatus::Ready) { return Status; }
		auto Candidate = RuntimeSupport::TryMakeShared<FBridgeReentryNav>(std::move(Native), Probe);
		if (!Candidate) { return ESpatialStatus::AllocationFailure; }
		Out = std::move(Candidate); return ESpatialStatus::Ready;
	}
private:
	INexusSpatialNavFactory& Original;
	FBridgeReentryProbe& Probe;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgeReentryTest, "NexusAI.Spatial.Native.Bridge.Reentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgeReentryTest::RunTest(const FString&)
{
	auto* Original = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	if (!Original || !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		return true;
	}
	auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
	if (!TestTrue(TEXT("Prepare reentrant native bridge"), Fixture && Fixture->Prepare())) { return false; }
	FBridgeReentryProbe Probe; Probe.Client = Fixture->Client;
	FBridgeReentryFactory Factory(*Original, Probe);
	if (!TestTrue(TEXT("Admit replacement and refresh the independent navigation instance"), Fixture->Tick(false))) { return false; }
	FSpatialLargeProviderRequest Request;
	Request.Kind = ESpatialProviderWork::QueryCandidateProjection; Request.Key = {100, 2, 1};
	Request.Capability = ToMask(ESpatialProviderCapability::Projection);
	Request.Revision = Fixture->Address.Revision; Request.Origin.Position = {-2, 1.5, 0.2}; Request.ProjectionDistance = 0.8;
	Request.ExpiryTick = 100;
	if (!TestTrue(TEXT("Reentrant provider begins only after copied ACK"), Fixture->Servers[0].Send(Request) && Fixture->Tick(false))) { return false; }
	const auto Status = PumpSpatialUnrealNativeIO(Fixture->Client, 1, Fixture->Progress);
	TestTrue(TEXT("Provider can close its client while executing without destroying its own vtable"),
		Status == ESpatialStatus::Cancelled && Probe.bUnregistered && !Probe.bQuiescentDuringCall && !Probe.bDestroyedDuringCall
		&& Probe.Destroyed == 1 && IsSpatialUnrealClientNativeQuiescent(Fixture->Client)
		&& Fixture->Servers[0].Results == 0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgePreparationTest, "NexusAI.Spatial.Native.Bridge.Preparation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgePreparationTest::RunTest(const FString&)
{
	FSpatialUnrealClientCapacity Capacity;
	const FSpatialUnrealClientConfig Config{19};
	if (!TestTrue(TEXT("Measure fixed prepared storage before allocation"), MeasureSpatialUnrealClient(Config, Capacity) == ESpatialStatus::Ready
		&& Capacity.PreparedOwnedBytes > 0 && Capacity.AllocationCount > 0 && Capacity.MaxExposureBytes == 512 * 1024)) { return false; }
	auto TooSmall = Config; TooSmall.MaxOwnedBytes = Capacity.PreparedOwnedBytes + Capacity.MaxExposureBytes - 1;
	auto Sentinel = Capacity; Sentinel.PreparedOwnedBytes = 17;
	TestTrue(TEXT("Exact byte-minus-one rejection preserves capacity output"),
		MeasureSpatialUnrealClient(TooSmall, Sentinel) == ESpatialStatus::Capacity && Sentinel.PreparedOwnedBytes == 17);
	FSpatialNativeWorld World;
	if (!TestTrue(TEXT("Prepare external native test world"), World.Start())) { return false; }
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		std::array<FBridgeServer, 2> Servers;
		FSpatialUnrealClientPorts Ports;
		if (!Servers[0].Prepare(100, ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::Reachability), Ports.Navigation)
			|| !Servers[1].Prepare(200, ToMask(ESpatialProviderCapability::SolidRays), Ports.Rays))
		{
			AddError(TEXT("Prepare independent bridge transport controls.")); return false;
		}
		const auto Binding = Ports.Navigation.Requests.GetBinding();
		FSpatialUnrealClientHandle Handle{999, 999};
		if (Index == 0)
		{
			++Ports.Navigation.Descriptor.Peer.Connection;
			TestTrue(TEXT("Wrong authenticated provider peer rejects before consuming ports"),
				PrepareSpatialUnrealClient(*World.GetWorld(), Config, std::move(Ports), {}, {}, Handle) == ESpatialStatus::InvalidInput
				&& Handle == FSpatialUnrealClientHandle{999, 999} && Ports.Navigation.Requests.GetBinding() == Binding);
			--Ports.Navigation.Descriptor.Peer.Connection;
		}
		ESpatialStatus Status;
		{
			const RuntimeSupport::FAllocationFailureScope Failure(Index);
			Status = PrepareSpatialUnrealClient(*World.GetWorld(), Config, std::move(Ports), {}, {}, Handle);
		}
		if (!TestTrue(TEXT("Every cold preparation fault preserves caller ports and output"),
			Status == ESpatialStatus::AllocationFailure && Handle == FSpatialUnrealClientHandle{999, 999}
			&& Ports.Navigation.Requests.GetBinding() == Binding && !Ports.Navigation.Requests.HasIssuedRequests()
			&& !Ports.Navigation.Requests.IsClosed() && Ports.Navigation.Controller))
		{
			if (Status == ESpatialStatus::Ready)
			{
				BeginCloseSpatialUnrealClient(Handle); FinishCloseSpatialUnrealClientAfterRuntimeStopped(Handle);
			}
			return false;
		}
	}
	return !HasAnyErrors();
}

namespace
{
struct FBridgeRuntimeWorld final : FSpatialNativeWorld
{
	FBridgeRuntimeWorld() noexcept {}
};
struct FBridgeFailureProbe
{
	ESpatialStatus Status = ESpatialStatus::Ready;
	unsigned Calls = 0;
};
class FBridgeFailureNav final : public INavQuery
{
public:
	FBridgeFailureNav(RuntimeSupport::TShared<INavQuery> InNative, FBridgeFailureProbe& InProbe) noexcept
		: Native(std::move(InNative)), Probe(InProbe) {}
	ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override
	{
		return Native->AcquireTile(Revision, Out);
	}
	ESpatialStatus Project(const FSpatialRevision& Revision, const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept override
	{
		return Native->Project(Revision, Request, Out);
	}
	ESpatialStatus TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Out) noexcept override
	{
		++Probe.Calls;
		return Probe.Status == ESpatialStatus::Ready ? Native->TestReachability(Revision, Request, Out) : Probe.Status;
	}
private:
	RuntimeSupport::TShared<INavQuery> Native;
	FBridgeFailureProbe& Probe;
};
class FBridgeFailureFactory final : public INexusSpatialNavFactory
{
public:
	FBridgeFailureFactory(INexusSpatialNavFactory& InOriginal, FBridgeFailureProbe& InProbe) noexcept : Original(InOriginal), Probe(InProbe)
	{
		IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), &Original);
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), this);
	}
	~FBridgeFailureFactory()
	{
		IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), this);
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), &Original);
	}
	ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<INavQuery>& Out) noexcept override
	{
		RuntimeSupport::TShared<INavQuery> Native;
		const auto Status = Original.Create(World, Native);
		if (Status != ESpatialStatus::Ready) { return Status; }
		auto Candidate = RuntimeSupport::TryMakeShared<FBridgeFailureNav>(std::move(Native), Probe);
		if (!Candidate) { return ESpatialStatus::AllocationFailure; }
		Out = std::move(Candidate); return ESpatialStatus::Ready;
	}
private:
	INexusSpatialNavFactory& Original;
	FBridgeFailureProbe& Probe;
};
FSpatialRuntimeQueryRequest BridgeFallbackRequest(const FSpatialRevision& Revision, FSpatialQueryProviders Providers)
{
	FSpatialRuntimeQueryRequest Request;
	Request.Source = ESpatialQueryInputSource::NavigationFallback; Request.Revision = Revision;
	Request.Definition.Id = 9901; Request.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Request.Definition.bAllowsNavFallback = true; Request.Definition.Radius = 1; Request.Definition.MinCoverage = 0;
	Request.Definition.ResultLimit = 1; Request.Origin.Position = {-2, 1.5, 0.2}; Request.Target = {-2, 1.5, 3};
	Request.Providers = Providers;
	return Request;
}
bool BridgeReleaseQuery(FSpatialNativeWorld& World, FSpatialClientQueryToken Query)
{
	if (World.GetClientSession()->RequestReleaseQuery(Query).Status != ESpatialClientStatus::Queued) { return false; }
	for (unsigned Index = 0; Index < 8; ++Index) { if (!World.AdvanceRuntimeIO()) { return false; } }
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgeAdmissionTest, "NexusAI.Spatial.Native.Bridge.AdmissionFailures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgeAdmissionTest::RunTest(const FString&)
{
	auto* Original = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	if (!Original || !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		return true;
	}
	FBridgeFailureProbe Probe;
	FBridgeFailureFactory Factory(*Original, Probe);
	auto World = RuntimeSupport::TryMakeUnique<FBridgeRuntimeWorld>();
	if (!TestTrue(TEXT("Prepare actual Runtime admission, bridge and native geometry"), World && World->Start() && World->StartRuntime())) { return false; }
	FSpatialUnrealSourceAddress Address;
	FSpatialSourceKey Key;
	if (!TestTrue(TEXT("Publish native source into the actual Runtime"),
		FindSpatialUnrealSource(World->GetNativeClientHandle(), FVector(-200, 150, 20), Address) == ESpatialStatus::Ready
		&& PublishSpatialUnrealSource(World->GetNativeClientHandle(), Address.Revision, Key) == ESpatialStatus::Ready)) { return false; }
	const auto Client = World->GetClientSession();
	for (const auto Status : {ESpatialStatus::Capacity, ESpatialStatus::AllocationFailure, ESpatialStatus::Expired,
		ESpatialStatus::Cancelled, ESpatialStatus::StaleRevision})
	{
		Probe.Status = Status;
		const auto Calls = Probe.Calls;
		auto Request = BridgeFallbackRequest(Address.Revision, World->GetQueryProviders());
		FSpatialClientQueryToken Query; FSpatialClientArtifactLease Unchanged;
		if (!TestTrue(TEXT("Queue backend-failure query through authenticated Runtime ingress"),
			Client->TrySubmitQuery(Request, Query).Status == ESpatialClientStatus::Queued)) { return false; }
		const auto Terminal = World->WaitForQuery(Query, Unchanged);
		TestTrue(TEXT("Backend failure is admitted by the real ledger and terminates without waiting for query expiry"),
			Probe.Calls > Calls && !Unchanged && (Status == ESpatialStatus::StaleRevision
				? Terminal == ESpatialStatus::StaleRevision || Terminal == ESpatialStatus::Failed : Terminal == ESpatialStatus::Failed));
		if (!BridgeReleaseQuery(*World, Query)) { AddError(TEXT("Release failed query through actual admission.")); return false; }
	}
	const auto Host = World->GetRuntimeHost();
	const auto StopStatus = Host->RequestStop();
	const auto JoinStatus = Host->Join();
	TestTrue(TEXT("Stop and join backend-failure host without further native I/O or acknowledgements"),
		StopStatus == ERuntimeWorkerStatus::Ready && JoinStatus == ERuntimeWorkerStatus::Ready);
	FStageObservation Stage;
	TestTrue(TEXT("Backend failures preserve Runtime Spatial stage health"),
		Host->ReadStageObservation(SpatialStageId, Stage) == ERuntimeStatus::Ready && Stage.FailureCount == 0);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgeExposureQuotaTest, "NexusAI.Spatial.Native.Bridge.ExposureQuota",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgeExposureQuotaTest::RunTest(const FString&)
{
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>() || !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		return true;
	}
	auto World = RuntimeSupport::TryMakeUnique<FBridgeRuntimeWorld>();
	if (!TestTrue(TEXT("Prepare quota regression against actual Runtime admission"), World && World->Start() && World->StartRuntime())) { return false; }
	FSpatialUnrealSourceAddress Address; FSpatialSourceKey Key;
	if (!TestTrue(TEXT("Capture actual source for exposure publications"),
		FindSpatialUnrealSource(World->GetNativeClientHandle(), FVector(-200, 150, 20), Address) == ESpatialStatus::Ready
		&& PublishSpatialUnrealSource(World->GetNativeClientHandle(), Address.Revision, Key) == ESpatialStatus::Ready)) { return false; }
	const auto Client = World->GetClientSession();
	for (unsigned Index = 0; Index < 9; ++Index)
	{
		const std::array<FSpatialExposureCell, 1> Cells{{{0.25F, true}}};
		FSpatialExposureLease Exposure;
		FSpatialExposureKey ExposureKey;
		if (FSpatialExposureRaster::Build(Address.Revision, {-16, -16, 32, 1, 1}, Cells, Exposure) != ESpatialStatus::Ready
			|| PublishSpatialUnrealExposure(World->GetNativeClientHandle(), 1000 + Index, Exposure, ExposureKey) != ESpatialStatus::Ready)
		{
			AddError(TEXT("Publish distinct canonical exposure.")); return false;
		}
		auto Request = BridgeFallbackRequest(Address.Revision, World->GetQueryProviders()); Request.Exposure = ExposureKey;
		FSpatialClientQueryToken Query; FSpatialClientArtifactLease Result;
		if (Index == 0)
		{
			if (Client->TrySubmitQuery(Request, Query).Status != ESpatialClientStatus::Queued) { return false; }
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			ESpatialStatus Faulted;
			{
				const RuntimeSupport::FAllocationFailureScope Failure(0);
				Faulted = World->WaitForQuery(Query, Result);
			}
			TestTrue(TEXT("Cold exposure-load allocation failure is admitted terminal and preserves the cache slot"),
				Faulted == ESpatialStatus::Failed && !Result && RuntimeSupport::FFallibleAllocation::AllocationAttempts() > Before);
			if (!BridgeReleaseQuery(*World, Query)) { return false; }
		}
		if (Client->TrySubmitQuery(Request, Query).Status != ESpatialClientStatus::Queued) { AddError(TEXT("Queue exposure query.")); return false; }
		const auto Terminal = World->WaitForQuery(Query, Result);
		TestTrue(TEXT("Ninth cache entry returns an admitted failure instead of leaving work Pending"),
			Index < 8 ? (Terminal == ESpatialStatus::Ready || Terminal == ESpatialStatus::Empty) && Result
				: Terminal == ESpatialStatus::Failed && !Result);
		Result.reset();
		if (!BridgeReleaseQuery(*World, Query)) { AddError(TEXT("Release quota query.")); return false; }
	}
	const auto Host = World->GetRuntimeHost();
	const auto StopStatus = Host->RequestStop();
	const auto JoinStatus = Host->Join();
	TestTrue(TEXT("Stop and join exposure-quota host without further native I/O or acknowledgements"),
		StopStatus == ERuntimeWorkerStatus::Ready && JoinStatus == ERuntimeWorkerStatus::Ready);
	FStageObservation Stage;
	TestTrue(TEXT("Exposure quota does not fail Runtime admission or stage"),
		Host->ReadStageObservation(SpatialStageId, Stage) == ERuntimeStatus::Ready && Stage.FailureCount == 0);
	return !HasAnyErrors();
}

namespace
{
enum class EBridgePhysicsReentry : std::uint8_t { None, Submit, Poll, Pump };
struct FBridgePhysicsProbe
{
	EBridgePhysicsReentry Reentry = EBridgePhysicsReentry::None;
	std::size_t Count = 64;
	IModularFeature* Factory = nullptr;
	bool bUnregistered = false, bStopped = false;
	bool bDelayedDrain = false, bDispatched = false, bCancelled = false, bDrainAllowed = false, bTicketLive = false;
	unsigned Calls = 0, SubmitCalls = 0, PollCalls = 0, Drains = 0, Generation = 0, Revisions = 0;
	void Reenter(EBridgePhysicsReentry Phase)
	{
		if (Reentry == Phase && !bUnregistered)
		{
			bUnregistered = true;
			IModularFeatures::Get().UnregisterModularFeature(INexusSpatialPhysicsFactory::GetFeatureName(), Factory);
		}
	}
};
class FBridgePhysicsProvider final : public INexusSpatialPhysicsProvider
{
public:
	explicit FBridgePhysicsProvider(FBridgePhysicsProbe& InProbe) noexcept : Probe(InProbe) {}
	ESpatialStatus SetTileRevision(const FSpatialTileKey&, const FSpatialRevision*) noexcept override { ++Probe.Revisions; return ESpatialStatus::Ready; }
	ESpatialStatus SubmitRays(const FSpatialRayBatch&, FSpatialTicket& Out) noexcept override
	{
		if (Probe.bDelayedDrain && Probe.bTicketLive) { return ESpatialStatus::Capacity; }
		++Probe.SubmitCalls; Out = {1, ++Probe.Generation};
		Probe.bTicketLive = true; Probe.bDispatched = false; Probe.bCancelled = false; Probe.bDrainAllowed = false;
		Probe.Reenter(EBridgePhysicsReentry::Submit); return ESpatialStatus::Pending;
	}
	FSpatialPoll PollRays(FSpatialTicket, std::span<FSpatialRayHit> Out) noexcept override
	{
		++Probe.PollCalls;
		if (Probe.bStopped) { Probe.bTicketLive = false; return {ESpatialStatus::Cancelled, 0}; }
		if (Probe.bDelayedDrain)
		{
			if (Probe.bCancelled)
			{
				if (!Probe.bDrainAllowed) { return {ESpatialStatus::Pending, 0}; }
				Probe.bTicketLive = false; ++Probe.Drains; return {ESpatialStatus::StaleRevision, 0};
			}
			if (!Probe.bDispatched) { return {ESpatialStatus::Pending, 0}; }
			Probe.bTicketLive = false; ++Probe.Drains;
		}
		for (auto& Hit : Out) { Hit = {}; }
		Probe.Reenter(EBridgePhysicsReentry::Poll); return {ESpatialStatus::Ready, Probe.Count};
	}
	void RequestCancel(FSpatialTicket) noexcept override
	{
		if (Probe.bDelayedDrain) { Probe.bCancelled = true; }
		else { Probe.bStopped = true; }
	}
	void Pump() noexcept override
	{
		++Probe.Calls;
		if (Probe.bDelayedDrain)
		{
			if (Probe.bCancelled) { Probe.bDrainAllowed = true; }
			else { Probe.bDispatched = true; }
		}
		Probe.Reenter(EBridgePhysicsReentry::Pump);
	}
	void BeginShutdown() noexcept override { Probe.bStopped = true; }
private:
	FBridgePhysicsProbe& Probe;
};
class FBridgePhysicsFactory final : public INexusSpatialPhysicsFactory
{
public:
	FBridgePhysicsFactory(INexusSpatialPhysicsFactory& InOriginal, FBridgePhysicsProbe& InProbe) noexcept : Original(InOriginal), Probe(InProbe)
	{
		IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), &Original);
		Probe.Factory = this;
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), this);
	}
	~FBridgePhysicsFactory()
	{
		if (!Probe.bUnregistered) { IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), this); }
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), &Original);
	}
	ESpatialStatus Create(UWorld&, RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Out) noexcept override
	{
		auto Candidate = RuntimeSupport::TryMakeShared<FBridgePhysicsProvider>(Probe);
		if (!Candidate) { return ESpatialStatus::AllocationFailure; }
		Out = std::move(Candidate); return ESpatialStatus::Ready;
	}
private:
	INexusSpatialPhysicsFactory& Original;
	FBridgePhysicsProbe& Probe;
};
bool BridgeQueueFakeRays(FBridgeFixture& Fixture, std::uint64_t Sequence = 1)
{
	std::array<FSpatialRay, 64> Rays;
	Rays.fill({{-2, 0, 1}, {2, 0, 1}});
	FSpatialLargeProviderRequest Request;
	Request.Kind = ESpatialProviderWork::QueryRays; Request.Key = {200, 1, Sequence};
	Request.Capability = ToMask(ESpatialProviderCapability::SolidRays);
	Request.Revision = Fixture.Address.Revision; Request.ExpiryTick = 100; Request.Rays = Rays;
	return Fixture.Servers[1].Send(Request) && Fixture.Tick(false) && Fixture.Tick(false);
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgePhysicsFaultTest, "NexusAI.Spatial.Native.Bridge.PhysicsFaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgePhysicsFaultTest::RunTest(const FString&)
{
	auto* Original = FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>();
	if (!Original || !FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		return true;
	}
	for (std::size_t Count : {std::size_t{0}, std::size_t{63}, std::size_t{65}, std::size_t{1000000}})
	{
		FBridgePhysicsProbe Probe; Probe.Count = Count;
		FBridgePhysicsFactory Factory(*Original, Probe);
		auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
		if (!TestTrue(TEXT("Prepare malformed native ray-count regression"), Fixture && Fixture->Prepare() && BridgeQueueFakeRays(*Fixture))) { return false; }
		for (unsigned Index = 0; Index < 8 && Fixture->Servers[1].Results == 0; ++Index)
		{
			if (!Fixture->Tick(false)) { AddError(TEXT("Complete malformed ray-count exchange.")); return false; }
		}
		TestTrue(TEXT("Excessive or mismatched native counts publish Failed with no partially encoded hits"),
			Probe.PollCalls > 0 && Fixture->Servers[1].Results == 1
			&& Fixture->Servers[1].Outcome == EProviderStatus::Failed && Fixture->Servers[1].ResultBytes == 0);
	}
	for (auto Phase : {EBridgePhysicsReentry::Submit, EBridgePhysicsReentry::Poll, EBridgePhysicsReentry::Pump})
	{
		FBridgePhysicsProbe Probe; Probe.Reentry = Phase;
		FBridgePhysicsFactory Factory(*Original, Probe);
		auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
		if (!TestTrue(TEXT("Prepare reentrant native physics regression"), Fixture && Fixture->Prepare() && BridgeQueueFakeRays(*Fixture))) { return false; }
		if (Phase == EBridgePhysicsReentry::Pump) { Fixture->World.Step(); }
		for (unsigned Index = 0; Index < 8 && Fixture->Servers[1].Results == 0; ++Index)
		{
			if (!Fixture->Tick(false)) { AddError(TEXT("Complete reentrant native physics exchange.")); return false; }
		}
		TestTrue(TEXT("Submit/Poll/real-PreActorTick Pump replacement cannot commit old Ready"),
			Probe.bUnregistered && Probe.SubmitCalls == 1 && Fixture->Servers[1].Results == 1
			&& Fixture->Servers[1].Outcome == EProviderStatus::StaleRevision && Fixture->Servers[1].ResultBytes == 0);
	}
	{
		FBridgePhysicsProbe Probe; Probe.bDelayedDrain = true;
		FBridgePhysicsFactory Factory(*Original, Probe);
		auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
		if (!TestTrue(TEXT("Prepare delayed native cancellation acknowledgement"), Fixture && Fixture->Prepare() && BridgeQueueFakeRays(*Fixture))) { return false; }
		Fixture->World.Step();
		const auto OldAddress = Fixture->Address;
		int32 X = 0, Y = 0, Layer = 0;
		ARecastNavMesh* Mesh = Fixture->World.GetMesh();
		if (!TestTrue(TEXT("Dispatch before removing the genuinely published source"),
			Probe.bDispatched && Mesh && Mesh->GetNavMeshTileXY(FNavTileRef(OldAddress.Revision.Key.Tile), X, Y, Layer))) { return false; }
		Mesh->RemoveTiles({FIntPoint(X, Y)});
		for (unsigned Index = 0; Index < 3; ++Index)
		{
			if (!Fixture->Tick(false)) { return false; }
			TestTrue(TEXT("Stale cancellation Pending retains the native ticket and publishes no result"),
				Probe.bCancelled && Probe.bTicketLive && Probe.Drains == 0 && Probe.SubmitCalls == 1
				&& Fixture->Progress.Pending == 1 && Fixture->Servers[1].Results == 0);
		}
		Fixture->World.Step();
		for (unsigned Index = 0; Index < 8 && Fixture->Servers[1].Results == 0; ++Index)
		{
			if (!Fixture->Tick(false)) { return false; }
		}
		if (!TestTrue(TEXT("Only terminal native drain publishes the remembered stale result with empty bytes"),
			Probe.Drains == 1 && !Probe.bTicketLive && Fixture->Servers[1].Results == 1
			&& Fixture->Servers[1].Outcome == EProviderStatus::StaleRevision && Fixture->Servers[1].ResultBytes == 0)) { return false; }
		FSpatialUnrealSourceAddress Recovered; FSpatialSourceKey Key;
		if (!TestTrue(TEXT("Extract and publish genuinely replaced native geometry after draining"),
			Fixture->World.ReplaceNavigation()
			&& FindSpatialUnrealSource(Fixture->Client, FVector(-200, 150, 20), Recovered) == ESpatialStatus::Ready
			&& Recovered.Stamp > OldAddress.Stamp
			&& PublishSpatialUnrealSource(Fixture->Client, Recovered.Revision, Key) == ESpatialStatus::Ready)) { return false; }
		Fixture->Address = Recovered;
		if (!TestTrue(TEXT("Reuse the acknowledged native slot with a fresh ticket generation"), BridgeQueueFakeRays(*Fixture, 2)
			&& Probe.SubmitCalls == 2 && Probe.Generation == 2 && Probe.Drains == 1)) { return false; }
		Fixture->World.Step();
		for (unsigned Index = 0; Index < 8 && Fixture->Servers[1].Results < 2; ++Index)
		{
			if (!Fixture->Tick(false)) { return false; }
		}
		TestTrue(TEXT("Reused native slot completes normally instead of leaking across unload"),
			Probe.Drains == 2 && !Probe.bTicketLive && Fixture->Servers[1].Results == 2
			&& Fixture->Servers[1].Outcome == EProviderStatus::Ready && Fixture->Servers[1].ResultBytes == 2 + 64 * 73);
	}
	return !HasAnyErrors();
}

namespace
{
class FBridgeFactoryHold
{
public:
	FBridgeFactoryHold(FName InName, IModularFeature* InFactory) : Name(InName), Factory(InFactory)
	{
		IModularFeatures::Get().UnregisterModularFeature(Name, Factory);
	}
	~FBridgeFactoryHold() { IModularFeatures::Get().RegisterModularFeature(Name, Factory); }
private:
	FName Name;
	IModularFeature* Factory;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgeBoundaryTest, "NexusAI.Spatial.Native.Bridge.Boundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgeBoundaryTest::RunTest(const FString&)
{
	auto* Nav = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	auto* Rays = FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>();
	if (!Nav || !Rays)
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		return true;
	}
	auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
	if (!TestTrue(TEXT("Prepare boundary regression"), Fixture && Fixture->Prepare())) { return false; }
	{
		FBridgeFactoryHold Missing(INexusSpatialNavFactory::GetFeatureName(), Nav);
		auto Absent = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
		TestTrue(TEXT("Missing navigation does not prevent cold bridge preparation"), Absent && Absent->Prepare(false)
			&& Absent->Progress.Navigation == ESpatialStatus::Unavailable && Absent->Progress.Physics == ESpatialStatus::Ready);
		TestTrue(TEXT("Missing navigation leaves independent physics available"), Fixture->Tick(false)
			&& Fixture->Progress.Navigation == ESpatialStatus::Unavailable && Fixture->Progress.Physics == ESpatialStatus::Ready);
	}
	if (!Fixture->Tick(false)) { return false; }
	{
		FBridgeFactoryHold Missing(INexusSpatialPhysicsFactory::GetFeatureName(), Rays);
		auto Absent = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
		TestTrue(TEXT("Missing physics does not prevent cold bridge preparation"), Absent && Absent->Prepare(false)
			&& Absent->Progress.Navigation == ESpatialStatus::Ready && Absent->Progress.Physics == ESpatialStatus::Unavailable);
		TestTrue(TEXT("Missing physics leaves independent navigation available"), Fixture->Tick(false)
			&& Fixture->Progress.Navigation == ESpatialStatus::Ready && Fixture->Progress.Physics == ESpatialStatus::Unavailable);
	}
	if (!Fixture->Tick(false)) { return false; }
	AddExpectedError(TEXT("Spatial native client rejected an invalid provider message or response."), EAutomationExpectedErrorFlags::Contains, 1);
	const std::array<std::byte, 1> BadBytes{std::byte{1}};
	if (!TestTrue(TEXT("Malformed owned request is rejected after pop without ACK"),
		Fixture->Servers[0].Producer.TrySend(BridgeRequestSchema, BadBytes) == ETransportStatus::Success
		&& Fixture->Tick(false) && Fixture->Progress.Popped == 1 && Fixture->Servers[0].Acks == 0)) { return false; }
	FSpatialLargeProviderRequest Request;
	Request.Kind = ESpatialProviderWork::QueryCandidateProjection; Request.Key = {100, 1, 8};
	Request.Capability = ToMask(ESpatialProviderCapability::Projection);
	Request.Revision = Fixture->Address.Revision; Request.Origin.Position = {-2, 1.5, 0.2}; Request.ProjectionDistance = 0.8;
	Request.ExpiryTick = 100;
	Fixture->Servers[0].bWrongNextReply = true;
	if (!TestTrue(TEXT("Queue malformed ACK reply"), Fixture->Servers[0].Send(Request) && Fixture->Tick(false) && Fixture->Tick(false))) { return false; }
	TestTrue(TEXT("Wrong reply schema cannot start native work"), Fixture->Servers[0].Results == 0 && Fixture->Progress.Pending == 0);
	Request.Key.Sequence = 9;
	if (!Fixture->Servers[0].Send(Request)) { return false; }
	for (unsigned Index = 0; Index < 8 && Fixture->Servers[0].Results == 0; ++Index) { if (!Fixture->Tick(false)) { return false; } }
	TestTrue(TEXT("Valid later work survives prior malformed input"), Fixture->Servers[0].Results == 1 && Fixture->Servers[0].Outcome == EProviderStatus::Ready);
	FSpatialExposureLease First, Conflict;
	const std::array<FSpatialExposureCell, 1> A{{{0.25F, true}}}, B{{{0.75F, true}}};
	FSpatialExposureKey Key;
	if (FSpatialExposureRaster::Build(Request.Revision, {-16, -16, 32, 1, 1}, A, First) != ESpatialStatus::Ready
		|| FSpatialExposureRaster::Build(Request.Revision, {-16, -16, 32, 1, 1}, B, Conflict) != ESpatialStatus::Ready) { return false; }
	TestTrue(TEXT("Conflicting exposure publication preserves the previous key"),
		PublishSpatialUnrealExposure(Fixture->Client, 912, First, Key) == ESpatialStatus::Ready);
	const auto Preserved = Key;
	TestTrue(TEXT("Same exposure identity cannot publish different canonical bytes"),
		PublishSpatialUnrealExposure(Fixture->Client, 912, Conflict, Key) != ESpatialStatus::Ready && Key == Preserved);
	return !HasAnyErrors();
}

namespace
{
class FBridgeDestroyingFactory final : public INexusSpatialNavFactory
{
public:
	explicit FBridgeDestroyingFactory(INexusSpatialNavFactory& InOriginal) : Original(InOriginal)
	{
		IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), &Original);
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), this);
	}
	~FBridgeDestroyingFactory()
	{
		IModularFeatures::Get().UnregisterModularFeature(GetFeatureName(), this);
		IModularFeatures::Get().RegisterModularFeature(GetFeatureName(), &Original);
	}
	ESpatialStatus Create(UWorld& World, RuntimeSupport::TShared<INavQuery>&) noexcept override
	{
		bDestroyed = true; World.DestroyWorld(false); return ESpatialStatus::Unavailable;
	}
	bool bDestroyed = false;
private:
	INexusSpatialNavFactory& Original;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgePrepareReentryTest, "NexusAI.Spatial.Native.Bridge.PrepareReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgePrepareReentryTest::RunTest(const FString&)
{
	auto* Original = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	if (!Original || !GEngine)
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native navigation factory missing.")); return false; }
		return true;
	}
	const FWorldInitializationValues Init = FWorldInitializationValues().CreateNavigation(false).CreateAISystem(false)
		.AllowAudioPlayback(false).RequiresHitProxies(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
	if (!TestNotNull(TEXT("Create preparation reentry world"), World)) { return false; }
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ESpatialStatus Status = ESpatialStatus::Failed;
	FSpatialUnrealClientHandle Client;
	{
		std::array<FBridgeServer, 2> Servers;
		FSpatialUnrealClientPorts Ports;
		const bool bPorts = Servers[0].Prepare(100, ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::Reachability), Ports.Navigation)
			&& Servers[1].Prepare(200, ToMask(ESpatialProviderCapability::SolidRays), Ports.Rays);
		FBridgeDestroyingFactory Factory(*Original);
		if (bPorts) { Status = PrepareSpatialUnrealClient(*World, {19}, std::move(Ports), {}, {}, Client); }
		FSpatialUnrealClientProgress Progress;
		TestTrue(TEXT("Factory teardown during Prepare publishes only a valid closing cleanup handle"),
			Status == ESpatialStatus::Ready && Factory.bDestroyed && Client.IsValid()
			&& IsSpatialUnrealClientNativeQuiescent(Client)
			&& PumpSpatialUnrealNativeIO(Client, 0, Progress) == ESpatialStatus::Cancelled && Progress.bClosing);
		BeginCloseSpatialUnrealClient(Client);
		FinishCloseSpatialUnrealClientAfterRuntimeStopped(Client);
		if (!Factory.bDestroyed) { World->DestroyWorld(false); }
	}
	GEngine->DestroyWorldContext(World);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgeSourceLivenessTest, "NexusAI.Spatial.Native.Bridge.SourceLiveness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgeSourceLivenessTest::RunTest(const FString&)
{
	auto* Nav = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	auto* RaysFactory = FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>();
	if (!Nav || !RaysFactory)
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		return true;
	}
	auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
	if (!TestTrue(TEXT("Publish a genuine live native source"), Fixture && Fixture->Prepare())) { return false; }
	const auto Known = Fixture->Address;
	auto Unknown = Known.Revision;
	++Unknown.Navigation;
	const std::array<FSpatialRay, 1> Rays{{{{-2, 0, 1}, {2, 0, 1}}}};
	auto Send = [&](unsigned Link, std::uint64_t Sequence, const FSpatialRevision& Revision)
	{
		FSpatialLargeProviderRequest Request;
		Request.Kind = Link == 0 ? ESpatialProviderWork::QueryCandidateProjection : ESpatialProviderWork::QueryRays;
		Request.Key = {Link == 0 ? 100ULL : 200ULL, 1, Sequence};
		Request.Capability = Link == 0 ? ToMask(ESpatialProviderCapability::Projection) : ToMask(ESpatialProviderCapability::SolidRays);
		Request.Revision = Revision; Request.Origin.Position = {-2, 1.5, 0.2}; Request.ProjectionDistance = 0.8;
		Request.ExpiryTick = 100;
		if (Link == 1) { Request.Rays = Rays; }
		return Fixture->Servers[Link].Send(Request);
	};
	auto Await = [&](unsigned Link, unsigned Results)
	{
		for (unsigned Index = 0; Index < 12 && Fixture->Servers[Link].Results < Results; ++Index)
		{
			if (!Fixture->Tick(false)) { return false; }
		}
		return Fixture->Servers[Link].Results == Results;
	};
	if (!TestTrue(TEXT("Unknown full revision remains unavailable on both links"),
		Send(0, 1, Unknown) && Send(1, 1, Unknown) && Await(0, 1) && Await(1, 1)
		&& Fixture->Servers[0].Outcome == EProviderStatus::Unavailable
		&& Fixture->Servers[1].Outcome == EProviderStatus::Unavailable)) { return false; }
	if (!TestTrue(TEXT("Admit known physics work before tile unload"),
		Send(1, 2, Known.Revision) && Fixture->Tick(false) && Fixture->Tick(false)
		&& Fixture->Servers[1].Results == 1)) { return false; }
	Fixture->World.Step();
	int32 X = 0, Y = 0, Layer = 0;
	ARecastNavMesh* Mesh = Fixture->World.GetMesh();
	if (!TestTrue(TEXT("Locate the exact native tile represented by the published full source"),
		Mesh && Mesh->GetNavMeshTileXY(FNavTileRef(Known.Revision.Key.Tile), X, Y, Layer))) { return false; }
	Mesh->RemoveTiles({FIntPoint(X, Y)});
	TestTrue(TEXT("A published immutable source is not proof of native liveness"),
		Fixture->World.GetTileId(FIntPoint(X, Y)) == 0 && !IsSpatialUnrealSourceCurrent(Fixture->Client, Known));
	auto UnchangedAddress = Known;
	const auto Found = FindSpatialUnrealSource(Fixture->Client, FVector(-200, 150, 20), UnchangedAddress);
	FSpatialSourceKey UnchangedKey{Unknown};
	const auto Published = PublishSpatialUnrealSource(Fixture->Client, Known.Revision, UnchangedKey);
	TestTrue(TEXT("Failed extraction/publication preserves complete caller source identity and stamp"),
		Found == ESpatialStatus::Unavailable && UnchangedAddress == Known
		&& Published == ESpatialStatus::StaleRevision && UnchangedKey.Revision == Unknown);
	if (!TestTrue(TEXT("Already pending physics work drains stale after real tile removal"),
		Await(1, 2) && Fixture->Servers[1].Outcome == EProviderStatus::StaleRevision && Fixture->Servers[1].ResultBytes == 0)) { return false; }
	if (!TestTrue(TEXT("Known noncurrent full revision is stale on navigation and new physics work"),
		Send(0, 2, Known.Revision) && Send(1, 3, Known.Revision) && Await(0, 2) && Await(1, 3)
		&& Fixture->Servers[0].Outcome == EProviderStatus::StaleRevision && Fixture->Servers[0].ResultBytes == 0
		&& Fixture->Servers[1].Outcome == EProviderStatus::StaleRevision && Fixture->Servers[1].ResultBytes == 0)) { return false; }
	{
		FBridgeFactoryHold Missing(INexusSpatialNavFactory::GetFeatureName(), Nav);
		TestTrue(TEXT("An absent navigation backend remains unavailable independently of source history"),
			Send(0, 3, Known.Revision) && Await(0, 3) && Fixture->Servers[0].Outcome == EProviderStatus::Unavailable);
	}
	if (!Fixture->Tick(false)) { return false; }
	{
		FBridgeFactoryHold Missing(INexusSpatialPhysicsFactory::GetFeatureName(), RaysFactory);
		TestTrue(TEXT("An absent physics backend remains unavailable independently of source history"),
			Send(1, 4, Known.Revision) && Await(1, 4) && Fixture->Servers[1].Outcome == EProviderStatus::Unavailable);
	}
	return !HasAnyErrors();
}

namespace
{
struct FProviderSnapshotProbe
{
	ESpatialStatus Status = ESpatialStatus::Ready;
	bool bWrongRevision = false;
	unsigned Acquires = 0, Projects = 0;
};
class FProviderSnapshotNav final : public INavQuery
{
public:
	explicit FProviderSnapshotNav(FProviderSnapshotProbe& InProbe) noexcept : Probe(InProbe) {}
	ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override
	{
		++Probe.Acquires;
		if (Probe.Status != ESpatialStatus::Ready) { return Probe.Status; }
		auto Actual = Revision;
		if (Probe.bWrongRevision) { ++Actual.Collision; }
		return FSpatialNavSnapshot::Create(Actual, {}, Out);
	}
	ESpatialStatus Project(const FSpatialRevision&, const FSpatialProjection& Request, FSpatialNavLocation& Out) noexcept override
	{
		++Probe.Projects; Out = {Request.Position, 1}; return ESpatialStatus::Ready;
	}
	ESpatialStatus TestReachability(const FSpatialRevision&, const FSpatialReachabilityRequest&,
		std::span<FSpatialPathResult>) noexcept override { return ESpatialStatus::Unavailable; }
private:
	FProviderSnapshotProbe& Probe;
};
class FProviderSnapshotNavFactory final : public INexusSpatialNavFactory
{
public:
	explicit FProviderSnapshotNavFactory(FProviderSnapshotProbe& InProbe) noexcept : Probe(InProbe) {}
	ESpatialStatus Create(UWorld&, RuntimeSupport::TShared<INavQuery>& Out) noexcept override
	{
		auto Candidate = RuntimeSupport::TryMakeShared<FProviderSnapshotNav>(Probe);
		if (!Candidate) { return ESpatialStatus::AllocationFailure; }
		Out = std::move(Candidate); return ESpatialStatus::Ready;
	}
private:
	FProviderSnapshotProbe& Probe;
};
class FProviderSnapshotPhysicsFactory final : public INexusSpatialPhysicsFactory
{
public:
	explicit FProviderSnapshotPhysicsFactory(FBridgePhysicsProbe& InProbe) noexcept : Probe(InProbe) {}
	ESpatialStatus Create(UWorld&, RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Out) noexcept override
	{
		auto Candidate = RuntimeSupport::TryMakeShared<FBridgePhysicsProvider>(Probe);
		if (!Candidate) { return ESpatialStatus::AllocationFailure; }
		Out = std::move(Candidate); return ESpatialStatus::Ready;
	}
private:
	FBridgePhysicsProbe& Probe;
};
class FProviderSnapshotRegistration
{
public:
	FProviderSnapshotRegistration(FName InName, IModularFeature& InFactory) : Name(InName), Factory(InFactory)
	{
		auto& Features = IModularFeatures::Get();
		const auto Count = Features.GetModularFeatureImplementationCount(Name);
		if (Count > 1) { return; }
		if (Count == 1)
		{
			Original = Features.GetModularFeatureImplementation(Name, 0);
			Features.UnregisterModularFeature(Name, Original);
		}
		Features.RegisterModularFeature(Name, &Factory); bRegistered = true;
	}
	~FProviderSnapshotRegistration()
	{
		if (!bRegistered) { return; }
		IModularFeatures::Get().UnregisterModularFeature(Name, &Factory);
		if (Original) { IModularFeatures::Get().RegisterModularFeature(Name, Original); }
	}
	bool bRegistered = false;
private:
	FName Name;
	IModularFeature& Factory;
	IModularFeature* Original = nullptr;
};
struct FProviderSnapshotFixture
{
	FProviderSnapshotFixture() noexcept {}
	UWorld* World = nullptr;
	FRuntimeInstance Catalog;
	std::array<FBridgeServer, 2> Servers;
	FSpatialUnrealClientHandle Client;
	FSpatialUnrealClientProgress Progress;
	~FProviderSnapshotFixture()
	{
		BeginCloseSpatialUnrealClient(Client);
		static_cast<void>(Catalog.Stop());
		FinishCloseSpatialUnrealClientAfterRuntimeStopped(Client);
		if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
	}
	bool Prepare()
	{
		if (!GEngine) { return false; }
		const FWorldInitializationValues Init = FWorldInitializationValues().CreateNavigation(false).CreateAISystem(false)
			.AllowAudioPlayback(false).RequiresHitProxies(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
		World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
		if (!World) { return false; }
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		FRuntimeConfig Config; Config.MaxAgents = 0; Config.MaxReservedBytes = 512ULL * 1024 * 1024;
		Config.Spatial.bEnabled = true; Config.Spatial.Queries.bEnabled = true;
		FRuntimeOwner Owner; FSpatialSourcePublisher Sources; FSpatialExposurePublisher Exposures;
		FSpatialUnrealClientPorts Ports;
		return Catalog.Prepare(Config, {}) == ERuntimeStatus::Ready && Catalog.Start(Owner) == ERuntimeStatus::Ready
			&& Catalog.Pause(Owner) == ERuntimeStatus::Ready
			&& Catalog.AcquireSpatialSourcePublisher(Owner, Sources) == ERuntimeStatus::Ready
			&& Catalog.AcquireSpatialExposurePublisher(Owner, Exposures) == ERuntimeStatus::Ready
			&& Servers[0].Prepare(100, ToMask(ESpatialProviderCapability::Projection) | ToMask(ESpatialProviderCapability::Reachability), Ports.Navigation)
			&& Servers[1].Prepare(200, ToMask(ESpatialProviderCapability::SolidRays), Ports.Rays)
			&& PrepareSpatialUnrealClient(*World, {19}, std::move(Ports), std::move(Sources), std::move(Exposures), Client) == ESpatialStatus::Ready;
	}
	bool Pump()
	{
		return PumpSpatialUnrealNativeIO(Client, 1, Progress) == ESpatialStatus::Ready && Servers[0].Drain() && Servers[1].Drain();
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgeProviderSourceTest, "NexusAI.Spatial.Native.Bridge.ProviderSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgeProviderSourceTest::RunTest(const FString&)
{
	FProviderSnapshotProbe NavProbe; FBridgePhysicsProbe PhysicsProbe;
	FProviderSnapshotNavFactory NavFactory(NavProbe); FProviderSnapshotPhysicsFactory PhysicsFactory(PhysicsProbe);
	FProviderSnapshotRegistration Navigation(INexusSpatialNavFactory::GetFeatureName(), NavFactory);
	FProviderSnapshotRegistration Physics(INexusSpatialPhysicsFactory::GetFeatureName(), PhysicsFactory);
	if (!TestTrue(TEXT("Register independently replaceable providers even without native companion modules"),
		Navigation.bRegistered && Physics.bRegistered)) { return false; }
	auto Fixture = RuntimeSupport::TryMakeUnique<FProviderSnapshotFixture>();
	if (!TestTrue(TEXT("Prepare a world with no Recast navigation"), Fixture && Fixture->Prepare()
		&& UNavigationSystemV1::GetCurrent(Fixture->World) == nullptr && Fixture->Pump())) { return false; }
	const FSpatialRevision Revision{{19, 9}, 1, 1, 1};
	FSpatialSourceKey Key{{{19, 99}, 7, 7, 7}};
	const auto Sentinel = Key;
	TestTrue(TEXT("Default Recast publication never falls back to provider snapshots"),
		PublishSpatialUnrealSource(Fixture->Client, Revision, Key) == ESpatialStatus::StaleRevision
		&& Key == Sentinel && NavProbe.Acquires == 0 && PhysicsProbe.Revisions == 0);
	if (!TestTrue(TEXT("Explicit provider authority publishes an actually acquired exact owned snapshot"),
		PublishSpatialUnrealSource(Fixture->Client, Revision, Key, ESpatialUnrealSourceAuthority::ProviderSnapshot) == ESpatialStatus::Ready
		&& Key.Revision == Revision && NavProbe.Acquires == 1 && PhysicsProbe.Revisions == 1)) { return false; }
	FSpatialUnrealSourceAddress Address;
	if (!TestTrue(TEXT("Read the exact provider-backed stamp without Recast or guessed identities"),
		FindSpatialUnrealSource(Fixture->Client, Revision, Address) == ESpatialStatus::Ready
		&& Address.Revision == Revision && Address.Stamp != 0 && IsSpatialUnrealSourceCurrent(Fixture->Client, Address))) { return false; }
	const auto Writes = PhysicsProbe.Revisions;
	auto Requested = Revision; ++Requested.Collision;
	for (const auto Status : {ESpatialStatus::Unavailable, ESpatialStatus::Failed})
	{
		NavProbe.Status = Status; Key = Sentinel;
		TestTrue(TEXT("Failed provider acquisition preserves caller output, active source and physics revision"),
			PublishSpatialUnrealSource(Fixture->Client, Requested, Key, ESpatialUnrealSourceAuthority::ProviderSnapshot) == Status
			&& Key == Sentinel && IsSpatialUnrealSourceCurrent(Fixture->Client, Address) && PhysicsProbe.Revisions == Writes);
	}
	NavProbe.Status = ESpatialStatus::Ready; NavProbe.bWrongRevision = true; Key = Sentinel;
	TestTrue(TEXT("A Ready lease for a different full revision cannot publish or touch physics"),
		PublishSpatialUnrealSource(Fixture->Client, Requested, Key, ESpatialUnrealSourceAuthority::ProviderSnapshot) == ESpatialStatus::InvalidInput
		&& Key == Sentinel && IsSpatialUnrealSourceCurrent(Fixture->Client, Address) && PhysicsProbe.Revisions == Writes);
	NavProbe.bWrongRevision = false;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		TestTrue(TEXT("Owned snapshot allocation failure preserves the previous provider source"),
			PublishSpatialUnrealSource(Fixture->Client, Requested, Key, ESpatialUnrealSourceAuthority::ProviderSnapshot) == ESpatialStatus::AllocationFailure
			&& Key == Sentinel && IsSpatialUnrealSourceCurrent(Fixture->Client, Address) && PhysicsProbe.Revisions == Writes);
	}
	const auto Calls = NavProbe.Acquires;
	TestTrue(TEXT("Authority mixing rejects before native acquisition"),
		PublishSpatialUnrealSource(Fixture->Client, Revision, Key) == ESpatialStatus::InvalidInput
		&& NavProbe.Acquires == Calls && Key == Sentinel);
	auto WrongWorld = Revision; ++WrongWorld.Key.World;
	TestTrue(TEXT("A different world cannot borrow a provider source"),
		PublishSpatialUnrealSource(Fixture->Client, WrongWorld, Key, ESpatialUnrealSourceAuthority::ProviderSnapshot) == ESpatialStatus::InvalidInput
		&& NavProbe.Acquires == Calls && Key == Sentinel);
	const std::array<FSpatialExposureCell, 1> Cells{{{0.25F, true}}};
	FSpatialExposureLease Exposure; FSpatialExposureKey ExposureKey;
	if (!TestTrue(TEXT("Provider-backed current source validates exposure without Recast"),
		FSpatialExposureRaster::Build(Revision, {-1, -1, 2, 1, 1}, Cells, Exposure) == ESpatialStatus::Ready
		&& PublishSpatialUnrealExposure(Fixture->Client, 122, Exposure, ExposureKey) == ESpatialStatus::Ready)) { return false; }
	IModularFeatures::Get().UnregisterModularFeature(INexusSpatialNavFactory::GetFeatureName(), &NavFactory);
	IModularFeatures::Get().RegisterModularFeature(INexusSpatialNavFactory::GetFeatureName(), &NavFactory);
	if (!Fixture->Pump()) { return false; }
	auto Unchanged = Address;
	TestTrue(TEXT("Replacing the provider fences the old source epoch and stamped address"),
		!IsSpatialUnrealSourceCurrent(Fixture->Client, Address)
		&& FindSpatialUnrealSource(Fixture->Client, Revision, Unchanged) == ESpatialStatus::StaleRevision && Unchanged == Address);
	const auto OldExposureKey = ExposureKey;
	TestTrue(TEXT("Immutable old provider data cannot authorize exposure after replacement"),
		PublishSpatialUnrealExposure(Fixture->Client, 123, Exposure, ExposureKey) == ESpatialStatus::StaleRevision
		&& ExposureKey == OldExposureKey);
	FSpatialLargeProviderRequest Request;
	Request.Kind = ESpatialProviderWork::QueryCandidateProjection; Request.Key = {100, 1, 1};
	Request.Capability = ToMask(ESpatialProviderCapability::Projection); Request.Revision = Revision;
	Request.Origin.Position = {1, 2, 3}; Request.ExpiryTick = 100;
	const auto Projects = NavProbe.Projects;
	if (!Fixture->Servers[0].Send(Request)) { return false; }
	for (unsigned Index = 0; Index < 8 && Fixture->Servers[0].Results == 0; ++Index) { if (!Fixture->Pump()) { return false; } }
	TestTrue(TEXT("Known provider snapshot from an old epoch returns stale without calling the new backend"),
		Fixture->Servers[0].Results == 1 && Fixture->Servers[0].Outcome == EProviderStatus::StaleRevision && NavProbe.Projects == Projects);
	if (!TestTrue(TEXT("Explicit reacquisition binds the same immutable revision to a fresh native epoch and stamp"),
		PublishSpatialUnrealSource(Fixture->Client, Revision, Key, ESpatialUnrealSourceAuthority::ProviderSnapshot) == ESpatialStatus::Ready
		&& FindSpatialUnrealSource(Fixture->Client, Revision, Unchanged) == ESpatialStatus::Ready
		&& Unchanged.Stamp > Address.Stamp && IsSpatialUnrealSourceCurrent(Fixture->Client, Unchanged)
		&& !IsSpatialUnrealSourceCurrent(Fixture->Client, Address))) { return false; }
	Request.Key.Sequence = 2;
	if (!Fixture->Servers[0].Send(Request)) { return false; }
	for (unsigned Index = 0; Index < 8 && Fixture->Servers[0].Results < 2; ++Index) { if (!Fixture->Pump()) { return false; } }
	TestTrue(TEXT("Fresh provider-backed source supports navigation transport without any Recast mesh"),
		Fixture->Servers[0].Results == 2 && Fixture->Servers[0].Outcome == EProviderStatus::Ready && NavProbe.Projects == Projects + 1);
	for (std::uint64_t Index = 0; Index < 63; ++Index)
	{
		auto Extra = Revision; Extra.Key.Tile = 100 + Index;
		if (!TestTrue(TEXT("Fill bounded provider source records"), PublishSpatialUnrealSource(Fixture->Client, Extra, Key,
			ESpatialUnrealSourceAuthority::ProviderSnapshot) == ESpatialStatus::Ready)) { return false; }
	}
	auto Excess = Revision; Excess.Key.Tile = 1000;
	const auto BeforeFull = NavProbe.Acquires; Key = Sentinel;
	TestTrue(TEXT("Full source quota rejects before allocating or touching native provider/physics/output"),
		PublishSpatialUnrealSource(Fixture->Client, Excess, Key, ESpatialUnrealSourceAuthority::ProviderSnapshot) == ESpatialStatus::Capacity
		&& NavProbe.Acquires == BeforeFull && Key == Sentinel && IsSpatialUnrealSourceCurrent(Fixture->Client, Unchanged));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialUnrealBridgePressureTest, "NexusAI.Spatial.Native.Bridge.Pressure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialUnrealBridgePressureTest::RunTest(const FString&)
{
	if (!FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>() || !FSpatialNativeFactoryLookup::Find<INexusSpatialPhysicsFactory>())
	{
		if (FSpatialNativeFactoryLookup::AreRequired()) { AddError(TEXT("Required native bridge factories missing.")); return false; }
		return true;
	}
	auto Fixture = RuntimeSupport::TryMakeUnique<FBridgeFixture>();
	if (!TestTrue(TEXT("Prepare bridge with deliberately tiny request queue"), Fixture && Fixture->Prepare())) { return false; }
	FSpatialLargeProviderRequest Request;
	Request.Kind = ESpatialProviderWork::QueryCandidateProjection; Request.Key = {100, 1, 1};
	Request.Capability = ToMask(ESpatialProviderCapability::Projection);
	Request.Revision = Fixture->Address.Revision; Request.Origin.Position = {-2, 1.5, 0.2}; Request.ProjectionDistance = 0.8;
	Request.ExpiryTick = 10;
	for (unsigned Index = 0; Index < 8; ++Index)
	{
		Request.Key.Sequence = Index + 1;
		if (!TestTrue(TEXT("Fill physical provider lane"), Fixture->Servers[0].Send(Request))) { return false; }
	}
	if (!TestTrue(TEXT("Bridge copies eight requests before issuing ACKs"),
		PumpSpatialUnrealNativeIO(Fixture->Client, 1, Fixture->Progress) == ESpatialStatus::Ready
		&& Fixture->Progress.Popped == 8 && Fixture->Progress.Pending == 8 && Fixture->Progress.Sent == 2)) { return false; }
	for (unsigned Index = 0; Index < 3; ++Index)
	{
		TestTrue(TEXT("Full ACK flow does not resubmit or advance native work"),
			PumpSpatialUnrealNativeIO(Fixture->Client, 1, Fixture->Progress) == ESpatialStatus::Ready
			&& Fixture->Progress.Popped == 0 && Fixture->Progress.Sent == 0 && Fixture->Progress.Pending == 8);
	}
	for (unsigned Index = 0; Index < 32 && Fixture->Servers[0].Results < 8; ++Index)
	{
		if (!Fixture->Servers[0].Drain() || !Fixture->Tick(false))
		{
			AddError(TEXT("Bridge did not recover from ACK/result pressure.")); return false;
		}
	}
	TestTrue(TEXT("Exactly one admitted ACK and result per copied request after Full retries"),
		Fixture->Servers[0].Acks == 8 && Fixture->Servers[0].Results == 8 && Fixture->Servers[0].Outcome == EProviderStatus::Ready);
	Request.Key.Sequence = 99; Request.ExpiryTick = 2;
	if (!TestTrue(TEXT("Queue simulation-expired work"), Fixture->Servers[0].Send(Request))) { return false; }
	for (unsigned Index = 0; Index < 6; ++Index)
	{
		if (!Fixture->Tick(false, 2)) { AddError(TEXT("Expired request exchange failed.")); return false; }
	}
	TestTrue(TEXT("Simulation tick expires work without any world or wall-clock advance"),
		Fixture->Servers[0].Results == 9 && Fixture->Servers[0].Outcome == EProviderStatus::Failed);
	BeginCloseSpatialUnrealClient(Fixture->Client);
	TestTrue(TEXT("Close requires no server acknowledgement"), IsSpatialUnrealClientNativeQuiescent(Fixture->Client));
	return !HasAnyErrors();
}
}
#endif
