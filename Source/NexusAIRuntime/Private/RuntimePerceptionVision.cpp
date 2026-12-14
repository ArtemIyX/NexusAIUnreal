#include "AIRuntime/RuntimeInstance.h"
#include "RuntimeInstanceState.h"
#include "RuntimeReplayOutput.h"
#include "AITransport/OwnedMessageLane.h"

#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
class FPerceptionVisionOperation
{
public:
	explicit FPerceptionVisionOperation(std::atomic_flag& InFlag) noexcept : Flag(InFlag), bHeld(!Flag.test_and_set(std::memory_order_acquire)) {}
	~FPerceptionVisionOperation() { if (bHeld) { Flag.clear(std::memory_order_release); } }
	explicit operator bool() const noexcept { return bHeld; }
private:
	std::atomic_flag& Flag;
	bool bHeld;
};
}
ERuntimeStatus FRuntimeInstance::AttachVisionProvider(FRuntimeOwner Owner, FProviderDescriptor Descriptor, FProviderDataLease Context,
	AITransport::FOwnedMessageProducer&& Producer, FVisionProviderHandle& Out) noexcept
{
	FPerceptionVisionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Vision) { return ERuntimeStatus::NotPrepared; }
	const auto Clock = State->Clock.Observe();
	if (Owner.bHost || (Clock.Tick != 0 && !Clock.bPaused) || State->bPerceptionRecording || State->Admission.Observe().bReplay) { return ERuntimeStatus::InvalidTransition; }
	AITransport::FOwnedMessageLaneDescription Port;
	if (Producer.Describe(Port) != AITransport::ETransportStatus::Success || Producer.IsClosed() || Producer.HasPublished()
		|| Port.MaxPayloadBytes < State->Config.Vision.ProviderRequestBytes
		|| Port.QueueSlots < State->Config.Vision.LogicalCreditsPerLink
		|| Port.Destination.Id != Descriptor.Peer.Source || Port.Destination.Generation != Descriptor.Peer.Generation) { return ERuntimeStatus::InvalidConfiguration; }
	bool bIngress = false;
	for (const auto& Stream : State->Admission.Streams)
	{
		if (Stream.bAttached && !Stream.bClosed && Stream.Binding.Requester.Id == Descriptor.Peer.Source
			&& Stream.Binding.Requester.Generation == Descriptor.Peer.Generation && Stream.Binding.Pair.Generation == Descriptor.Peer.Connection
			&& Stream.Binding.Responder.Id == Port.Source.Id && Stream.Binding.Responder.Generation == Port.Source.Generation)
		{
			const auto Limits = Stream.Reader.GetLimits();
			if (Limits.MaxReplyBytes < VisionReplyBytes || Limits.MaxSnapshotBytes < State->Config.Vision.ProviderResultBytes) { return ERuntimeStatus::InvalidConfiguration; }
			bIngress = true;
			break;
		}
	}
	if (!bIngress) { return ERuntimeStatus::InvalidConfiguration; }
	const auto Budget = (std::min)(State->Config.MaxReservedBytes, static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max()));
	if (State->Capacity.ReservedBytes > Budget || Port.RetainedStorageBytes > Budget - State->Capacity.ReservedBytes) { return ERuntimeStatus::CapacityExceeded; }
	const auto Status = State->Vision->AttachProvider(Descriptor, std::move(Context), std::move(Producer), Out);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	State->Capacity.VisionBytes += Port.RetainedStorageBytes;
	State->Capacity.ReservedBytes += Port.RetainedStorageBytes;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeInstance::CopyPerceptionVisionDispatch(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
	FVisionDispatchRecord& Out, std::size_t& OutWritten) const noexcept
{
	FPerceptionVisionOperation Guard(Operation);
	if (!Guard) { return ERuntimeStatus::Busy; }
	if (!HasHistoryOwner(Owner)) { return ERuntimeStatus::StaleOwner; }
	if (!State->Vision || Lifecycle != ERuntimeLifecycle::Stopped || (!State->bPerceptionRecording && !State->Admission.Observe().bReplay)) { return ERuntimeStatus::InvalidTransition; }
	if (!RuntimeReplayOutput::Disjoint({Bytes, RuntimeReplayOutput::Bytes(Out), RuntimeReplayOutput::Bytes(OutWritten)}))
	{ return ERuntimeStatus::InvalidConfiguration; }
	FVisionDispatchRecord Record;
	std::span<const std::byte> Canonical;
	const auto Status = State->Vision->ReadDispatch(Index, Record, Canonical);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	if (Bytes.size() < Canonical.size()) { return ERuntimeStatus::CapacityExceeded; }
	std::copy(Canonical.begin(), Canonical.end(), Bytes.begin());
	Out = Record; OutWritten = Canonical.size();
	return ERuntimeStatus::Ready;
}
}
