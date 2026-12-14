#include "SpatialPerformanceSamples.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeWorld.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"

namespace Nexus::Spatial::Tests
{
FSpatialPerformanceSamples::FSpatialPerformanceSamples(int32 MaxTickSamples)
{
	WorldTick.Reserve(MaxTickSamples);
	HostTick.Reserve(MaxTickSamples);
}

void FSpatialPerformanceSamples::Step(FSpatialNativeWorld& World)
{
	const std::size_t Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	const std::uint64_t Started = FPlatformTime::Cycles64();
	World.Step();
	const std::uint64_t Elapsed = FPlatformTime::Cycles64() - Started;
	AllocationAttempts += RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;

	++Ticks;
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	const FSpatialWorldAutomationTiming Frame = Host.GetAutomationTiming();
	WorldTick.Add(FPlatformTime::ToMilliseconds64(Elapsed) * 1000.0);
	HostTick.Add(FPlatformTime::ToMilliseconds64(Frame.TickCycles) * 1000.0);
	Timing.TickCycles += Frame.TickCycles;
	Timing.CoverPrepareCycles += Frame.CoverPrepareCycles;
	Timing.CoverBeginCycles += Frame.CoverBeginCycles;
	Timing.CoverAdvanceCycles += Frame.CoverAdvanceCycles;
	Timing.CoverPrepares += Frame.CoverPrepares;
	Timing.CoverBegins += Frame.CoverBegins;
	Timing.CoverAdvances += Frame.CoverAdvances;

	FSpatialQueryServiceStats FrameQuery;
	if (Host.GetQueryTickStats(FrameQuery) == ESpatialStatus::Ready)
	{
		Query.Admissions += FrameQuery.Admissions;
		Query.NavigationSearches += FrameQuery.NavigationSearches;
		Query.NavigationDestinations += FrameQuery.NavigationDestinations;
		Query.NavigationMembers += FrameQuery.NavigationMembers;
		Query.NavigationDeferred += FrameQuery.NavigationDeferred;
		Query.RaysDispatched += FrameQuery.RaysDispatched;
		Query.PhysicsBatches += FrameQuery.PhysicsBatches;
		Query.PhysicsMembers += FrameQuery.PhysicsMembers;
		Query.PhysicsDrained += FrameQuery.PhysicsDrained;
	}
}

void FSpatialPerformanceSamples::RecordResponse(std::uint64_t Started, int32 FirstTick)
{
	Response.Add(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Started) * 1000.0);
	const int32 Frames = Ticks - FirstTick;
	ResponseFrames += Frames;
	MaxResponseFrames = FMath::Max(MaxResponseFrames, Frames);
}

void FSpatialPerformanceSamples::RecordCoverSlices(std::uint64_t Before)
{
	const std::uint64_t Total = Timing.CoverPrepareCycles + Timing.CoverBeginCycles + Timing.CoverAdvanceCycles;
	CoverSlices.Add(FPlatformTime::ToMilliseconds64(Total - Before) * 1000.0);
}

void FSpatialPerformanceSamples::RecordOperation(std::uint64_t Started)
{
	Operations.Add(FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - Started) * 1000.0);
}

void FSpatialPerformanceSamples::LogSeries(const TCHAR* Phase, const TCHAR* Metric, TArray<double>& Samples)
{
	if (Samples.IsEmpty())
	{
		return;
	}
	Samples.Sort();
	const int32 Count = Samples.Num();
	const int32 Index50 = (Count * 50 + 99) / 100 - 1;
	const int32 Index95 = (Count * 95 + 99) / 100 - 1;
	const int32 Index99 = (Count * 99 + 99) / 100 - 1;
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s metric=%s samples=%d p50_us=%.3f p95_us=%.3f p99_us=%.3f"),
		Phase, Metric, Count, Samples[Index50], Samples[Index95], Samples[Index99]);
}

void FSpatialPerformanceSamples::Log(const TCHAR* Phase)
{
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s ticks=%d response_frames_total=%d response_frames_max=%d points=%llu bytes=%llu results=%llu candidates=%llu allocation_attempts_tick=%llu allocation_attempts_ingress=%llu"),
		Phase, Ticks, ResponseFrames, MaxResponseFrames, static_cast<uint64>(TilePoints), static_cast<uint64>(TileBytes),
		static_cast<uint64>(Results), static_cast<uint64>(Candidates), static_cast<uint64>(AllocationAttempts),
		static_cast<uint64>(IngressAllocationAttempts));
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s cover_prepares=%u cover_begins=%u cover_advances=%u prepare_total_us=%.3f begin_total_us=%.3f advance_total_us=%.3f"),
		Phase, Timing.CoverPrepares, Timing.CoverBegins, Timing.CoverAdvances,
		FPlatformTime::ToMilliseconds64(Timing.CoverPrepareCycles) * 1000.0,
		FPlatformTime::ToMilliseconds64(Timing.CoverBeginCycles) * 1000.0,
		FPlatformTime::ToMilliseconds64(Timing.CoverAdvanceCycles) * 1000.0);
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_PERF phase=%s admissions=%llu admission_backlog_ticks=%llu nav_searches=%llu nav_destinations=%llu nav_members=%llu nav_deferred=%llu rays=%llu batches=%llu physics_members=%llu physics_drained=%llu"),
		Phase, static_cast<uint64>(Query.Admissions), static_cast<uint64>(AdmissionBacklogTicks),
		static_cast<uint64>(Query.NavigationSearches), static_cast<uint64>(Query.NavigationDestinations),
		static_cast<uint64>(Query.NavigationMembers), static_cast<uint64>(Query.NavigationDeferred),
		static_cast<uint64>(Query.RaysDispatched), static_cast<uint64>(Query.PhysicsBatches),
		static_cast<uint64>(Query.PhysicsMembers), static_cast<uint64>(Query.PhysicsDrained));
	LogSeries(Phase, TEXT("world_tick"), WorldTick);
	LogSeries(Phase, TEXT("spatial_host_tick"), HostTick);
	LogSeries(Phase, TEXT("response"), Response);
	LogSeries(Phase, TEXT("cover_prepare_begin_advance_sum"), CoverSlices);
	LogSeries(Phase, TEXT("retire_call"), Operations);
}
}
#endif
