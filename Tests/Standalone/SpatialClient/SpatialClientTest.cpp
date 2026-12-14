#include "SpatialClientTestSupport.h"
namespace Nexus::AIRuntime::Tests
{
bool Preparation()
{
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	FSpatialClientCapacity Capacity{1, 2, 3, 4};
	const auto Saved = Capacity;
	auto Config = ClientConfig();
	auto Small = Limits();
	Small.MaxSnapshotBytes = SpatialClientSnapshotBytes - 1;
	REQUIRE(FSpatialClientSession::Measure(Config, Small, Capacity).Status == ClientStatus::InvalidConfiguration && Capacity == Saved);
	REQUIRE(FSpatialClientSession::Measure(Config, Limits(), Capacity).Status == ClientStatus::Ready && Capacity.OwnedBytes &&
			Capacity.RetainedFlowBytes);
	std::printf("SpatialClient small Owned=%llu Flow=%llu Reserved=%llu Allocations=%llu\n",
				static_cast<unsigned long long>(Capacity.OwnedBytes), static_cast<unsigned long long>(Capacity.RetainedFlowBytes),
				static_cast<unsigned long long>(Capacity.ReservedBytes), static_cast<unsigned long long>(Capacity.AllocationCount));
	FSpatialClientCapacity DefaultCapacity;
	REQUIRE(FSpatialClientSession::Measure({}, FRequestLimits{}, DefaultCapacity).Status == ClientStatus::Ready);
	std::printf(
		"SpatialClient default Owned=%llu Flow=%llu Reserved=%llu Allocations=%llu\n",
		static_cast<unsigned long long>(DefaultCapacity.OwnedBytes), static_cast<unsigned long long>(DefaultCapacity.RetainedFlowBytes),
		static_cast<unsigned long long>(DefaultCapacity.ReservedBytes), static_cast<unsigned long long>(DefaultCapacity.AllocationCount));
	Config.MaxReservedBytes = Capacity.ReservedBytes - 1;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Full && !Server.Ports.Requests.IsClosed() &&
			RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	Config.MaxReservedBytes = Capacity.ReservedBytes;
	REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Ready && Server.Ports.Requests.IsClosed());
	REQUIRE(Client.Close().Status == ClientStatus::Ready);
	FServer Insufficient;
	REQUIRE(Insufficient.Open(Small));
	const auto LimitedBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Insufficient.Ports)).Status == ClientStatus::InvalidConfiguration &&
			!Insufficient.Ports.Requests.IsClosed() && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == LimitedBefore);
	FServer Used;
	REQUIRE(Used.Open());
	FRequestTicket Ticket;
	const std::array<std::byte, 1> Payload{};
	REQUIRE(Used.Ports.Requests.TryRequest({1, 0, SpatialStageId, 1, Payload}, nullptr, Ticket) == ETransportStatus::Success);
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Used.Ports)).Status == ClientStatus::InvalidInput &&
			Used.Ports.Requests.HasIssuedRequests());
	FRequestCutoff Cutoff;
	FOwnedRequest Consumed;
	REQUIRE(Used.Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success &&
			Used.Reader.TryTakeThrough(Cutoff, Consumed) == ETransportStatus::Success);
	FRequestCompletion Completion;
	Completion.Outcome = ERequestOutcome::Stopped;
	Completion.Schema = 1;
	REQUIRE(Used.Writer.Complete(std::move(Consumed), Completion, {}) == ETransportStatus::Success);
	FRequestReply Reply;
	REQUIRE(Used.Ports.Replies.TryReceive(Reply) == ETransportStatus::Success);
	const auto DrainedBefore = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Used.Ports)).Status == ClientStatus::InvalidInput &&
			RuntimeSupport::FFallibleAllocation::AllocationAttempts() == DrainedBefore);
	FServer Closed;
	REQUIRE(Closed.Open());
	Closed.Ports.Requests.RequestClose();
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Closed.Ports)).Status == ClientStatus::Closed);
	return true;
}
bool Lifecycle()
{
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Register(Client, Server, Tile));
	FSpatialClientTileMirror Mirror;
	REQUIRE(Client.ReadTileMirror(Tile, Mirror).Status == ClientStatus::Ready && Mirror.bRegistered &&
			Mirror.Observation.Incarnation == 18);
	const FSpatialRevision Next{{1, 9}, 2, 2, 2};
	REQUIRE(Client.TryRequestRevision(Tile, Next, {101, 102}).Status == ClientStatus::Queued && Cycle(Client, Server, 4));
	REQUIRE(Client.ReadTileMirror(Tile, Mirror).Status == ClientStatus::Ready && Mirror.Observation.Requested == Next);
	REQUIRE(Client.RequestRetireTile(Tile).Status == ClientStatus::Queued && Cycle(Client, Server, 4));
	REQUIRE(Server.Retires == 1 && Client.ReadTileMirror(Tile, Mirror).Status == ClientStatus::StaleToken);
	FSpatialClientTileToken New;
	REQUIRE(Register(Client, Server, New) && New.Generation != Tile.Generation);
	REQUIRE(Client.RequestRetireTile(Tile).Status == ClientStatus::StaleToken);
	REQUIRE(Client.Close().Status == ClientStatus::Ready && Client.TryRequestRevision(New, Next, {}).Status == ClientStatus::Closed);
	return true;
}
bool Queries()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeQueryArtifact());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientQueryToken Token;
	auto Input = Query();
	std::array<FSpatialCoverKey, 128> Exclusions{};
	for (std::size_t Index = 0; Index < Exclusions.size(); ++Index)
	{
		Exclusions[Index] = {Index + 1, 2};
	}
	Input.Excluded = Exclusions;
	REQUIRE(Client.TrySubmitQuery(Input, Token).Status == ClientStatus::Queued);
	Exclusions[0].Edge = 999;
	REQUIRE(Cycle(Client, Server, 12) && Server.Excluded == 128 && Server.FirstExcluded == 1);
	FSpatialClientQueryMirror Mirror;
	REQUIRE(Client.ReadQueryMirror(Token, Mirror).Status == ClientStatus::Ready && Mirror.Observation.Sequence == 1 && Mirror.bResultReady);
	FSpatialClientArtifactLease Artifact;
	REQUIRE(Client.AcquireOwnedResult(Token, Artifact).Status == ClientStatus::Ready);
	FSpatialQueryArtifactView View;
	REQUIRE(Artifact->GetQueryView(View) && View.Rows.size() == 1 && View.Rows[0].Score == 0.75 && Server.Releases == 1);
	FSpatialTerrainArtifactView Wrong;
	Wrong.ContentId = 777;
	REQUIRE(!Artifact->GetTerrainView(Wrong) && Wrong.ContentId == 777);
	REQUIRE(Client.RequestReleaseQuery(Token).Status == ClientStatus::Queued && Cycle(Client, Server, 4));
	REQUIRE(Client.ReadQueryMirror(Token, Mirror).Status == ClientStatus::StaleToken && Client.Close().Status == ClientStatus::Ready);
	bool Read = false;
	std::thread Release(
		[Lease = std::move(Artifact), &Read]() mutable noexcept
		{
			FSpatialQueryArtifactView Copy;
			Read = Lease->GetQueryView(Copy) && Copy.Rows.size() == 1;
			Lease.reset();
		});
	Release.join();
	REQUIRE(Read);
	return true;
}
bool Terrain()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeTerrain());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Register(Client, Server, Tile));
	RuntimeSupport::FBuffer<FSpatialTerrainSample> Samples;
	REQUIRE(Samples.TryResize(4096));
	for (std::size_t Index = 0; Index < Samples.size(); ++Index)
	{
		Samples[Index] = {static_cast<double>(Index), true};
	}
	REQUIRE(Client.TryQueueTerrain(Tile, Revision, {0, 0, 1, 1, 64, 64}, {Samples.data(), Samples.size()}).Status == ClientStatus::Queued);
	Samples[0].Height = -999;
	Samples[4095].Height = -999;
	REQUIRE(Cycle(Client, Server, 4) && Server.TerrainSamples == 4096 && Server.FirstHeight == 0 && Server.LastHeight == 4095);
	REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued && Cycle(Client, Server, 100, 1));
	FSpatialClientArtifactLease Artifact;
	REQUIRE(Client.AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, Artifact).Status == ClientStatus::Ready);
	FSpatialTerrainArtifactView View;
	REQUIRE(Artifact->GetTerrainView(View) && View.Cells.size() == 4096 && Artifact->GetBytes().size() == 139346 &&
			View.FindCell(63.5, 0.5)->Height == 63 && Server.Chunks == (139346 + 3799) / 3800 && Server.Releases == 1);
	return true;
}
bool Retirement()
{
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Tile).Status == ClientStatus::Queued);
	REQUIRE(Client.RequestRetireTile(Tile).Status == ClientStatus::Queued && Cycle(Client, Server, 2) && Server.Registers == 0);
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Tile).Status == ClientStatus::Queued);
	FSpatialClientProgress Progress;
	REQUIRE(Client.Pump({0, 1}, Progress).Status == ClientStatus::Ready && Server.Registers == 0);
	REQUIRE(FSpatialClientTestAccess::Hold(Client));
	bool Retired = false;
	std::thread Thread([&]() noexcept { Retired = Client.RequestRetireTile(Tile).Status == ClientStatus::Queued; });
	Thread.join();
	FSpatialClientTestAccess::Release(Client);
	REQUIRE(Retired && Server.Pump() && Cycle(Client, Server, 5) && Server.Registers == 1 && Server.Retires == 1);
	REQUIRE(FSpatialClientTestAccess::Hold(Client));
	const auto Closed = Client.Close();
	FSpatialClientTestAccess::Release(Client);
	REQUIRE(Closed.Status == ClientStatus::Queued && Client.Pump({}, Progress).Status == ClientStatus::Closed);
	return true;
}
bool Chunks()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeTerrain());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Register(Client, Server, Tile));
	REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued && Cycle(Client, Server, 90));
	FSpatialClientArtifactLease First;
	REQUIRE(Client.AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, First).Status == ClientStatus::Ready);
	for (unsigned Failure = 0; Failure < 3; ++Failure)
	{
		Server.bBadChunk = Failure == 0;
		Server.bWrongPin = Failure == 1;
		Server.bBadTotal = Failure == 2;
		REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued && Cycle(Client, Server, 10));
		FSpatialClientArtifactLease After;
		REQUIRE(Client.AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, After).Status == ClientStatus::Ready &&
				First.get() == After.get() && Server.Releases == Failure + 2);
		FSpatialClientTileMirror Mirror;
		REQUIRE(Client.ReadTileMirror(Tile, Mirror).Status == ClientStatus::Ready &&
				Mirror.LastResult.Status == ClientStatus::ProtocolFailure);
	}
	return true;
}
bool Readers()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeTerrain());
	auto Config = ClientConfig();
	Config.ArtifactSlots = 2;
	Config.MaxTransfers = 1;
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Register(Client, Server, Tile));
	std::array<FSpatialClientArtifactLease, 2> Held;
	for (auto& Lease : Held)
	{
		REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued && Cycle(Client, Server, 90));
		REQUIRE(Client.AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, Lease).Status == ClientStatus::Ready);
	}
	REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Full);
	Held[0].reset();
	REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued && Cycle(Client, Server, 90) &&
			Client.Close().Status == ClientStatus::Ready);
	FServer New;
	REQUIRE(New.Open());
	REQUIRE(Client.HasRetainedArtifacts() && Client.Prepare(Config, std::move(New.Ports)).Status == ClientStatus::Busy);
	std::thread Releaser([Lease = std::move(Held[1])]() mutable noexcept { Lease.reset(); });
	Releaser.join();
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(!Client.HasRetainedArtifacts() && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	REQUIRE(Client.Prepare(Config, std::move(New.Ports)).Status == ClientStatus::Ready);
	return true;
}
bool Demux()
{
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	Server.bBadSchema = true;
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Tile).Status == ClientStatus::Queued);
	FSpatialClientProgress Progress;
	REQUIRE(Client.Pump({}, Progress).Status == ClientStatus::Ready && Server.Pump());
	REQUIRE(Client.Pump({}, Progress).Status == ClientStatus::Ready && Progress.ProtocolFailures == 1 && Progress.bClosed);
	return true;
}
bool Faults()
{
	FSpatialClientCapacity Capacity;
	const auto Config = ClientConfig();
	REQUIRE(FSpatialClientSession::Measure(Config, Limits(), Capacity).Status == ClientStatus::Ready);
	for (std::size_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		FServer Server;
		REQUIRE(Server.Open());
		FSpatialClientSession Client;
		{
			RuntimeSupport::FAllocationFailureScope Failure(Index);
			REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::AllocationFailure &&
					!Server.Ports.Requests.IsClosed());
		}
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Ready);
		REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == Capacity.AllocationCount);
	}
	return true;
}
bool Hot()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeTerrain());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Register(Client, Server, Tile));
	bool Good = false, Calibrated = false;
	std::size_t Attempts = 999, Heap = 999;
	std::thread Owner(
		[&]() noexcept
		{
			RuntimeSupport::FBuffer<std::byte> Calibration;
			const auto Prior = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			Calibrated = Calibration.TryResize(1) && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Prior + 1 &&
						 AITransport::Tests::AllocationProbe::Calibrate();
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				AITransport::Tests::AllocationProbe::Begin();
				Good = Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued &&
					   Cycle(Client, Server, 90);
				FSpatialClientArtifactLease Lease;
				Good &= Client.AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, Lease).Status == ClientStatus::Ready;
				Good &= Client.RequestRetireTile(Tile).Status == ClientStatus::Queued && Cycle(Client, Server, 4) && Server.Retires == 1;
				FSpatialTerrainArtifactView Retained;
				Good &= Lease && Lease->GetTerrainView(Retained) && Retained.Cells.size() == 4096;
				Heap = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	REQUIRE(Good && Calibrated && Attempts == 0 && Heap == 0);
	return true;
}
bool Capacity()
{
	auto Config = ClientConfig();
	Config.MaxOutbox = 1;
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Tile).Status == ClientStatus::Queued);
	FSpatialClientQueryToken Token{999, 999, 999};
	const auto Saved = Token;
	REQUIRE(Client.TrySubmitQuery(Query(), Token).Status == ClientStatus::Full && Token == Saved && Cycle(Client, Server, 4));
	auto Input = Query();
	Input.Sequence = 1;
	REQUIRE(Client.TrySubmitQuery(Input, Token).Status == ClientStatus::InvalidInput && Token == Saved);
	return true;
}
bool Fairness()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeTerrain() && Server.MakeQueryArtifact());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Register(Client, Server, Tile));
	REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued);
	FSpatialClientQueryToken Token;
	REQUIRE(Client.TrySubmitQuery(Query(), Token).Status == ClientStatus::Queued);
	REQUIRE(Client.TryRequestRevision(Tile, Revision, {101, 101}).Status == ClientStatus::Queued && Cycle(Client, Server, 140, 1));
	FSpatialClientTileMirror A;
	FSpatialClientQueryMirror B;
	REQUIRE(Client.ReadTileMirror(Tile, A).Status == ClientStatus::Ready && A.Observation.Providers.ProjectionProvider == 101 &&
			Client.ReadQueryMirror(Token, B).Status == ClientStatus::Ready && B.bResultReady);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
int main(int Argc, char** Argv)
{
	if (Argc != 2)
	{
		return 2;
	}
	using namespace Nexus::AIRuntime::Tests;
	const std::string_view Case = Argv[1];
	const std::array<std::pair<std::string_view, bool (*)()>, 29> Cases{{
		{"preparation", Preparation},
		{"lifecycle", Lifecycle},
		{"query", Queries},
		{"terrain", Terrain},
		{"retirement", Retirement},
		{"capacity", Capacity},
		{"demux", Demux},
		{"chunks", Chunks},
		{"readers", Readers},
		{"faults", Faults},
		{"fairness", Fairness},
		{"hot", Hot},
		{"manual", [] { return Actual(false); }},
		{"native", [] { return Actual(true); }},
		{"full", FullRetry},
		{"copies", NestedCopies},
		{"snapshot", UnexpectedSnapshot},
		{"disabled", Disabled},
		{"rollback", ReprepareRollback},
		{"parity", Parity},
		{"exhaustion", Exhaustion},
		{"inputRetention", InputRetention},
		{"closeFence", CloseFence},
		{"cleanupFlood", CleanupFlood},
		{"rotationFlood", RotationFlood},
		{"finalCounters", FinalCounters},
		{"retireAcquire", RetireAcquisitionFence},
		{"readbackFailure", ReadbackFailure},
		{"typedReads", [] { return Actual(false, nullptr, true); }},
	}};
	for (const auto& Entry : Cases)
	{
		if (Entry.first == Case)
		{
			return Entry.second() ? 0 : 1;
		}
	}
	return 2;
}
