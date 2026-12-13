#include "RuntimeVisionState.h"
#include "RuntimeVisionData.h"
#include "RuntimeVisionWire.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include <bit>
#include <utility>
namespace Nexus::AIRuntime
{
namespace RuntimeVisionPreparation
{
constexpr std::uint32_t MaxLinks = 4, MaxCredits = 64, MaxSceneSlots = 4, MaxRecords = 65536;
bool RealEqual(double A, double B) noexcept
{
	return std::bit_cast<std::uint64_t>(A) == std::bit_cast<std::uint64_t>(B);
}
bool ProfileEqual(const Vision::FVisionProfile& A, const Vision::FVisionProfile& B) noexcept
{
	const auto& L = A.Limits;
	const auto& R = B.Limits;
	if (L.MaxObservers != R.MaxObservers || L.MaxTargets != R.MaxTargets || L.MaxPairs != R.MaxPairs ||
		L.MaxCandidateVisits != R.MaxCandidateVisits || L.MaxRaysPerFrame != R.MaxRaysPerFrame || L.EngagedReserve != R.EngagedReserve ||
		L.MaxOutstandingBatches != R.MaxOutstandingBatches || L.MaxBodyPoints != R.MaxBodyPoints ||
		L.MaxReservedBytes != R.MaxReservedBytes || A.NearCandidates != B.NearCandidates || A.FarCandidates != B.FarCandidates)
	{
		return false;
	}
	if (!RealEqual(A.RangeMetres, B.RangeMetres) || !RealEqual(A.PeripheralMotionBoost, B.PeripheralMotionBoost) ||
		!RealEqual(A.Hysteresis, B.Hysteresis) || !RealEqual(A.RecognitionRangeMetres, B.RecognitionRangeMetres) ||
		!RealEqual(A.RecognitionVisibility, B.RecognitionVisibility) || !RealEqual(A.EndpointToleranceMetres, B.EndpointToleranceMetres))
	{
		return false;
	}
	for (std::size_t I = 0; I < A.HalfAnglesDegrees.size(); ++I)
	{
		if (!RealEqual(A.HalfAnglesDegrees[I], B.HalfAnglesDegrees[I]) || !RealEqual(A.ZoneGain[I], B.ZoneGain[I]))
		{
			return false;
		}
	}
	for (std::size_t I = 0; I < A.PointWeights.size(); ++I)
	{
		if (!RealEqual(A.PointWeights[I], B.PointWeights[I]) || A.EvidenceTtlUs[I] != B.EvidenceTtlUs[I])
		{
			return false;
		}
	}
	for (std::size_t I = 0; I < A.Thresholds.size(); ++I)
	{
		if (!RealEqual(A.Thresholds[I], B.Thresholds[I]) || !RealEqual(A.DecayPerSecond[I], B.DecayPerSecond[I]))
		{
			return false;
		}
	}
	return A.MinimumHoldUs == B.MinimumHoldUs && A.EngagedRefreshUs == B.EngagedRefreshUs &&
		   A.IdentifiedRefreshUs == B.IdentifiedRefreshUs && A.NoticedRefreshUs == B.NoticedRefreshUs &&
		   A.UnseenRefreshUs == B.UnseenRefreshUs && A.FarRefreshUs == B.FarRefreshUs && A.BatchTimeoutUs == B.BatchTimeoutUs &&
		   A.OcclusionMask == B.OcclusionMask && A.MaxInitialRefreshDelayUs == B.MaxInitialRefreshDelayUs;
}
template <class T> bool Charge(std::uint64_t& Total, std::uint64_t Count) noexcept
{
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (UINT64_MAX - Total) / sizeof(T))
	{
		return false;
	}
	Total += Count * sizeof(T);
	return true;
}
bool ValidSeeds(FRuntimeVisionSeeds Seeds) noexcept
{
	return Seeds.Kernel.NextSequence && Seeds.Kernel.NextSequence != UINT64_MAX && Seeds.Kernel.NextObservation &&
		   Seeds.Kernel.NextObservation != UINT64_MAX && Seeds.NextProviderIncarnation && Seeds.NextProviderIncarnation != UINT64_MAX &&
		   Seeds.NextDomainIncarnation && Seeds.NextDomainIncarnation != UINT64_MAX;
}
FProviderLedgerConfig LedgerConfig(const FRuntimeVisionConfig& C) noexcept
{
	FProviderLedgerConfig L;
	L.MaxBindings = C.MaxProviderLinks;
	L.MaxTicketsPerBinding = C.LogicalCreditsPerLink;
	L.MaxInputBytes = C.ProviderRequestBytes;
	L.MaxResultBytes = C.ProviderResultBytes;
	L.MaxRetainedRevisions = C.MaxProviderLinks;
	const std::array<std::byte, 1> Revision{std::byte{1}};
	FProviderCapacity Context;
	if (FProviderData::Measure(VisionProviderContextSchema, Revision, {}, Context) == EProviderStatus::Ready)
	{
		L.MaxRetainedDataBytes = Context.ReservedBytes * C.MaxProviderLinks;
	}
	L.DefaultLifetimeTicks = C.DefaultLifetimeTicks;
	L.MaxLifetimeTicks = C.MaxLifetimeTicks;
	L.MaxReservedBytes = C.MaxReservedBytes;
	return L;
}
Vision::FVisionTransmittanceLimits ComposerConfig(const FRuntimeVisionConfig& C) noexcept
{
	return {C.Profile.Limits.MaxOutstandingBatches, C.Profile.Limits.MaxRaysPerFrame, C.MaxReservedBytes};
}
Foliage::FGridTransmittanceConfig GridConfig(const FRuntimeVisionConfig& C, std::uint64_t SnapshotLimit) noexcept
{
	Foliage::FGridTransmittanceConfig G;
	G.MaxOutstandingBatches = C.Profile.Limits.MaxOutstandingBatches;
	G.MaxQueriesPerBatch = C.Profile.Limits.MaxRaysPerFrame;
	G.MaxRetainedRevisions = 1;
	G.MaxProviderBytes = C.MaxReservedBytes;
	G.MaxRetainedSnapshotBytes = SnapshotLimit;
	return G;
}
} // namespace RuntimeVisionPreparation
FRuntimeVisionConfig::FRuntimeVisionConfig() noexcept
{
	Profile.Limits = {8, 32, 64, 256, 128, 32, 2, 8, 4 * 1024 * 1024};
	Profile.NearCandidates = 8;
	Profile.FarCandidates = 4;
}
bool FRuntimeVisionConfig::operator==(const FRuntimeVisionConfig& B) const noexcept
{
	return bEnabled == B.bEnabled && MediaSupport == B.MediaSupport && MediaAccuracy == B.MediaAccuracy &&
		   RuntimeVisionPreparation::ProfileEqual(Profile, B.Profile) && MaxSourceDomains == B.MaxSourceDomains &&
		   MaxProviderLinks == B.MaxProviderLinks && LogicalCreditsPerLink == B.LogicalCreditsPerLink &&
		   MaxFrameInputBytes == B.MaxFrameInputBytes && MaxPublicationBytes == B.MaxPublicationBytes &&
		   ProviderRequestBytes == B.ProviderRequestBytes && ProviderResultBytes == B.ProviderResultBytes &&
		   MaxDispatchRecords == B.MaxDispatchRecords && MaxDispatchBytes == B.MaxDispatchBytes &&
		   DefaultLifetimeTicks == B.DefaultLifetimeTicks && MaxLifetimeTicks == B.MaxLifetimeTicks &&
		   MaxReservedBytes == B.MaxReservedBytes;
}
FRuntimeVisionState::FRuntimeVisionState() noexcept = default;
FRuntimeVisionState::~FRuntimeVisionState() noexcept
{
	if (Data)
	{
		static_cast<void>(Shutdown(Data->LastTick));
	}
}
ERuntimeStatus FRuntimeVisionState::Measure(const FRuntimeVisionConfig& C, std::uint32_t SceneSlots, std::uint64_t& Out) noexcept
{
	if (!C.bEnabled)
	{
		Out = sizeof(FRuntimeVisionState);
		return ERuntimeStatus::Ready;
	}
	if (C.MaxSourceDomains != 1 || !C.MaxProviderLinks || C.MaxProviderLinks > RuntimeVisionPreparation::MaxLinks ||
		!C.LogicalCreditsPerLink || C.LogicalCreditsPerLink > RuntimeVisionPreparation::MaxCredits ||
		C.MediaSupport > EVisionMediaSupport::LocalOrExternal || C.MediaAccuracy > EVisionMediaAccuracyPolicy::AllowRegionalFallback ||
		!C.DefaultLifetimeTicks || C.DefaultLifetimeTicks > C.MaxLifetimeTicks ||
		C.Profile.Limits.MaxOutstandingBatches > C.LogicalCreditsPerLink || SceneSlots > RuntimeVisionPreparation::MaxSceneSlots ||
		(C.MediaSupport == EVisionMediaSupport::LocalOrExternal && !SceneSlots) ||
		C.ProviderRequestBytes > AITransport::MaxOwnedMessageBytes || C.MaxDispatchRecords > RuntimeVisionPreparation::MaxRecords)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	Vision::FVisionPreparation Core;
	auto Status = Vision::FVision::MeasurePreparation(C.Profile, Core);
	if (Status != Vision::EVisionStatus::Ok)
	{
		return Status == Vision::EVisionStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
	}
	const auto& L = C.Profile.Limits;
	constexpr std::uint64_t RequestHeader = 186, ResultHeader = 114, SolidRayBytes = 118, MediaResultBytes = 57;
	const auto Fits = [](std::uint64_t Count, std::uint64_t Size, std::uint64_t Limit, std::uint64_t Header)
	{ return Header <= Limit && Count <= (Limit - Header) / Size; };
	if (!Fits(L.MaxRaysPerFrame, SolidRayBytes, C.ProviderRequestBytes, RequestHeader) ||
		!Fits(L.MaxRaysPerFrame, MediaResultBytes, C.ProviderResultBytes, ResultHeader) ||
		!Fits(Core.MaxObservations, VisionObservationWireBytes, C.MaxPublicationBytes, VisionFrameHeaderBytes) ||
		Core.MaxTransitions > (C.MaxPublicationBytes - VisionFrameHeaderBytes - Core.MaxObservations * VisionObservationWireBytes) /
								  VisionTransitionWireBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::uint64_t Pose = RuntimeVisionWire::PoseHeaderBytes;
	if (!Fits(L.MaxTargets, RuntimeVisionWire::TargetBytes, C.MaxFrameInputBytes, Pose))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Pose += L.MaxTargets * RuntimeVisionWire::TargetBytes;
	if (!Fits(L.MaxObservers, RuntimeVisionWire::ObserverBytes, C.MaxFrameInputBytes, Pose))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Pose += L.MaxObservers * RuntimeVisionWire::ObserverBytes;
	if (!Fits(L.MaxCandidateVisits, RuntimeVisionWire::CandidateBytes, C.MaxFrameInputBytes, Pose))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Pose += L.MaxCandidateVisits * RuntimeVisionWire::CandidateBytes;
	FProviderCapacity Ledger;
	if (FProviderLedger::Measure(RuntimeVisionPreparation::LedgerConfig(C), Ledger) != EProviderStatus::Ready)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::uint64_t Total = sizeof(FRuntimeVisionState) + sizeof(FRuntimeVisionData) + Core.ReservedBytes + Ledger.ReservedBytes;
	const auto Batches = L.MaxOutstandingBatches, Rays = L.MaxRaysPerFrame, Slots = Batches * Rays;
	if (!RuntimeVisionPreparation::Charge<FVisionOwnedLink>(Total, C.MaxProviderLinks) ||
		!RuntimeVisionPreparation::Charge<FVisionOwnedCredit>(Total, std::uint64_t(C.MaxProviderLinks) * C.LogicalCreditsPerLink) ||
		!RuntimeVisionPreparation::Charge<FVisionSolidBatch>(Total, Batches) ||
		!RuntimeVisionPreparation::Charge<Vision::FVisionRayRequest>(Total, Slots) ||
		!RuntimeVisionPreparation::Charge<Vision::FVisionRayResult>(Total, Rays) ||
		!RuntimeVisionPreparation::Charge<Vision::FVisionObserver>(Total, 2 * L.MaxObservers) ||
		!RuntimeVisionPreparation::Charge<Vision::FVisionTarget>(Total, 2 * L.MaxTargets) ||
		!RuntimeVisionPreparation::Charge<Vision::FVisionCandidateRef>(Total, 2 * L.MaxCandidateVisits) ||
		!RuntimeVisionPreparation::Charge<std::byte>(Total, C.ProviderRequestBytes) ||
		!RuntimeVisionPreparation::Charge<std::byte>(Total, C.ProviderResultBytes) ||
		!RuntimeVisionPreparation::Charge<std::byte>(Total, C.MaxPublicationBytes) ||
		!RuntimeVisionPreparation::Charge<FVisionDispatchRecord>(Total, 2ULL * C.MaxDispatchRecords) ||
		!RuntimeVisionPreparation::Charge<std::uint32_t>(Total, 2ULL * C.MaxDispatchRecords) ||
		!RuntimeVisionPreparation::Charge<std::byte>(Total, C.MaxDispatchRecords ? 2ULL * C.MaxDispatchBytes : 0))
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	if (C.MediaSupport != EVisionMediaSupport::Disabled)
	{
		Vision::FVisionPortPreparation Composition;
		if (Vision::FVisionTransmittancePort::MeasurePreparation(RuntimeVisionPreparation::ComposerConfig(C), Composition) !=
			Vision::EVisionStatus::Ok)
		{
			return ERuntimeStatus::CapacityExceeded;
		}
		Total += Composition.ReservedBytes;
		if (!RuntimeVisionPreparation::Charge<FVisionMediaBatch>(Total, Batches) ||
			!RuntimeVisionPreparation::Charge<Foliage::FTransmittanceQuery>(Total, Slots) ||
			!RuntimeVisionPreparation::Charge<Foliage::FTransmittanceResult>(Total, Rays))
		{
			return ERuntimeStatus::CapacityExceeded;
		}
	}
	if (C.MediaSupport == EVisionMediaSupport::LocalOrExternal)
	{
		Foliage::FGridTransmittanceCapacity Grid;
		if (Foliage::FGridTransmittancePort::Measure(RuntimeVisionPreparation::GridConfig(C, 1), Grid) !=
				Foliage::EFoliageBuildStatus::Ready ||
			!RuntimeVisionPreparation::Charge<FVisionLocalScene>(Total, SceneSlots))
		{
			return ERuntimeStatus::CapacityExceeded;
		}
		if (SceneSlots > (UINT64_MAX - Total) / (Grid.ReservedBytes - sizeof(Foliage::FGridTransmittancePort)))
		{
			return ERuntimeStatus::CapacityExceeded;
		}
		Total += SceneSlots * (Grid.ReservedBytes - sizeof(Foliage::FGridTransmittancePort));
	}
	if (Total > C.MaxReservedBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Out = Total;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeVisionState::Prepare(const FRuntimeVisionConfig& C, std::uint64_t Instance, std::uint64_t Epoch, std::uint32_t Num,
											std::uint32_t Den, const RuntimeSupport::TShared<FRuntimeFoliageCatalogState>& Catalog,
											FRuntimeVisionSeeds Seeds) noexcept
{
	const auto SceneSlots = Catalog ? Catalog->GetConfig().MaxRevisions : 0;
	std::uint64_t Bytes = 0, Time = 0;
	auto Status = Measure(C, SceneSlots, Bytes);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	if (!Instance || !Epoch || !RuntimeVisionPreparation::ValidSeeds(Seeds) ||
		SimulationTickToMicroseconds(0, Num, Den, Time) != ERuntimeStatus::Ready)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (!C.bEnabled)
	{
		Data.reset();
		return ERuntimeStatus::Ready;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimeVisionData>();
	if (!Candidate)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	auto& D = *Candidate;
	D.Config = C;
	D.InitialSeeds = Seeds;
	D.NextDomain = Seeds.NextDomainIncarnation;
	D.Instance = Instance;
	D.Epoch = Epoch;
	D.Numerator = Num;
	D.Denominator = Den;
	D.Catalog = Catalog.get();
	D.BaseBytes = Bytes;
	if (D.Core.Prepare(C.Profile) != Vision::EVisionStatus::Ok ||
		D.Core.SetInitialIdentitySeeds(Seeds.Kernel) != Vision::EVisionStatus::Ok ||
		D.Ledger.Prepare(RuntimeVisionPreparation::LedgerConfig(C), Seeds.NextProviderIncarnation) != EProviderStatus::Ready)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	const auto& L = C.Profile.Limits;
	const auto Batches = L.MaxOutstandingBatches, Rays = L.MaxRaysPerFrame;
	if (!D.Links.TryResize(C.MaxProviderLinks) || !D.Credits.TryResize(std::size_t(C.MaxProviderLinks) * C.LogicalCreditsPerLink) ||
		!D.SolidBatches.TryResize(Batches) || !D.SolidRequests.TryResize(Batches * Rays) || !D.SolidResults.TryResize(Rays) ||
		!D.WireBytes.TryResize(C.ProviderRequestBytes) || !D.ResultBytes.TryResize(C.ProviderResultBytes) ||
		!D.OutputBytes.TryResize(C.MaxPublicationBytes) || !D.Dispatches.TryResize(C.MaxDispatchRecords) ||
		!D.ExpectedDispatches.TryResize(C.MaxDispatchRecords) || !D.DispatchOffsets.TryResize(C.MaxDispatchRecords) ||
		!D.ExpectedOffsets.TryResize(C.MaxDispatchRecords) ||
		(C.MaxDispatchRecords && (!D.DispatchBytes.TryResize(C.MaxDispatchBytes) || !D.ExpectedBytes.TryResize(C.MaxDispatchBytes))))
	{
		return ERuntimeStatus::AllocationFailure;
	}
	for (auto& Bank : D.Banks)
	{
		if (!Bank.Observers.TryResize(L.MaxObservers) || !Bank.Targets.TryResize(L.MaxTargets) ||
			!Bank.Discoveries.TryResize(L.MaxCandidateVisits))
		{
			return ERuntimeStatus::AllocationFailure;
		}
	}
	if (C.MediaSupport != EVisionMediaSupport::Disabled)
	{
		D.Composer = RuntimeSupport::TryMakeUnique<Vision::FVisionTransmittancePort>();
		if (!D.Composer || D.Composer->Prepare(RuntimeVisionPreparation::ComposerConfig(C)) != Vision::EVisionStatus::Ok ||
			D.Composer->BindProviders(D.Solid, D.Media) != Vision::EVisionStatus::Ok || !D.MediaBatches.TryResize(Batches) ||
			!D.MediaRequests.TryResize(Batches * Rays) || !D.MediaResults.TryResize(Rays))
		{
			return ERuntimeStatus::AllocationFailure;
		}
	}
	if (C.MediaSupport == EVisionMediaSupport::LocalOrExternal)
	{
		if (!D.LocalScenes.TryResize(SceneSlots))
		{
			return ERuntimeStatus::AllocationFailure;
		}
		const auto Grid = RuntimeVisionPreparation::GridConfig(C, Catalog->GetConfig().SceneLimits.MaxSnapshotBytes);
		for (auto& Scene : D.LocalScenes)
		{
			if (Scene.Port.Prepare(Grid) != Foliage::EFoliageBuildStatus::Ready)
			{
				return ERuntimeStatus::AllocationFailure;
			}
		}
	}
	if (Data)
	{
		static_cast<void>(Shutdown(Data->LastTick));
	}
	Data = std::move(Candidate);
	return ERuntimeStatus::Ready;
}
FRuntimeVisionSeeds FRuntimeVisionState::GetSeeds() const noexcept
{
	return Data ? FRuntimeVisionSeeds{Data->Core.ReadIdentitySeeds(), Data->Ledger.ReadNextIncarnation(), Data->NextDomain}
				: FRuntimeVisionSeeds{};
}
ERuntimeStatus FRuntimeVisionState::SetSeeds(FRuntimeVisionSeeds Seeds) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	const auto Old = GetSeeds();
	if (!Data->bPristine || Data->ProviderCount || !RuntimeVisionPreparation::ValidSeeds(Seeds) ||
		Seeds.Kernel.NextSequence < Old.Kernel.NextSequence || Seeds.Kernel.NextObservation < Old.Kernel.NextObservation ||
		Seeds.NextProviderIncarnation < Old.NextProviderIncarnation || Seeds.NextDomainIncarnation < Old.NextDomainIncarnation)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	const auto Status = Data->Ledger.Prepare(RuntimeVisionPreparation::LedgerConfig(Data->Config), Seeds.NextProviderIncarnation);
	if (Status != EProviderStatus::Ready)
	{
		return ERuntimeStatus::AllocationFailure;
	}
	static_cast<void>(Data->Core.SetInitialIdentitySeeds(Seeds.Kernel));
	Data->NextDomain = Seeds.NextDomainIncarnation;
	Data->InitialSeeds = Seeds;
	return ERuntimeStatus::Ready;
}
bool FRuntimeVisionState::IsPristine() const noexcept
{
	return !Data || Data->bPristine;
}
void FRuntimeVisionState::SetSceneVisibility(std::uint32_t Prefix) noexcept
{
	if (Data)
	{
		Data->VisiblePrefix = Prefix;
	}
}
std::uint64_t FRuntimeVisionState::ReadDynamicReservedBytes() const noexcept
{
	return Data ? Data->LaneBytes : 0;
}
} // namespace Nexus::AIRuntime
