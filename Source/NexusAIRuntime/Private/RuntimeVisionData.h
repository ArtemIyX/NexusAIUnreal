#pragma once
#include "RuntimeVisionState.h"
#include "RuntimeFoliageCatalogState.h"
#include "Vision/Vision.h"
#include "Vision/Integration/VisionTransmittancePort.h"
#include "Foliage/GridTransmittancePort.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t VisionNoSlot = UINT32_MAX;
struct FRuntimeVisionData;
enum class EVisionJournalMode : std::uint8_t
{
	Manual,
	Recording,
	Replay
};
struct FVisionFrameBank
{
	RuntimeSupport::FBuffer<Vision::FVisionObserver> Observers;
	RuntimeSupport::FBuffer<Vision::FVisionTarget> Targets;
	RuntimeSupport::FBuffer<Vision::FVisionCandidateRef> Discoveries;
	FRuntimeVisionFrameInput Frame;
};
struct FVisionOwnedLink
{
	FProviderDescriptor Descriptor;
	FProviderDataLease Context;
	FProviderBinding Binding;
	AITransport::FOwnedMessageProducer Outbound;
	FVisionProviderSetup Setup;
	std::uint64_t LaneBytes = 0;
	bool bUsed = false, bActive = false, bClosed = false, bReplay = false;
};
struct FVisionOwnedCredit
{
	FProviderWireKey Key;
	FProviderPeerKey Peer;
	FProviderTicket Ticket;
	FProviderDataLease Context;
	std::uint32_t Link = VisionNoSlot, Batch = VisionNoSlot, Elements = 0;
	std::uint64_t Capability = 0;
	std::uint32_t ResultSchema = 0;
	bool bUsed = false, bHeld = false, bTicket = false;
};
struct FVisionSolidBatch
{
	Vision::FVisionSequence Ticket = 0;
	std::uint32_t Credit = VisionNoSlot;
	std::size_t Count = 0;
	bool bUsed = false, bCancelled = false;
};
struct FVisionMediaBatch
{
	Foliage::FFoliageSequence Ticket = 0;
	std::uint32_t Credit = VisionNoSlot, SceneSlot = VisionNoSlot;
	std::size_t Count = 0;
	bool bUsed = false, bCancelled = false, bLocal = false;
};
struct FVisionLocalScene
{
	Foliage::FGridTransmittancePort Port;
	FRuntimeFoliageSceneLease Lease;
	bool bPublished = false;
};
class FVisionOwnedSolidPort final : public Vision::IVisionRayPort
{
public:
	explicit FVisionOwnedSolidPort(FRuntimeVisionData& Owner) noexcept : Data(Owner) {}
	[[nodiscard]] Vision::EVisionSubmitStatus Submit(Vision::FVisionSequence, std::span<const Vision::FVisionRayRequest>) noexcept override;
	[[nodiscard]] Vision::FVisionPoll Poll(Vision::FVisionSequence, std::span<Vision::FVisionRayResult>) noexcept override;
	void RequestCancel(Vision::FVisionSequence) noexcept override;

private:
	FRuntimeVisionData& Data;
};
class FVisionOwnedMediaPort final : public Foliage::ITransmittancePort
{
public:
	explicit FVisionOwnedMediaPort(FRuntimeVisionData& Owner) noexcept : Data(Owner) {}
	[[nodiscard]] Foliage::ETransmittanceSubmitStatus Submit(Foliage::FFoliageSequence,
															 std::span<const Foliage::FTransmittanceQuery>) noexcept override;
	[[nodiscard]] Foliage::FTransmittancePoll Poll(Foliage::FFoliageSequence, std::span<Foliage::FTransmittanceResult>) noexcept override;
	void RequestCancel(Foliage::FFoliageSequence) noexcept override;

private:
	FRuntimeVisionData& Data;
};
struct FRuntimeVisionData
{
	FRuntimeVisionData() noexcept : Solid(*this), Media(*this) {}
	FRuntimeVisionConfig Config;
	FRuntimeVisionSeeds InitialSeeds;
	FRuntimeFoliageCatalogState* Catalog = nullptr;
	std::uint64_t Instance = 0, Epoch = 0, BaseBytes = 0, LaneBytes = 0;
	std::uint64_t NextDomain = 1, DomainIncarnation = 0, LastTick = 0, SampleTick = 0;
	std::uint32_t Numerator = 0, Denominator = 0, VisiblePrefix = 0, ProviderCount = 0, ActiveBank = 0;
	std::uint32_t SelectedSolid = VisionNoSlot, SelectedMedia = VisionNoSlot, SelectedScene = VisionNoSlot;
	FAgentSourceKey Owner;
	Vision::EVisionStatus LastStatus = Vision::EVisionStatus::NotPrepared;
	bool bPristine = true, bClosed = false, bFreshFrame = false, bDispatchMismatch = false;
	Vision::FVision Core;
	FProviderLedger Ledger;
	FVisionOwnedSolidPort Solid;
	FVisionOwnedMediaPort Media;
	RuntimeSupport::TUnique<Vision::FVisionTransmittancePort> Composer;
	RuntimeSupport::FBuffer<FVisionLocalScene> LocalScenes;
	RuntimeSupport::FBuffer<FVisionOwnedLink> Links;
	RuntimeSupport::FBuffer<FVisionOwnedCredit> Credits;
	RuntimeSupport::FBuffer<FVisionSolidBatch> SolidBatches;
	RuntimeSupport::FBuffer<FVisionMediaBatch> MediaBatches;
	RuntimeSupport::FBuffer<Vision::FVisionRayRequest> SolidRequests;
	RuntimeSupport::FBuffer<Foliage::FTransmittanceQuery> MediaRequests;
	RuntimeSupport::FBuffer<Vision::FVisionRayResult> SolidResults;
	RuntimeSupport::FBuffer<Foliage::FTransmittanceResult> MediaResults;
	std::array<FVisionFrameBank, 2> Banks;
	RuntimeSupport::FBuffer<std::byte> WireBytes, ResultBytes, OutputBytes;
	EVisionJournalMode JournalMode = EVisionJournalMode::Manual;
	RuntimeSupport::FBuffer<FVisionDispatchRecord> Dispatches, ExpectedDispatches;
	RuntimeSupport::FBuffer<std::uint32_t> DispatchOffsets, ExpectedOffsets;
	RuntimeSupport::FBuffer<std::byte> DispatchBytes, ExpectedBytes;
	std::uint32_t DispatchUsed = 0, DispatchByteCount = 0, ExpectedCount = 0, ExpectedByteCount = 0;
	[[nodiscard]] std::uint32_t FindLink(std::uint64_t Id) const noexcept;
	[[nodiscard]] Vision::IVisionRayPort& CurrentPort() noexcept;
	[[nodiscard]] ERuntimeStatus DrainAndReset(std::uint64_t Tick) noexcept;
	void CancelCredit(std::uint32_t Index, std::uint64_t Tick) noexcept;
	void ClearCredit(std::uint32_t Index) noexcept;
	[[nodiscard]] EProviderStatus Dispatch(std::uint32_t Link, std::uint32_t Batch, std::uint64_t Capability,
										   std::span<const Vision::FVisionRayRequest>, std::span<const Foliage::FTransmittanceQuery>,
										   std::uint32_t& OutCredit) noexcept;
	[[nodiscard]] EVisionDisposition AdmitResult(FProviderPeerKey, const FVisionProviderResultView&, std::uint64_t Tick,
												 EProviderStatus& OutStatus) noexcept;
	[[nodiscard]] EVisionDisposition AdmitAck(FProviderPeerKey, FProviderWireKey, std::uint64_t Tick) noexcept;
	[[nodiscard]] EVisionDisposition Activate(std::uint32_t Link, bool bActive, bool bReplace, std::uint64_t Tick) noexcept;
	[[nodiscard]] FVisionCommandReply Command(FAgentSourceKey, const FVisionCommandView&, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus Publish(FStageContext&) noexcept;
};
} // namespace Nexus::AIRuntime
