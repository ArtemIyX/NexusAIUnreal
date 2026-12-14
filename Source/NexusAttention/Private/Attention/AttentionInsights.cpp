#include "AttentionInsights.h"

#if defined(NEXUSATTENTION_INSIGHTS_DETAIL) && NEXUSATTENTION_INSIGHTS_DETAIL

#include "Scoring/AttentionRules.h"
#include "State/AttentionAdmission.h"
#include "Attention/Data/Structs/AttentionCue.h"
#include "ProfilingDebugging/CountersTrace.h"

#include <bitset>

namespace Nexus::Attention
{
thread_local std::uint32_t FAttentionInsightsSample::UntilSample = 0;
thread_local bool FAttentionInsightsSample::bIsCurrentSampled = false;

FAttentionInsightsSample::FAttentionInsightsSample() noexcept
	: bWasSampled(bIsCurrentSampled)
{
	bIsCurrentSampled = UntilSample == 0;
	UntilSample = bIsCurrentSampled ? SampleStride - 1U : UntilSample - 1U;
}

FAttentionInsightsSample::~FAttentionInsightsSample()
{
	bIsCurrentSampled = bWasSampled;
}

void FAttentionInsightsSample::RecordReuse(const std::span<const FAttentionAdmission> Admissions) noexcept
{
#if COUNTERSTRACE_ENABLED
	if (!IsSampled() || Admissions.empty())
	{
		return;
	}

	static FCountersTrace::FCounterAtomicInt CategoryLookups(
		TEXT("NexusAttentionDetail_CategoryLookupsInValidSubmits"), TraceCounterDisplayHint_None);
	static FCountersTrace::FCounterAtomicInt AdjacentReuse(
		TEXT("NexusAttentionDetail_AdjacentCategoryReuse"), TraceCounterDisplayHint_None);
	static FCountersTrace::FCounterAtomicInt BucketRecoveries(
		TEXT("NexusAttentionDetail_BucketReferencesInScoring"), TraceCounterDisplayHint_None);
	static FCountersTrace::FCounterAtomicInt RepeatedBuckets(
		TEXT("NexusAttentionDetail_RepeatedBucketReferences"), TraceCounterDisplayHint_None);
	constexpr std::size_t BucketCount = FAttentionRules::MaxCapacity * FAttentionRules::QuadrantCount;
	std::bitset<BucketCount> Seen;
	const FAttentionCue* PreviousCue = nullptr;
	std::int64_t Adjacent = 0;
	std::int64_t Recovered = 0;
	std::int64_t Repeated = 0;
	for (const FAttentionAdmission& Entry : Admissions)
	{
		if (PreviousCue != nullptr && Entry.Cue->Category == PreviousCue->Category)
		{
			++Adjacent;
		}
		PreviousCue = Entry.Cue;
		if (Entry.Bucket != FAttentionAdmission::NoBucket)
		{
			++Recovered;
			Repeated += Seen[Entry.Bucket] ? 1 : 0;
			Seen[Entry.Bucket] = true;
		}
	}

	CategoryLookups.AddIfNotZero(static_cast<std::int64_t>(Admissions.size()));
	AdjacentReuse.AddIfNotZero(Adjacent);
	BucketRecoveries.AddIfNotZero(Recovered);
	RepeatedBuckets.AddIfNotZero(Repeated);
#else
	static_cast<void>(Admissions);
#endif
}
}

#endif
