#include "RuntimeHearingState.h"
#include "RuntimeHearingData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::uint32_t HearingMaxSources = 128, HearingMaxElements = 65536, HearingMaxLifetime = 7000;
template <class T> bool HearingCharge(std::uint64_t& Total, std::uint64_t Count) noexcept
{
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (UINT64_MAX - Total) / sizeof(T))
	{
		return false;
	}
	Total += Count * sizeof(T);
	return true;
}
bool HearingConfigRealEqual(double A, double B) noexcept
{
	return std::bit_cast<std::uint64_t>(A) == std::bit_cast<std::uint64_t>(B);
}
bool HearingDomainEqual(const Hearing::FHearingConfig& A, const Hearing::FHearingConfig& B) noexcept
{
	return A.MaxCategories == B.MaxCategories && A.MaxPairs == B.MaxPairs &&
		   HearingConfigRealEqual(A.MaxAbsCoordinateM, B.MaxAbsCoordinateM) && HearingConfigRealEqual(A.MaxAbsSourceDb, B.MaxAbsSourceDb) &&
		   HearingConfigRealEqual(A.MaxPathLossDb, B.MaxPathLossDb) && HearingConfigRealEqual(A.ReferenceDistanceM, B.ReferenceDistanceM) &&
		   A.TerrainPolicy == B.TerrainPolicy;
}
} // namespace
bool FRuntimeHearingConfig::operator==(const FRuntimeHearingConfig& B) const noexcept
{
	if (CategoryCount > Categories.size() || B.CategoryCount > B.Categories.size())
	{
		return false;
	}
	if (bEnabled != B.bEnabled || MaxSources != B.MaxSources || MaxListeners != B.MaxListeners ||
		MaxListenersPerSource != B.MaxListenersPerSource || MaxSampleHistoryPerListener != B.MaxSampleHistoryPerListener ||
		MaxSampleAgeTicks != B.MaxSampleAgeTicks || MaxPendingPairs != B.MaxPendingPairs || MaxPathFacts != B.MaxPathFacts ||
		MaxResults != B.MaxResults || MaxResultsPerSource != B.MaxResultsPerSource || WorkPerTick != B.WorkPerTick ||
		ArrivalsPerTick != B.ArrivalsPerTick || DefaultLifetimeTicks != B.DefaultLifetimeTicks || MaxLifetimeTicks != B.MaxLifetimeTicks ||
		MaxInputEvents != B.MaxInputEvents || MaxInputAmbientControls != B.MaxInputAmbientControls || MaxFrameBytes != B.MaxFrameBytes ||
		MaxReservedBytes != B.MaxReservedBytes || PathPolicy != B.PathPolicy || !HearingDomainEqual(Domain, B.Domain) ||
		(Reception.EnvironmentFallbackDb.has_value() != B.Reception.EnvironmentFallbackDb.has_value() ||
		 (Reception.EnvironmentFallbackDb &&
		  !HearingConfigRealEqual(*Reception.EnvironmentFallbackDb, *B.Reception.EnvironmentFallbackDb))) ||
		CategoryCount != B.CategoryCount)
	{
		return false;
	}
	for (std::size_t I = 0; I < CategoryCount; ++I)
	{
		const auto& A = Categories[I];
		const auto& C = B.Categories[I];
		if (A.Id != C.Id || A.Band != C.Band || !HearingConfigRealEqual(A.MaxRangeM, C.MaxRangeM) ||
			!HearingConfigRealEqual(A.AbsorptionDbPerM, C.AbsorptionDbPerM) ||
			!HearingConfigRealEqual(A.DiffractionLossDb, C.DiffractionLossDb))
		{
			return false;
		}
	}
	return true;
}
FRuntimeHearingState::FRuntimeHearingState() noexcept = default;
FRuntimeHearingState::~FRuntimeHearingState() noexcept = default;
ERuntimeStatus FRuntimeHearingState::Measure(const FRuntimeHearingConfig& C, std::uint64_t& Out) noexcept
{
	std::uint64_t Total = sizeof(FRuntimeHearingState);
	if (!C.bEnabled)
	{
		Out = Total;
		return ERuntimeStatus::Ready;
	}
	if (!C.MaxSources || C.MaxSources > HearingMaxSources || !C.MaxListeners || C.MaxListeners > HearingMaxElements ||
		!C.MaxListenersPerSource || C.MaxListeners < std::uint64_t(C.MaxSources) * C.MaxListenersPerSource ||
		!C.MaxSampleHistoryPerListener || C.MaxSampleHistoryPerListener > HearingMaxElements || !C.MaxPendingPairs ||
		C.MaxPendingPairs > HearingMaxElements || C.MaxPendingPairs < C.MaxSources || !C.MaxPathFacts ||
		C.MaxPathFacts > HearingMaxElements || C.MaxPathFacts < C.MaxSources || !C.MaxResultsPerSource ||
		C.MaxResults > HearingMaxElements || C.MaxResults < std::uint64_t(C.MaxSources) * C.MaxResultsPerSource || !C.WorkPerTick ||
		!C.ArrivalsPerTick || !C.DefaultLifetimeTicks || C.DefaultLifetimeTicks > C.MaxLifetimeTicks ||
		C.MaxLifetimeTicks > HearingMaxLifetime || !C.MaxInputEvents || C.MaxInputEvents > HearingMaxElements ||
		C.MaxInputAmbientControls > HearingMaxElements || C.MaxSampleAgeTicks > HearingMaxLifetime ||
		C.PathPolicy > EHearingPathPolicy::Flat || !C.CategoryCount || C.CategoryCount > C.Categories.size() ||
		(C.Reception.EnvironmentFallbackDb && !std::isfinite(*C.Reception.EnvironmentFallbackDb)))
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Hearing::FHearingPreparation Domain;
	if (Hearing::FHearing::MeasurePreparation(C.Domain, {C.Categories.data(), C.CategoryCount}, Domain) != Hearing::EHearingStatus::Ok)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	const std::uint64_t Groups = std::uint64_t(C.MaxInputEvents) * C.MaxSources;
	const std::uint64_t FrameMinimum = HearingFrameWireHeaderBytes + 2ULL * HearingSourceWireBytes * C.MaxSources +
									   HearingGroupWireBytes * Groups + HearingResultWireBytes * C.ArrivalsPerTick;
	if (FrameMinimum > C.MaxFrameBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Total += sizeof(FRuntimeHearingData) + Domain.RetainedBytes - sizeof(Hearing::FHearing);
	if (!HearingCharge<FHearingOwnedSource>(Total, C.MaxSources) || !HearingCharge<FHearingOwnedListener>(Total, C.MaxListeners) ||
		!HearingCharge<FHearingOwnedSample>(Total, std::uint64_t(C.MaxListeners) * C.MaxSampleHistoryPerListener) ||
		!HearingCharge<FHearingOwnedFact>(Total, C.MaxPathFacts) || !HearingCharge<FHearingOwnedWork>(Total, C.MaxPendingPairs) ||
		!HearingCharge<FHearingOwnedResult>(Total, C.MaxResults) || !HearingCharge<FHearingReadyPair>(Total, C.MaxPendingPairs) ||
		!HearingCharge<FAgentSourceKey>(Total, C.MaxSources) || !HearingCharge<FAgentSourceKey>(Total, 2ULL * C.MaxSources) ||
		!HearingCharge<FStimulusFrameEvent>(Total, C.MaxInputEvents) ||
		!HearingCharge<FStimulusFrameAmbient>(Total, C.MaxInputAmbientControls) ||
		!HearingCharge<FHearingGroupDisposition>(Total, Groups) || !HearingCharge<FHearingTerminalResult>(Total, C.ArrivalsPerTick) ||
		!HearingCharge<FHearingFrameCancel>(Total, std::uint64_t(C.MaxInputEvents) * (C.MaxListeners + 1ULL)) ||
		!HearingCharge<std::byte>(Total, C.MaxFrameBytes) || Total > C.MaxReservedBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Out = Total;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeHearingState::Prepare(const FRuntimeHearingConfig& C, std::uint64_t Instance, std::uint64_t Epoch, std::uint32_t Num,
											 std::uint32_t Den) noexcept
{
	std::uint64_t Bytes = 0, Time = 0;
	auto Status = Measure(C, Bytes);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (!Instance || !Epoch || SimulationTickToMicroseconds(0, Num, Den, Time) != ERuntimeStatus::Ready)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (!C.bEnabled)
	{
		Data.reset();
		return ERuntimeStatus::Ready;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimeHearingData>();
	if (!Candidate)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Candidate->Config = C;
	Candidate->Numerator = Num;
	Candidate->Denominator = Den;
	if (Data)
	{
		Candidate->Seeds = Data->Seeds;
	}
	auto& D = *Candidate;
	if (!D.Sources.TryResize(C.MaxSources) || !D.Listeners.TryResize(C.MaxListeners) ||
		!D.History.TryResize(std::size_t(C.MaxListeners) * C.MaxSampleHistoryPerListener) || !D.Facts.TryResize(C.MaxPathFacts) ||
		!D.Work.TryResize(C.MaxPendingPairs) || !D.Results.TryResize(C.MaxResults) || !D.Ready.TryResize(C.MaxPendingPairs) ||
		!D.InputSources.TryResize(C.MaxSources) || !D.OutputSources.TryResize(2ULL * C.MaxSources) ||
		!D.InputEvents.TryResize(C.MaxInputEvents) || !D.InputAmbient.TryResize(C.MaxInputAmbientControls) ||
		!D.Groups.TryResize(std::size_t(C.MaxInputEvents) * C.MaxSources) || !D.NewResults.TryResize(C.ArrivalsPerTick) ||
		!D.CancelledFrameSounds.TryResize(std::size_t(C.MaxInputEvents) * (C.MaxListeners + 1ULL)) ||
		!D.FrameBytes.TryResize(C.MaxFrameBytes))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	if (D.Evaluator.Initialize(C.Domain, {C.Categories.data(), C.CategoryCount}) != Hearing::EHearingStatus::Ok)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	Data = std::move(Candidate);
	return ERuntimeStatus::Ready;
}
FRuntimeHearingSeeds FRuntimeHearingState::GetSeeds() const noexcept
{
	return Data ? Data->Seeds : FRuntimeHearingSeeds{};
}
ERuntimeStatus FRuntimeHearingState::SetSeeds(FRuntimeHearingSeeds Seeds) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (!Data->bPristine || !Seeds.NextListener || !Seeds.NextResult || Seeds.NextListener == UINT64_MAX ||
		Seeds.NextResult == UINT64_MAX || Seeds.NextListener < Data->Seeds.NextListener || Seeds.NextResult < Data->Seeds.NextResult)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Data->Seeds = Seeds;
	return ERuntimeStatus::Ready;
}
bool FRuntimeHearingState::IsPristine() const noexcept
{
	return !Data || Data->bPristine;
}
void FRuntimeHearingState::Shutdown() noexcept
{
	if (!Data || Data->bClosed)
	{
		return;
	}
	Data->bClosed = true;
	for (auto& W : Data->Work)
	{
		W = {};
	}
	for (auto& R : Data->Results)
	{
		R = {};
	}
	for (auto& L : Data->Listeners)
	{
		L = {};
	}
	for (auto& H : Data->History)
	{
		H = {};
	}
	for (auto& F : Data->Facts)
	{
		F = {};
	}
	Data->Counters.Pending = 0;
}
void FRuntimeHearingState::CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept
{
	if (Data)
	{
		Data->CloseSource(Source, Tick);
	}
}
} // namespace Nexus::AIRuntime
