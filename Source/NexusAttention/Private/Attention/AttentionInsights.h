#pragma once

#if defined(NEXUSATTENTION_INSIGHTS) && NEXUSATTENTION_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSATTENTION_CPU_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSATTENTION_CPU_SCOPE(Name)
#endif

#if defined(NEXUSATTENTION_INSIGHTS_DETAIL) && NEXUSATTENTION_INSIGHTS_DETAIL
#include <cstdint>
#include <span>

namespace Nexus::Attention
{
struct FAttentionAdmission;

class FAttentionInsightsSample
{
public:
	FAttentionInsightsSample() noexcept;
	~FAttentionInsightsSample();
	FAttentionInsightsSample(const FAttentionInsightsSample&) = delete;
	FAttentionInsightsSample& operator=(const FAttentionInsightsSample&) = delete;

	[[nodiscard]] static bool IsSampled() noexcept { return bIsCurrentSampled; }
	static void RecordReuse(std::span<const FAttentionAdmission> Admissions) noexcept;

private:
	// Coprime with the standard crowd sizes to rotate sampled listeners.
	static constexpr std::uint32_t SampleStride = 127;
	static thread_local std::uint32_t UntilSample;
	static thread_local bool bIsCurrentSampled;
	bool bWasSampled;
};
}

#define NEXUSATTENTION_DETAIL_SCOPE(Name) \
	TRACE_CPUPROFILER_EVENT_SCOPE_CONDITIONAL(Name, ::Nexus::Attention::FAttentionInsightsSample::IsSampled())
#define NEXUSATTENTION_DETAIL_SUBMIT()                                    \
	::Nexus::Attention::FAttentionInsightsSample AttentionInsightsSample; \
	NEXUSATTENTION_DETAIL_SCOPE(NexusAttentionDetail_SampledSubmit)
#define NEXUSATTENTION_DETAIL_RECORD_REUSE(Admissions) \
	::Nexus::Attention::FAttentionInsightsSample::RecordReuse(Admissions)
#else
#define NEXUSATTENTION_DETAIL_SCOPE(Name)
#define NEXUSATTENTION_DETAIL_SUBMIT()
#define NEXUSATTENTION_DETAIL_RECORD_REUSE(Admissions)
#endif
