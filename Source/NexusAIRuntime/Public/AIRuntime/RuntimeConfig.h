#pragma once

#include "AIRuntime/RuntimeClock.h"
#include "AIRuntime/RuntimeAdmission.h"
#include "AIRuntime/RuntimeUtility.h"
#include "AIRuntime/RuntimeSpatial.h"
#include "AIRuntime/RuntimeStimulus.h"
#include "AIRuntime/RuntimeHearing.h"
#include "AIRuntime/RuntimeFoliage.h"
#include "AIRuntime/RuntimeVision.h"
#include "AIRuntime/RuntimeBeliefNavigationCatalog.h"
#include "AIRuntime/RuntimeAttention.h"
#include "AIRuntime/RuntimeBeliefs.h"

#include <cstdint>

namespace Nexus::AIRuntime
{
struct FRuntimeConfig
{
	std::uint64_t MaxAgents = 1024;
	std::uint64_t MaxStages = 64;
	std::uint64_t MaxReservedBytes = 128ULL * 1024 * 1024;
	std::uint32_t RateNumerator = 70;
	std::uint32_t RateDenominator = 1;
	std::uint32_t MaxCatchUpSteps = 8;
	std::uint64_t MaxStageDependencies = 256;
	// Zero permits stages that publish no bytes; nonempty publications then return CapacityExceeded.
	std::uint64_t MaxStageOutputBytes = 256;
	std::uint32_t StageBudget = 64;
	FRuntimeAdmissionConfig Admission;
	// Disabled allocates no Utility service buffers. Enabled storage uses MaxAgents and the explicit byte budget.
	FRuntimeUtilityConfig Utility;
	FRuntimeSpatialConfig Spatial;
	FRuntimeStimulusConfig Stimulus;
	FRuntimeHearingConfig Hearing;
	FRuntimeFoliageConfig Foliage;
	FRuntimeVisionConfig Vision;
	FRuntimeBeliefNavigationCatalogConfig BeliefNavigation;
	FRuntimeAttentionConfig Attention;
	FRuntimeBeliefsConfig Beliefs;

	bool operator==(const FRuntimeConfig&) const = default;
};

// Payload reservations include state, prepared buffers, scheduler and stage-reported storage.
// Heap allocator bookkeeping and the caller-owned instance are excluded.
// UtilityBytes includes service storage, catalog metadata and its full configured retained-profile byte reservation.
// An adopted registry includes its full reported Transport reservation plus its wrapper object.
struct FRuntimeCapacity
{
	std::uint64_t StateBytes = 0;
	std::uint64_t AgentBytes = 0;
	std::uint64_t StageBytes = 0;
	std::uint64_t ReservedBytes = 0;
	std::uint64_t EdgeBytes = 0;
	std::uint64_t PublicationBytes = 0;
	std::uint64_t SchedulerBytes = 0;
	std::uint64_t RetainedStageBytes = 0;
	std::uint64_t AdmissionBytes = 0;
	std::uint64_t OwnedRegistryBytes = 0;
	std::uint64_t UtilityBytes = 0;
	std::uint64_t SpatialBytes = 0;
	std::uint64_t StimulusBytes = 0;
	std::uint64_t HearingBytes = 0;
	std::uint64_t FoliageBytes = 0;
	std::uint64_t VisionBytes = 0;
	std::uint64_t BeliefNavigationBytes = 0;
	std::uint64_t CognitionBytes = 0;

	bool operator==(const FRuntimeCapacity&) const = default;
};

struct FRuntimeObservation
{
	ERuntimeLifecycle Lifecycle = ERuntimeLifecycle::Unprepared;
	FRuntimeConfig Config;
	FRuntimeCapacity Capacity;
	std::uint64_t Generation = 0;
	FRuntimeClockObservation Clock;
	FAdmissionObservation Admission;
	FRuntimeStopDiagnostics Stop;
	FUtilityServiceFrame Utility;
	FSpatialServiceFrame Spatial;

	bool operator==(const FRuntimeObservation&) const = default;
};
}
