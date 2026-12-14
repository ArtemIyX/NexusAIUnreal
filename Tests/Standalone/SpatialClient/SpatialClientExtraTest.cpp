#include "SpatialClientTestSupport.h"
namespace Nexus::AIRuntime::Tests
{
bool Parity()
{
	FSpatialClientArtifactLease Manual, Native;
	REQUIRE(Actual(false, &Manual) && Actual(true, &Native));
	REQUIRE(std::ranges::equal(Manual->GetBytes(), Native->GetBytes()));
	return true;
}
bool Exhaustion()
{
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	auto& State = FSpatialClientTestAccess::Get(Client);
	State.Sequence = UINT64_MAX;
	FSpatialClientProgress Progress;
	Progress.Submitted = 777;
	REQUIRE(Client.Pump({}, Progress).Status == ClientStatus::IdentityExhausted && Progress.Submitted == 777 &&
			State.Sequence == UINT64_MAX);
	REQUIRE(Client.Close().Status == ClientStatus::Ready);
	return true;
}
bool InputRetention()
{
	FServer Old, Fresh;
	REQUIRE(Old.Open() && Fresh.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Old.Ports)).Status == ClientStatus::Ready);
	FSpatialClientQueryToken QueryToken;
	FSpatialClientProgress Progress;
	REQUIRE(Client.TrySubmitQuery(Query(), QueryToken).Status == ClientStatus::Queued &&
			Client.Pump({0, 1}, Progress).Status == ClientStatus::Ready && Progress.Submitted == 1);
	REQUIRE(Client.Close().Status == ClientStatus::Ready && Client.HasRetainedArtifacts());
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Fresh.Ports)).Status == ClientStatus::Busy &&
			RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before && !Fresh.Ports.Requests.IsClosed());
	REQUIRE(Old.Writer.DrainAndClose(ERequestOutcome::Stopped, 1) == ETransportStatus::Success);
	REQUIRE(!Client.HasRetainedArtifacts());
	REQUIRE(FSpatialClientTestAccess::Hold(Client));
	const bool Conservative = Client.HasRetainedArtifacts();
	FSpatialClientTestAccess::Release(Client);
	REQUIRE(Conservative && Client.Prepare(ClientConfig(), std::move(Fresh.Ports)).Status == ClientStatus::Ready);
	return true;
}
bool RetireAcquisitionFence()
{
	FSpatialClientArtifactLease TerrainLease, QueryLease;
	{
		FServer Server;
		REQUIRE(Server.Open() && Server.MakeTerrain() && Server.MakeQueryArtifact());
		FSpatialClientSession Client;
		REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
		FSpatialClientTileToken Tile;
		REQUIRE(Register(Client, Server, Tile));
		REQUIRE(Client.TryReadPublication(Tile, ESpatialPublication::Terrain).Status == ClientStatus::Queued && Cycle(Client, Server, 90));
		REQUIRE(Client.AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, TerrainLease).Status == ClientStatus::Ready);
		FSpatialClientQueryToken QueryToken;
		REQUIRE(Client.TrySubmitQuery(Query(), QueryToken).Status == ClientStatus::Queued && Cycle(Client, Server, 12));
		REQUIRE(Client.AcquireOwnedResult(QueryToken, QueryLease).Status == ClientStatus::Ready);
		const auto ServerSequence = Server.LastSequence;
		const auto ClientSequence = FSpatialClientTestAccess::Get(Client).Sequence;
		REQUIRE(Client.RequestRetireTile(Tile).Status == ClientStatus::Queued &&
				Client.RequestReleaseQuery(QueryToken).Status == ClientStatus::Queued);
		auto PublicationOut = QueryLease;
		auto ResultOut = TerrainLease;
		REQUIRE(Client.AcquireOwnedPublication(Tile, ESpatialPublication::Terrain, PublicationOut).Status == ClientStatus::StaleToken &&
				PublicationOut.get() == QueryLease.get());
		REQUIRE(Client.AcquireOwnedResult(QueryToken, ResultOut).Status == ClientStatus::StaleToken &&
				ResultOut.get() == TerrainLease.get());
		FSpatialClientTileMirror TileMirror;
		FSpatialClientQueryMirror QueryMirror;
		REQUIRE(Client.ReadTileMirror(Tile, TileMirror).Status == ClientStatus::Ready && TileMirror.bRetiring &&
				Client.ReadQueryMirror(QueryToken, QueryMirror).Status == ClientStatus::Ready && QueryMirror.bReleasing);
		REQUIRE(Server.LastSequence == ServerSequence && FSpatialClientTestAccess::Get(Client).Sequence == ClientSequence &&
				Server.Retires == 0 && Server.QueryReleases == 0);
		FSpatialTerrainArtifactView Terrain;
		FSpatialQueryArtifactView QueryResult;
		REQUIRE(TerrainLease->GetTerrainView(Terrain) && Terrain.Cells.size() == 4096 && QueryLease->GetQueryView(QueryResult) &&
				QueryResult.Rows[0].Score == 0.75);
	}
	bool Usable = false;
	std::thread Releaser(
		[Terrain = std::move(TerrainLease), Query = std::move(QueryLease), &Usable]() mutable noexcept
		{
			FSpatialTerrainArtifactView TerrainView;
			FSpatialQueryArtifactView QueryView;
			Usable = Terrain->GetTerrainView(TerrainView) && TerrainView.Cells.size() == 4096 && Query->GetQueryView(QueryView) &&
					 QueryView.Rows[0].Score == 0.75;
			Terrain.reset();
			Query.reset();
		});
	Releaser.join();
	REQUIRE(Usable);
	return true;
}
bool CloseFence()
{
	using namespace AITransport::Tests::RequestTestHooks;
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Tile).Status == ClientStatus::Queued);
	ArmBeforePublish();
	FSpatialClientResult PumpResult;
	FSpatialClientProgress Progress;
	std::thread Sender([&]() noexcept { PumpResult = Client.Pump({0, 1}, Progress); });
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (!BeforePublishReached() && std::chrono::steady_clock::now() < Deadline)
	{
		std::this_thread::yield();
	}
	const bool Reached = BeforePublishReached();
	const auto Closed = Client.Close();
	const bool Fenced = FSpatialClientTestAccess::Get(Client).Ports.Requests.IsClosed();
	ReleaseBeforePublish();
	Sender.join();
	REQUIRE(Reached && Fenced && Closed.Status == ClientStatus::Queued && PumpResult.Status == ClientStatus::Ready &&
			Progress.Submitted == 0 && Progress.bClosed);
	FRequestCutoff Cutoff;
	FOwnedRequest Request;
	REQUIRE(Server.Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success && Cutoff.IsClosed() &&
			Server.Reader.TryTakeThrough(Cutoff, Request) != ETransportStatus::Success);

	FServer Published;
	REQUIRE(Published.Open());
	FSpatialClientSession Other;
	REQUIRE(Other.Prepare(ClientConfig(), std::move(Published.Ports)).Status == ClientStatus::Ready);
	REQUIRE(Other.TryRegisterTile({Revision, {}}, Tile).Status == ClientStatus::Queued &&
			Other.Pump({0, 1}, Progress).Status == ClientStatus::Ready && Progress.Submitted == 1);
	REQUIRE(Other.Close().Status == ClientStatus::Ready);
	REQUIRE(Published.Reader.CaptureCutoff(Cutoff) == ETransportStatus::Success && Cutoff.IsClosed() &&
			Published.Reader.TryTakeThrough(Cutoff, Request) == ETransportStatus::Success);
	FRequestCompletion Completion;
	Completion.Outcome = ERequestOutcome::Stopped;
	Completion.Schema = 1;
	REQUIRE(Published.Writer.Complete(std::move(Request), Completion, {}) == ETransportStatus::Success);
	return true;
}
bool CleanupFlood()
{
	for (bool QueryCleanup : {false, true})
	{
		FServer Server;
		REQUIRE(Server.Open());
		auto Config = ClientConfig();
		Config.MaxOutbox = 1;
		Config.ArtifactSlots = 0;
		Config.MaxTransfers = 0;
		FSpatialClientSession Client;
		REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Ready);
		FSpatialClientTileToken Flood, Retired;
		REQUIRE(Register(Client, Server, Flood));
		FSpatialClientQueryToken QueryToken;
		if (QueryCleanup)
		{
			REQUIRE(Client.TrySubmitQuery(Query(), QueryToken).Status == ClientStatus::Queued && Cycle(Client, Server, 4));
			REQUIRE(Client.RequestReleaseQuery(QueryToken).Status == ClientStatus::Queued);
		}
		else
		{
			const FSpatialRevision Other{{1, 10}, 1, 1, 1};
			REQUIRE(Client.TryRegisterTile({Other, {}}, Retired).Status == ClientStatus::Queued && Cycle(Client, Server, 4));
			REQUIRE(Client.RequestRetireTile(Retired).Status == ClientStatus::Queued);
		}
		for (unsigned Index = 0; Index < 24; ++Index)
		{
			const auto Filled = Client.TryRequestRevision(Flood, Revision, {100, 100});
			REQUIRE(Filled.Status == ClientStatus::Queued || Filled.Status == ClientStatus::Full);
			REQUIRE(Cycle(Client, Server, 1, 1));
		}
		if (QueryCleanup)
		{
			FSpatialClientQueryMirror Mirror;
			REQUIRE(Server.QueryReleases == 1 && Client.ReadQueryMirror(QueryToken, Mirror).Status == ClientStatus::StaleToken);
		}
		else
		{
			FSpatialClientTileMirror Mirror;
			REQUIRE(Server.Retires == 1 && Client.ReadTileMirror(Retired, Mirror).Status == ClientStatus::StaleToken);
		}
	}
	return true;
}
bool RotationFlood()
{
	FServer Server;
	REQUIRE(Server.Open());
	auto Config = ClientConfig();
	Config.MaxOutbox = 2;
	Config.ArtifactSlots = 0;
	Config.MaxTransfers = 0;
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Flood, Waiting;
	REQUIRE(Register(Client, Server, Flood));
	const FSpatialRevision Other{{1, 10}, 1, 1, 1};
	REQUIRE(Client.TryRegisterTile({Other, {}}, Waiting).Status == ClientStatus::Queued && Cycle(Client, Server, 4));
	REQUIRE(Client.TryRequestRevision(Flood, Revision, {100, 100}).Status == ClientStatus::Queued &&
			Client.TryRequestRevision(Waiting, Other, {100, 100}).Status == ClientStatus::Queued);
	for (unsigned Index = 0; Index < 24; ++Index)
	{
		REQUIRE(Cycle(Client, Server, 1, 1));
		const auto Refill = Client.TryRequestRevision(Flood, Revision, {100, 100});
		REQUIRE(Refill.Status == ClientStatus::Queued || Refill.Status == ClientStatus::Full);
	}
	REQUIRE(Server.RevisionRequests[9] > 1 && Server.RevisionRequests[10] == 1);
	return true;
}
bool FinalCounters()
{
	// Two accepted sends reach MAX; receive one and explicitly detach the remaining local promise.
	{
		FServer Server;
		REQUIRE(Server.Open());
		FSpatialClientSession Client;
		REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
		auto& State = FSpatialClientTestAccess::Get(Client);
		State.Sequence = UINT64_MAX - 2;
		Server.LastSequence = UINT64_MAX - 2;
		FSpatialClientTileToken First, Last;
		const FSpatialRevision Other{{1, 10}, 1, 1, 1};
		REQUIRE(Client.TryRegisterTile({Revision, {}}, First).Status == ClientStatus::Queued &&
				Client.TryRegisterTile({Other, {}}, Last).Status == ClientStatus::Queued);
		FSpatialClientProgress Progress;
		REQUIRE(Client.Pump({0, 2}, Progress).Status == ClientStatus::Ready && Progress.Submitted == 2 && State.Sequence == UINT64_MAX &&
				State.PendingCount() == 2 && Server.Pump());
		Progress.Submitted = 777;
		REQUIRE(Client.Pump({1, 0}, Progress).Status == ClientStatus::IdentityExhausted && Progress.Submitted == 777 && State.bClosed &&
				State.PendingCount() == 0 && State.Ports.Requests.IsClosed());
		REQUIRE(State.ReplyScratch.Metadata.Sequence == UINT64_MAX - 1 &&
				State.ReplyScratch.Completion.Outcome == ERequestOutcome::Completed && State.Tiles[First.Slot].Mirror.bRegistered &&
				!State.Tiles[Last.Slot].Mirror.bRegistered);
		FSpatialClientTileMirror Mirror;
		REQUIRE(Client.ReadTileMirror(First, Mirror).Status == ClientStatus::Closed &&
				Client.ReadTileMirror(Last, Mirror).Status == ClientStatus::Closed);
		FRequestReply Remaining;
		REQUIRE(State.Ports.Replies.TryReceive(Remaining) == ETransportStatus::Success && Remaining.Metadata.Sequence == UINT64_MAX &&
				Remaining.Completion.Outcome == ERequestOutcome::Completed);
	}
	// The actual final snapshot publication is accepted; its terminal is drained before the fatal fence.
	{
		FServer Server;
		REQUIRE(Server.Open() && Server.MakeQueryArtifact());
		FSpatialClientSession Client;
		REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
		FSpatialClientQueryToken First, Last;
		REQUIRE(Client.TrySubmitQuery(Query(), First).Status == ClientStatus::Queued && Cycle(Client, Server, 12));
		FSpatialClientArtifactLease Held;
		REQUIRE(Client.AcquireOwnedResult(First, Held).Status == ClientStatus::Ready);
		auto& State = FSpatialClientTestAccess::Get(Client);
		State.SnapshotRevision = UINT64_MAX - 1;
		FSpatialClientTileToken PendingTile;
		REQUIRE(Client.TryReadQuery(First).Status == ClientStatus::Ready &&
				Client.TryRegisterTile({Revision, {}}, PendingTile).Status == ClientStatus::Queued &&
				Client.TrySubmitQuery(Query(), Last).Status == ClientStatus::Queued);
		FSpatialClientProgress Progress;
		REQUIRE(Client.Pump({0, 8}, Progress).Status == ClientStatus::Ready && State.SnapshotRevision == UINT64_MAX &&
				State.PendingCount() >= 2 && Server.Pump() && Server.LastInputRevision == UINT64_MAX);
		Progress.Submitted = 888;
		REQUIRE(Client.Pump({16, 0}, Progress).Status == ClientStatus::IdentityExhausted && Progress.Submitted == 888 && State.bClosed &&
				State.PendingCount() == 0 && State.Queries[Last.Slot].Mirror.bSubmitted);
		FSpatialClientQueryMirror Mirror;
		REQUIRE(Client.ReadQueryMirror(Last, Mirror).Status == ClientStatus::Closed);
		FSpatialQueryArtifactView View;
		REQUIRE(Held->GetQueryView(View) && View.Rows.size() == 1 && View.Rows[0].Score == 0.75);
	}
	return true;
}
bool ReadbackFailure()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeQueryArtifact());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientQueryToken GoodToken;
	FSpatialClientProgress Progress;
	REQUIRE(Client.TrySubmitQuery(Query(), GoodToken).Status == ClientStatus::Queued &&
			Client.Pump({0, 1}, Progress).Status == ClientStatus::Ready && Server.Pump() &&
			Client.Pump({1, 0}, Progress).Status == ClientStatus::Ready);
	auto& State = FSpatialClientTestAccess::Get(Client);
	// Represents a read already queued when the terminal observation became visible.
	FSpatialQueryCommandView ExistingRead;
	ExistingRead.Kind = ESpatialQueryCommand::Read;
	ExistingRead.Incarnation = State.Queries[GoodToken.Slot].Mirror.Observation.Incarnation;
	REQUIRE(State.Enqueue(ExistingRead, {GoodToken.Generation, GoodToken.Slot, true}, 2).Status == ClientStatus::Queued);
	REQUIRE(Client.Pump({0, 1}, Progress).Status == ClientStatus::Ready && Progress.Submitted == 1);
	REQUIRE(Client.Pump({0, 1}, Progress).Status == ClientStatus::Ready && Progress.Submitted == 1 && State.PendingCount() == 2);
	REQUIRE(Server.Pump() && Cycle(Client, Server, 12));
	FSpatialClientArtifactLease Original;
	REQUIRE(Client.AcquireOwnedResult(GoodToken, Original).Status == ClientStatus::Ready);
	Server.QueryBytes[0] = std::byte{0};
	bool Good = false, Calibrated = false;
	std::size_t Attempts = 999, Heap = 999;
	auto Exercise = [&]() noexcept -> bool
	{
		FSpatialClientQueryToken Bad;
		REQUIRE(Client.TrySubmitQuery(Query(), Bad).Status == ClientStatus::Queued && Cycle(Client, Server, 12));
		auto Out = Original;
		const auto Failure = Client.AcquireOwnedResult(Bad, Out);
		REQUIRE(Failure.Status == ClientStatus::ProtocolFailure && Out.get() == Original.get() && Server.Releases == 2);
		FSpatialClientQueryMirror Mirror;
		REQUIRE(Client.ReadQueryMirror(Bad, Mirror).Status == ClientStatus::Ready &&
				Mirror.LastResult.Status == ClientStatus::ProtocolFailure);
		const auto Sequence = State.Sequence;
		REQUIRE(Client.TryReadQuery(Bad).Status == ClientStatus::Ready && State.Sequence == Sequence);
		FSpatialQueryCommandView LaterRead;
		LaterRead.Kind = ESpatialQueryCommand::Read;
		LaterRead.Incarnation = Mirror.Observation.Incarnation;
		REQUIRE(State.Enqueue(LaterRead, {Bad.Generation, Bad.Slot, true}, Mirror.LastOperation + 1).Status == ClientStatus::Queued &&
				Cycle(Client, Server, 4));
		REQUIRE(Client.ReadQueryMirror(Bad, Mirror).Status == ClientStatus::Ready && Mirror.LastResult.Status == ClientStatus::Ready);
		const auto StillFailed = Client.AcquireOwnedResult(Bad, Out);
		REQUIRE(StillFailed.Status == Failure.Status && StillFailed.Server.Status == Failure.Server.Status &&
				StillFailed.Server.Spatial == Failure.Server.Spatial && StillFailed.Server.Provider == Failure.Server.Provider &&
				StillFailed.Outcome == Failure.Outcome && StillFailed.Operation == Failure.Operation && Out.get() == Original.get());
		FSpatialQueryArtifactView View;
		REQUIRE(Original->GetQueryView(View) && View.Rows.size() == 1 && View.Rows[0].Score == 0.75);
		FSpatialClientProgress Final;
		REQUIRE(Client.Pump({16, 0}, Final).Status == ClientStatus::Ready && Final.Transfers == 0);
		return true;
	};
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
				Good = Exercise();
				Heap = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	REQUIRE(Good && Calibrated && Attempts == 0 && Heap == 0);
	return true;
}
bool FullRetry()
{
	auto RequestLimits = Limits();
	RequestLimits.RequestQueueSlots = 1;
	FServer Server;
	REQUIRE(Server.Open(RequestLimits) && Server.MakeQueryArtifact());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientQueryToken A, B;
	REQUIRE(Client.TrySubmitQuery(Query(), A).Status == ClientStatus::Queued &&
			Client.TrySubmitQuery(Query(), B).Status == ClientStatus::Queued);
	FSpatialClientProgress Progress;
	REQUIRE(Client.Pump({0, 8}, Progress).Status == ClientStatus::Ready && Progress.Submitted == 1);
	auto& State = FSpatialClientTestAccess::Get(Client);
	REQUIRE(State.Sequence == 1 && State.PendingCount() == 1 && State.RetrySnapshot.IsValid());
	const auto Snapshot = State.RetrySnapshot.GetKey();
	for (unsigned Index = 0; Index < 8; ++Index)
	{
		REQUIRE(Client.Pump({0, 8}, Progress).Status == ClientStatus::Ready && Progress.Submitted == 0 && State.Sequence == 1 &&
				State.RetrySnapshot.GetKey() == Snapshot);
	}
	REQUIRE(Server.Pump() && Cycle(Client, Server, 30) && Server.QuerySubmits == 2);
	FSpatialClientQueryMirror First, Second;
	REQUIRE(Client.ReadQueryMirror(A, First).Status == ClientStatus::Ready &&
			Client.ReadQueryMirror(B, Second).Status == ClientStatus::Ready && First.Observation.Sequence == 1 &&
			Second.Observation.Sequence == 2 && First.bResultReady && Second.bResultReady);
	return true;
}
bool NestedCopies()
{
	FServer Server;
	REQUIRE(Server.Open() && Server.MakeQueryArtifact());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Tile).Status == ClientStatus::Queued);
	auto Input = Query();
	std::array<FSpatialObservationSample, 8> Samples{};
	for (std::size_t Index = 0; Index < Samples.size(); ++Index)
	{
		Samples[Index] = {{static_cast<double>(Index + 5), 1, 2}, 1};
	}
	FSpatialRuntimeOverwatch Overwatch;
	Overwatch.Definition.Id = 19;
	Overwatch.Samples = Samples;
	Input.Overwatch = Overwatch;
	FSpatialClientQueryToken Token, Unchanged{99, 99, 99};
	REQUIRE(Client.TrySubmitQuery(Input, Unchanged).Status == ClientStatus::InvalidInput && Unchanged.Session == 99);
	REQUIRE(Client.TrySubmitQuery(Tile, Input, Token).Status == ClientStatus::Queued);
	Samples[0].Aim.X = -900;
	REQUIRE(Cycle(Client, Server, 16) && Server.Samples == 8 && Server.FirstAim == 5 && Server.LastTileIncarnation == 18);
	return true;
}
bool UnexpectedSnapshot()
{
	FServer Server;
	REQUIRE(Server.Open());
	FSpatialClientSession Client;
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Server.Ports)).Status == ClientStatus::Ready);
	FSpatialClientTileToken Tile;
	REQUIRE(Register(Client, Server, Tile));
	Server.bReplySnapshot = true;
	FSpatialClientProgress Progress;
	REQUIRE(Client.Pump({}, Progress).Status == ClientStatus::Ready && Server.Pump());
	REQUIRE(Client.Pump({1, 0}, Progress).Status == ClientStatus::Ready && Progress.ProtocolFailures == 1);
	REQUIRE(!Server.Responses.HasExternalReferences());
	FSnapshotLease Lease;
	REQUIRE(Server.Responses.TryAcquireLatest(Lease) == ETransportStatus::Success);
	REQUIRE(Client.Close().Status == ClientStatus::Ready);
	return true;
}
bool Disabled()
{
	for (bool TileOnly : {false, true})
	{
		FServer Server;
		REQUIRE(Server.Open());
		auto Config = ClientConfig();
		Config.MaxTiles = TileOnly ? 2 : 0;
		Config.MaxQueries = TileOnly ? 0 : 2;
		Config.ArtifactSlots = 0;
		FSpatialClientSession Client;
		FSpatialClientCapacity Capacity;
		REQUIRE(FSpatialClientSession::Measure(Config, Limits(), Capacity).Status == ClientStatus::Ready);
		const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		REQUIRE(Client.Prepare(Config, std::move(Server.Ports)).Status == ClientStatus::Ready);
		REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before == Capacity.AllocationCount);
		REQUIRE(Client.Close().Status == ClientStatus::Ready);
	}
	return true;
}
bool ReprepareRollback()
{
	FSpatialClientSession Client;
	{
		FServer Old;
		REQUIRE(Old.Open() && Client.Prepare(ClientConfig(), std::move(Old.Ports)).Status == ClientStatus::Ready);
		REQUIRE(Client.Close().Status == ClientStatus::Ready);
	}
	FServer Fresh;
	REQUIRE(Fresh.Open());
	{
		RuntimeSupport::FAllocationFailureScope Failure(0);
		REQUIRE(Client.Prepare(ClientConfig(), std::move(Fresh.Ports)).Status == ClientStatus::AllocationFailure &&
				!Fresh.Ports.Requests.IsClosed());
	}
	FSpatialClientTileToken Out{999, 999, 999};
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Out).Status == ClientStatus::Closed && Out.Session == 999);
	REQUIRE(Client.Prepare(ClientConfig(), std::move(Fresh.Ports)).Status == ClientStatus::Ready);
	REQUIRE(Client.TryRegisterTile({Revision, {}}, Out).Status == ClientStatus::Queued);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
