#include "Runtime/UnrealRuntimeBootstrap.h"

namespace Nexus::AIRuntime
{
FUnrealRuntimeBootstrapConfig MakeGameplayRuntimeBootstrapConfig() noexcept
{
	FUnrealRuntimeBootstrapConfig Config;
	auto& Runtime = Config.Runtime;
	Runtime.MaxStages = 2;
	Runtime.MaxStageDependencies = 0;
	Runtime.MaxStageOutputBytes = 256;
	Runtime.MaxReservedBytes = 512ULL * 1024 * 1024;
	Runtime.Utility.bEnabled = true;
	Runtime.Spatial.bEnabled = true;
	Runtime.Spatial.LogicalCreditsPerLink = 8;
	Runtime.Spatial.Queries.bEnabled = true;
	Runtime.Spatial.Queries.MaxQueries = 16;
	Runtime.Spatial.Queries.MaxQueriesPerSource = 16;
	Runtime.Admission.MaxStreams = 4;
	Runtime.Admission.MaxPendingPerStream = 32;
	Runtime.Admission.IntakePerStream = 32;
	Runtime.Admission.StageAdmissionsPerStream = 32;
	Runtime.Admission.MaxSnapshotBytes = 256 * 1024;

	auto& Transport = Config.Transport;
	Transport.MaxEndpoints = 5;
	Transport.MaxActivePairs = 4;
	Transport.PairStorageSlots = 4;
	Transport.MaxReservedBytes = 64ULL * 1024 * 1024;
	Transport.Channel = {32, 4096, 2 * 1024 * 1024};
	Transport.bEnableSnapshots = true;
	Transport.Snapshots = {8, 256 * 1024, 256, 4 * 1024 * 1024};
	Transport.bEnableRequests = true;
	Transport.Requests.MaxOutstanding = 32;
	Transport.Requests.RequestQueueSlots = 32;
	Transport.Requests.CancelQueueSlots = 32;
	Transport.Requests.TraceRecords = 0;
	Transport.Requests.MaxRequestBytes = 4096;
	Transport.Requests.MaxReplyBytes = 4096;
	Transport.Requests.MaxSnapshotBytes = 256 * 1024;
	Transport.Requests.MaxReservedBytes = 2 * 1024 * 1024;

	Config.ProviderLane.QueueSlots = 8;
	Config.ProviderLane.MaxPayloadBytes = SpatialQueryMaxRequestBytes;
	Config.SpatialClient.MaxQueries = 16;
	return Config;
}

FUnrealRuntimeBootstrapConfig MakePreviewRuntimeBootstrapConfig() noexcept
{
	auto Config = MakeGameplayRuntimeBootstrapConfig();
	Config.Runtime.Utility.bEnabled = false;
	Config.Runtime.MaxAgents = 0;
	Config.Runtime.Spatial.MaxTiles = 2;
	Config.Runtime.Spatial.CoverPublicationSlots = 2;
	Config.Runtime.Spatial.TerrainPublicationSlots = 2;
	Config.Runtime.Spatial.Sources.MaxRevisions = 8;
	Config.Runtime.Spatial.Sources.MaxRetainedBytes = 1024 * 1024;
	auto& Queries = Config.Runtime.Spatial.Queries;
	Queries.MaxQueries = 1;
	Queries.MaxQueriesPerSource = 1;
	Queries.AdmissionsPerStep = 1;
	Queries.NavigationSearchesPerStep = 1;
	Queries.DiagnosticsSlots = 2;
	Queries.Exposures.MaxPublications = 8;
	Queries.Exposures.MaxRetainedBytes = 1024 * 1024;
	Config.SpatialClient.MaxTiles = 2;
	Config.SpatialClient.MaxQueries = 1;
	Config.SpatialClient.MaxOutbox = 8;
	Config.SpatialClient.ArtifactSlots = 2;
	return Config;
}
}
