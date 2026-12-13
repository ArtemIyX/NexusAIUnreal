#pragma once
#include "AIRuntime/SpatialClientSession.h"
#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeWorker.h"
#include "SpatialClientState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include "../AITransport/RequestTestHooks.h"
#include <array>
#include <barrier>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <thread>

namespace Nexus::AIRuntime::Tests
{
using namespace Spatial;
using namespace AITransport;
using ClientStatus = ESpatialClientStatus;
#define REQUIRE(...)                                                                                                                       \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
constexpr FSpatialRevision Revision{{1, 9}, 1, 1, 1};
inline FSpatialClientConfig ClientConfig()
{
	FSpatialClientConfig Value;
	Value.MaxTiles = 2;
	Value.MaxQueries = 2;
	Value.MaxOutbox = 8;
	Value.MaxPending = 4;
	Value.ArtifactSlots = 3;
	Value.MaxTransfers = 2;
	return Value;
}
inline FRequestLimits Limits()
{
	FRequestLimits Value;
	Value.MaxOutstanding = 8;
	Value.RequestQueueSlots = 8;
	Value.CancelQueueSlots = 8;
	Value.TraceRecords = 0;
	Value.MaxSnapshotBytes = SpatialClientSnapshotBytes;
	Value.InputSnapshotClones = 0;
	return Value;
}
inline FSpatialRuntimeQueryRequest Query()
{
	FSpatialRuntimeQueryRequest Value;
	Value.Source = ESpatialQueryInputSource::NavigationFallback;
	Value.Revision = Revision;
	Value.Definition.Id = 7;
	Value.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	Value.Definition.Weights = {0, 0, 0, 0, 1};
	Value.Definition.bAllowsNavFallback = true;
	Value.Definition.Radius = 1;
	Value.Definition.MinCoverage = 0;
	Value.Definition.ResultLimit = 1;
	Value.Definition.RayLimit = 1024;
	Value.Origin = {{0, 0, 0}, 1};
	Value.Target = {0, 3, 0};
	Value.bProjectOrigin = false;
	Value.Providers = {100, 100, 100};
	return Value;
}
struct FSpatialClientTestAccess
{
	static FSpatialClientState& Get(FSpatialClientSession& Session)
	{
		return *Session.State;
	}
	static bool Hold(FSpatialClientSession& Session)
	{
		return !Session.Gate.test_and_set(std::memory_order_acquire);
	}
	static void Release(FSpatialClientSession& Session)
	{
		Session.Gate.clear(std::memory_order_release);
	}
};
struct FServer
{
	FRequestChannel Channel;
	FSpatialClientPorts Ports;
	FRequestReader Reader;
	FReplyWriter Writer;
	FSpatialCommandScratch TileScratch;
	FSpatialQueryCommandScratch QueryScratch;
	RuntimeSupport::FBuffer<std::byte> QueryBytes, TerrainBytes;
	std::array<FSpatialTileObservation, 16> TileStates{};
	std::array<std::uint32_t, 16> RevisionRequests{};
	std::uint64_t QueryReleases = 0, LastInputRevision = 0;
	std::array<FSpatialQueryObservation, 16> Queries{};
	std::uint64_t Tick = 0, LastSequence = 0, Registers = 0, Retires = 0, Releases = 0, Chunks = 0;
	std::uint32_t TerrainSamples = 0, Excluded = 0, Samples = 0;
	std::uint64_t QuerySubmits = 0, FirstExcluded = 0, LastTileIncarnation = 0;
	double FirstAim = 0;
	double FirstHeight = 0, LastHeight = 0;
	bool bBadChunk = false, bBadTotal = false, bBadSchema = false, bReplySnapshot = false, bWrongPin = false;
	FSnapshotStore Responses;
	bool Open(FRequestLimits InLimits = Limits())
	{
		return Channel.Prepare(InLimits, {77, 1, 0}, {77, 10, 1}, {77, 99, 1}) == ETransportStatus::Success &&
			   Channel.OpenRoles(Ports.Requests, Ports.Replies, Reader, Writer) == ETransportStatus::Success &&
			   Responses.Prepare({2, 16, 8, 1024}) == ETransportStatus::Success;
	}
	bool MakeQueryArtifact()
	{
		if (!QueryBytes.TryResize(SpatialQueryMaxArtifactBytes))
		{
			return false;
		}
		FSpatialRuntimeQueryResult Result;
		Result.Value.Revision = Revision;
		Result.Value.DefinitionId = 7;
		Result.DefinitionRevision = 9;
		Result.Value.Count = 1;
		Result.Value.Rows[0].Location = {{1, 2, 0}, 1};
		Result.Value.Rows[0].Eye = {1, 2, 1};
		Result.Value.Rows[0].Score = 0.75;
		Result.Value.Stats.Generated = 1;
		std::size_t Written = 0;
		return EncodeSpatialQueryArtifact(Result, {QueryBytes.data(), QueryBytes.size()}, Written) == ERuntimeStatus::Ready &&
			   QueryBytes.TryResize(Written);
	}
	bool MakeTerrain()
	{
		RuntimeSupport::FBuffer<FSpatialTerrainSample> Heights;
		if (!Heights.TryResize(4096))
		{
			return false;
		}
		for (std::size_t Index = 0; Index < Heights.size(); ++Index)
		{
			Heights[Index] = {static_cast<double>(Index % 64), true};
		}
		FSpatialTerrainLease Terrain;
		return FSpatialTerrainTile::Build(Revision, {0, 0, 1, 1, 64, 64}, {Heights.data(), Heights.size()}, Terrain) ==
				   ESpatialStatus::Ready &&
			   TerrainBytes.TryAssign(Terrain->GetBytes().begin(), Terrain->GetBytes().end()) && TerrainBytes.size() == 139346;
	}
	bool Pump()
	{
		FRequestCutoff Cutoff;
		if (Reader.CaptureCutoff(Cutoff) != ETransportStatus::Success)
		{
			return false;
		}
		++Tick;
		for (;;)
		{
			FOwnedRequest Request;
			const auto Taken = Reader.TryTakeThrough(Cutoff, Request);
			if (Taken == ETransportStatus::Empty || Taken == ETransportStatus::Closed)
			{
				return true;
			}
			if (Taken != ETransportStatus::Success)
			{
				return false;
			}
			const auto Meta = Request.GetMetadata();
			if (Meta.Sequence != LastSequence + 1)
			{
				return false;
			}
			LastSequence = Meta.Sequence;
			FRequestSnapshotView Snapshot;
			if (Request.GetSnapshotView(Snapshot) != ETransportStatus::Success)
			{
				return false;
			}
			if (Snapshot.bPresent)
			{
				LastInputRevision = Snapshot.Key.Revision;
			}
			std::array<std::byte, 4096> Bytes;
			std::size_t Written = 0;
			const bool bQuery = Meta.Schema == static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command);
			if (bQuery)
			{
				FSpatialQueryCommandView Command;
				if (DecodeSpatialQueryCommand(Request.GetPayload(), Snapshot.Bytes, QueryScratch, Command) != ERuntimeStatus::Ready)
				{
					return false;
				}
				FSpatialQueryCommandReply Reply;
				Reply.Kind = Command.Kind;
				Reply.Tick = Tick;
				auto Index = Command.Kind == ESpatialQueryCommand::Submit ? Command.Query.Sequence : Command.Incarnation - 100;
				if (Command.Kind == ESpatialQueryCommand::ReadChunk || Command.Kind == ESpatialQueryCommand::ReleasePin)
				{
					Index = Command.Pin - 500;
				}
				if (Index == 0 || Index >= Queries.size())
				{
					return false;
				}
				auto& Observation = Queries[Index];
				if (Command.Kind == ESpatialQueryCommand::Submit)
				{
					Observation.Sequence = Command.Query.Sequence;
					Observation.Incarnation = 100 + Observation.Sequence;
					Observation.Revision = Command.Query.Revision;
					Observation.DefinitionId = 7;
					Observation.DefinitionRevision = 9;
					Observation.Status = ESpatialStatus::Ready;
					Excluded = static_cast<std::uint32_t>(Command.Query.Excluded.size());
					FirstExcluded = Excluded ? Command.Query.Excluded[0].Edge : 0;
					Samples = Command.Query.Overwatch ? static_cast<std::uint32_t>(Command.Query.Overwatch->Samples.size()) : 0;
					FirstAim = Samples ? Command.Query.Overwatch->Samples[0].Aim.X : 0;
					LastTileIncarnation = Command.Query.TileIncarnation;
					++QuerySubmits;
				}
				Observation.Tick = Tick;
				Reply.Query = Observation;
				if (Command.Kind == ESpatialQueryCommand::PinResult)
				{
					Reply.Pin = {{10, 1, 1}, 500 + Index};
					Reply.TotalBytes = static_cast<std::uint32_t>(QueryBytes.size());
				}
				if (Command.Kind == ESpatialQueryCommand::ReadChunk)
				{
					++Chunks;
					Reply.Pin = {{10, 1, 1}, Command.Pin};
					Reply.Offset = Command.Offset;
					Reply.TotalBytes = static_cast<std::uint32_t>(QueryBytes.size());
					const auto Count = (std::min)(std::size_t(Command.Length), QueryBytes.size() - Command.Offset);
					Reply.Chunk = std::span<const std::byte>{QueryBytes.data(), QueryBytes.size()}.subspan(Command.Offset, Count);
					if (bBadChunk)
					{
						++Reply.Offset;
						bBadChunk = false;
					}
					if (bWrongPin)
					{
						++Reply.Pin.Generation;
						bWrongPin = false;
					}
					if (bBadTotal)
					{
						++Reply.TotalBytes;
						bBadTotal = false;
					}
				}
				if (Command.Kind == ESpatialQueryCommand::Release)
				{
					++QueryReleases;
				}
				if (Command.Kind == ESpatialQueryCommand::ReleasePin)
				{
					++Releases;
				}
				if (EncodeSpatialQueryReply(Reply, Bytes, Written) != ERuntimeStatus::Ready)
				{
					return false;
				}
			}
			else
			{
				FSpatialCommandView Command;
				if (DecodeSpatialCommand(Request.GetPayload(), Snapshot.Bytes, TileScratch, Command) != ERuntimeStatus::Ready)
				{
					return false;
				}
				auto& Tile = TileStates[Command.Tile.Tile % TileStates.size()];
				FSpatialCommandReply Reply;
				Reply.Kind = Command.Kind;
				Reply.Tick = Tick;
				if (Command.Kind == ESpatialCommand::Register)
				{
					++Registers;
					Tile.Key = Command.Tile;
					Tile.Incarnation = 17 + Registers;
					Tile.Requested = Command.Revision;
					Tile.Providers = Command.Providers;
				}
				if (Command.Kind == ESpatialCommand::RequestRevision)
				{
					++RevisionRequests[Command.Tile.Tile % RevisionRequests.size()];
					Tile.Requested = Command.Revision;
					Tile.Providers = Command.Providers;
				}
				if (Command.Kind == ESpatialCommand::QueueTerrain)
				{
					TerrainSamples = static_cast<std::uint32_t>(Command.Samples.size());
					FirstHeight = Command.Samples.front().Height;
					LastHeight = Command.Samples.back().Height;
				}
				if (Command.Kind == ESpatialCommand::Retire)
				{
					++Retires;
				}
				Tile.Tick = Tick;
				Tile.CoverRevision = Tile.Requested;
				Tile.TerrainRevision = Tile.Requested;
				Tile.CoverStatus = ESpatialStatus::Ready;
				Tile.TerrainStatus = ESpatialStatus::Ready;
				Reply.Tile = Tile;
				if (Command.Kind == ESpatialCommand::Pin)
				{
					Reply.Pin = {{10, 1, 1}, 700};
				}
				if (Command.Kind == ESpatialCommand::ReadChunk)
				{
					++Chunks;
					Reply.Pin = {{10, 1, 1}, Command.Pin};
					Reply.Offset = Command.Offset;
					Reply.TotalBytes = static_cast<std::uint32_t>(TerrainBytes.size());
					const auto Count = (std::min)(std::size_t(Command.Length), TerrainBytes.size() - Command.Offset);
					Reply.Chunk = std::span<const std::byte>{TerrainBytes.data(), TerrainBytes.size()}.subspan(Command.Offset, Count);
					if (bBadChunk)
					{
						++Reply.Offset;
						bBadChunk = false;
					}
					if (bWrongPin)
					{
						++Reply.Pin.Generation;
						bWrongPin = false;
					}
				}
				if (Command.Kind == ESpatialCommand::ReadChunk && bBadTotal)
				{
					++Reply.TotalBytes;
					bBadTotal = false;
				}
				if (Command.Kind == ESpatialCommand::Release)
				{
					++Releases;
				}
				if (EncodeSpatialReply(Reply, Bytes, Written) != ERuntimeStatus::Ready)
				{
					return false;
				}
			}
			FRequestCompletion Completion;
			Completion.IntakeTick = Tick;
			Completion.StageAdmissionTick = Tick;
			Completion.CompletionTick = Tick;
			Completion.Schema = bBadSchema ? 1
								: bQuery   ? static_cast<std::uint32_t>(ESpatialQueryWireSchema::Reply)
										   : static_cast<std::uint32_t>(ESpatialWireSchema::Reply);
			bBadSchema = false;
			FSnapshotLease Response;
			if (bReplySnapshot)
			{
				bReplySnapshot = false;
				if (Responses.TryPublish(1, Tick, std::span{Bytes}.first(1)) != ETransportStatus::Success ||
					Responses.TryAcquireLatest(Response) != ETransportStatus::Success)
				{
					return false;
				}
			}
			if (Writer.Complete(std::move(Request), Completion, std::span{Bytes}.first(Written), std::move(Response)) !=
				ETransportStatus::Success)
			{
				return false;
			}
		}
	}
};
inline bool Cycle(FSpatialClientSession& Client, FServer& Server, std::uint32_t Count = 1, std::uint32_t Budget = 8)
{
	for (std::uint32_t Index = 0; Index < Count; ++Index)
	{
		FSpatialClientProgress Progress;
		if (Client.Pump({16, Budget}, Progress).Status != ClientStatus::Ready || !Server.Pump())
		{
			return false;
		}
	}
	return true;
}
inline bool Register(FSpatialClientSession& Client, FServer& Server, FSpatialClientTileToken& Tile)
{
	return Client.TryRegisterTile({Revision, {100, 100}}, Tile).Status == ClientStatus::Queued && Cycle(Client, Server, 4);
}
bool Actual(bool bNative, FSpatialClientArtifactLease* Out = nullptr, bool bTyped = false);
bool ReadbackFailure();
bool Parity();
bool CloseFence();
bool RetireAcquisitionFence();
bool CleanupFlood();
bool RotationFlood();
bool FinalCounters();
bool InputRetention();
bool Exhaustion();
bool FullRetry();
bool NestedCopies();
bool UnexpectedSnapshot();
bool Disabled();
bool ReprepareRollback();
} // namespace Nexus::AIRuntime::Tests
