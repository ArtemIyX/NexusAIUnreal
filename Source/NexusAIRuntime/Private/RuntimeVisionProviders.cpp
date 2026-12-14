#include "RuntimeVisionData.h"
#include "RuntimeVisionWire.h"
#include <algorithm>
#include <cstring>
namespace Nexus::AIRuntime
{
namespace RuntimeVisionProviderState
{
constexpr auto SolidCapability = static_cast<std::uint64_t>(EVisionProviderCapability::SolidRays);
constexpr auto MediaCapability = static_cast<std::uint64_t>(EVisionProviderCapability::MediaTransmittance);
bool DescriptorValid(const FRuntimeVisionConfig& C, const FProviderDescriptor& D) noexcept
{
	const bool Solid = D.Capabilities == SolidCapability, Media = D.Capabilities == MediaCapability;
	return D.Id && D.Mode == EProviderMode::ExternalAsync && D.Units == EProviderUnits::Metres && (Solid || Media) &&
		   (!Media || C.MediaSupport != EVisionMediaSupport::Disabled) && D.Peer.Source && D.Peer.Generation && D.Peer.Connection &&
		   D.RequestSchema == (Solid ? VisionSolidRequestSchema : VisionMediaRequestSchema) &&
		   D.ResultSchema == (Solid ? VisionSolidResultSchema : VisionMediaResultSchema) && D.MaxInFlight &&
		   D.MaxInFlight <= C.LogicalCreditsPerLink;
}
bool ContextValid(const FProviderDataLease& Context) noexcept
{
	return Context && Context->GetSchema() == VisionProviderContextSchema && Context->GetBytes().empty() &&
		   !Context->GetRevision().empty() && Context->GetRevision().size() <= MaxProviderRevisionBytes;
}
bool Equal(std::span<const std::byte> A, std::span<const std::byte> B) noexcept
{
	return A.size() == B.size() && std::equal(A.begin(), A.end(), B.begin());
}
ERuntimeStatus Map(EProviderStatus Status) noexcept
{
	return Status == EProviderStatus::Ready													? ERuntimeStatus::Ready
		   : Status == EProviderStatus::Full || Status == EProviderStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded
		   : Status == EProviderStatus::AllocationFailure									? ERuntimeStatus::AllocationFailure
																							: ERuntimeStatus::InvalidConfiguration;
}
} // namespace RuntimeVisionProviderState
std::uint32_t FRuntimeVisionData::FindLink(std::uint64_t Id) const noexcept
{
	for (std::uint32_t I = 0; I < Links.size(); ++I)
	{
		if (Links[I].bUsed && Links[I].Descriptor.Id == Id)
		{
			return I;
		}
	}
	return VisionNoSlot;
}
ERuntimeStatus FRuntimeVisionState::AttachProvider(FProviderDescriptor Descriptor, FProviderDataLease Context,
												   AITransport::FOwnedMessageProducer&& Outbound, FVisionProviderHandle& Out) noexcept
{
	if (!Data || Data->bClosed)
	{
		return ERuntimeStatus::NotPrepared;
	}
	auto& D = *Data;
	AITransport::FOwnedMessageLaneDescription Port;
	if (!D.bPristine || D.JournalMode != EVisionJournalMode::Manual || !RuntimeVisionProviderState::DescriptorValid(D.Config, Descriptor) ||
		!RuntimeVisionProviderState::ContextValid(Context) || D.FindLink(Descriptor.Id) != VisionNoSlot ||
		D.ProviderCount >= D.Links.size() || Outbound.IsClosed() || Outbound.HasPublished() ||
		Outbound.Describe(Port) != AITransport::ETransportStatus::Success || Port.MaxPayloadBytes < D.Config.ProviderRequestBytes ||
		Port.QueueSlots < D.Config.LogicalCreditsPerLink || Port.Destination.Id != Descriptor.Peer.Source ||
		Port.Destination.Generation != Descriptor.Peer.Generation)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	if (D.BaseBytes > D.Config.MaxReservedBytes || D.LaneBytes > D.Config.MaxReservedBytes - D.BaseBytes ||
		Port.RetainedStorageBytes > D.Config.MaxReservedBytes - D.BaseBytes - D.LaneBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	FProviderBinding Binding;
	const auto Bound = D.Ledger.Bind(Descriptor, {}, Binding);
	if (Bound != EProviderStatus::Ready)
	{
		return RuntimeVisionProviderState::Map(Bound);
	}
	const auto Index = D.ProviderCount;
	auto& Link = D.Links[Index];
	Link.Descriptor = Descriptor;
	Link.Context = std::move(Context);
	Link.Binding = Binding;
	Link.Outbound = std::move(Outbound);
	Link.LaneBytes = Port.RetainedStorageBytes;
	Link.bUsed = true;
	Link.bActive = true;
	Link.Setup.Descriptor = Descriptor;
	Link.Setup.QueueSlots = Port.QueueSlots;
	Link.Setup.ContextRevisionBytes = static_cast<std::uint8_t>(Link.Context->GetRevision().size());
	std::copy(Link.Context->GetRevision().begin(), Link.Context->GetRevision().end(), Link.Setup.ContextRevision.begin());
	D.LaneBytes += Port.RetainedStorageBytes;
	++D.ProviderCount;
	FVisionProviderHandle Handle;
	Handle.Instance = D.Instance;
	Handle.Epoch = D.Epoch;
	Handle.Slot = Index;
	Handle.Generation = Index + 1;
	Out = Handle;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeVisionState::AttachReplayProvider(const FVisionProviderSetup& Setup, FProviderDataLease Context) noexcept
{
	if (!Data || Data->bClosed)
	{
		return ERuntimeStatus::NotPrepared;
	}
	auto& D = *Data;
	if (!D.bPristine || D.DispatchUsed || !RuntimeVisionProviderState::DescriptorValid(D.Config, Setup.Descriptor) ||
		!RuntimeVisionProviderState::ContextValid(Context) || Setup.ContextRevisionBytes == 0 ||
		Setup.ContextRevisionBytes > MaxProviderRevisionBytes || Setup.ContextRevisionBytes != Context->GetRevision().size() ||
		!RuntimeVisionProviderState::Equal(std::span{Setup.ContextRevision}.first(Setup.ContextRevisionBytes), Context->GetRevision()) ||
		D.FindLink(Setup.Descriptor.Id) != VisionNoSlot || D.ProviderCount >= D.Links.size() ||
		Setup.QueueSlots < D.Config.LogicalCreditsPerLink)
	{
		return ERuntimeStatus::InvalidReplay;
	}
	AITransport::FOwnedMessageLaneConfig Config;
	Config.QueueSlots = Setup.QueueSlots;
	Config.MaxPayloadBytes = D.Config.ProviderRequestBytes;
	AITransport::FChannelCapacity Capacity;
	if (AITransport::FOwnedMessageLane::Measure(Config, Capacity) != AITransport::ETransportStatus::Success)
	{
		return ERuntimeStatus::InvalidReplay;
	}
	if (D.BaseBytes > D.Config.MaxReservedBytes || D.LaneBytes > D.Config.MaxReservedBytes - D.BaseBytes ||
		Capacity.ReservedBytes > D.Config.MaxReservedBytes - D.BaseBytes - D.LaneBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	FProviderBinding Binding;
	const auto Bound = D.Ledger.Bind(Setup.Descriptor, {}, Binding);
	if (Bound != EProviderStatus::Ready)
	{
		return RuntimeVisionProviderState::Map(Bound);
	}
	auto& Link = D.Links[D.ProviderCount++];
	Link.Descriptor = Setup.Descriptor;
	Link.Context = std::move(Context);
	Link.Binding = Binding;
	Link.Setup = Setup;
	Link.LaneBytes = Capacity.ReservedBytes;
	Link.bUsed = true;
	Link.bActive = true;
	Link.bReplay = true;
	D.LaneBytes += Capacity.ReservedBytes;
	return ERuntimeStatus::Ready;
}
std::uint32_t FRuntimeVisionState::ProviderCount() const noexcept
{
	return Data ? Data->ProviderCount : 0;
}
ERuntimeStatus FRuntimeVisionState::ReadProviderSetup(std::uint32_t Index, FVisionProviderSetup& Out) const noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (Index >= Data->ProviderCount)
	{
		return ERuntimeStatus::Empty;
	}
	Out = Data->Links[Index].Setup;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeVisionState::BeginRecording() noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (!Data->bPristine || Data->bClosed || Data->JournalMode != EVisionJournalMode::Manual)
	{
		return ERuntimeStatus::InvalidReplay;
	}
	if (!Data->Config.MaxDispatchRecords || !Data->Config.MaxDispatchBytes)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	Data->JournalMode = EVisionJournalMode::Recording;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeVisionState::PrepareReplayDispatches(std::span<const FVisionReplayDispatch> Entries) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	auto& D = *Data;
	if (!D.bPristine || D.DispatchUsed || D.bClosed || Entries.size() > D.ExpectedDispatches.size())
	{
		return ERuntimeStatus::InvalidReplay;
	}
	std::size_t Total = 0;
	std::uint64_t LastTick = 0;
	for (std::size_t I = 0; I < Entries.size(); ++I)
	{
		const auto& Entry = Entries[I];
		if (Entry.Record.Tick < LastTick || Entry.Bytes.size() != Entry.Record.ByteCount ||
			Entry.Bytes.size() > D.Config.ProviderRequestBytes || Entry.Bytes.size() > D.ExpectedBytes.size() - Total ||
			Entry.Record.Outcome > EVisionDispatchOutcome::Closed || D.FindLink(Entry.Record.Key.Provider) == VisionNoSlot)
		{
			return ERuntimeStatus::InvalidReplay;
		}
		FVisionProviderRequestView Request;
		const auto Status = DecodeVisionProviderRequest(Entry.Bytes, {D.SolidRequests, D.MediaRequests, {}, {}}, Request);
		Request.Record.Outcome = Entry.Record.Outcome;
		if (Status != ERuntimeStatus::Ready || Request.Record != Entry.Record)
		{
			return ERuntimeStatus::InvalidReplay;
		}
		for (std::size_t J = 0; J < I; ++J)
		{
			if (Entries[J].Record.Key == Entry.Record.Key && Entries[J].Record.Outcome == EVisionDispatchOutcome::Published)
			{
				return ERuntimeStatus::InvalidReplay;
			}
		}
		LastTick = Entry.Record.Tick;
		Total += Entry.Bytes.size();
	}
	Total = 0;
	for (std::size_t I = 0; I < Entries.size(); ++I)
	{
		D.ExpectedDispatches[I] = Entries[I].Record;
		D.ExpectedOffsets[I] = static_cast<std::uint32_t>(Total);
		std::copy(Entries[I].Bytes.begin(), Entries[I].Bytes.end(), D.ExpectedBytes.begin() + Total);
		Total += Entries[I].Bytes.size();
	}
	D.ExpectedCount = static_cast<std::uint32_t>(Entries.size());
	D.ExpectedByteCount = static_cast<std::uint32_t>(Total);
	D.JournalMode = EVisionJournalMode::Replay;
	return ERuntimeStatus::Ready;
}
std::uint32_t FRuntimeVisionState::DispatchCount() const noexcept
{
	return Data ? Data->DispatchUsed : 0;
}
ERuntimeStatus FRuntimeVisionState::ReadDispatch(std::uint32_t Index, FVisionDispatchRecord& Out,
												 std::span<const std::byte>& Bytes) const noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (Index >= Data->DispatchUsed)
	{
		return ERuntimeStatus::Empty;
	}
	const auto Record = Data->Dispatches[Index];
	Bytes = std::span{Data->DispatchBytes}.subspan(Data->DispatchOffsets[Index], Record.ByteCount);
	Out = Record;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimeVisionState::CopyDispatch(std::uint32_t Index, std::span<std::byte> Bytes, FVisionDispatchRecord& Out) const noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (Index >= Data->DispatchUsed)
	{
		return ERuntimeStatus::Empty;
	}
	const auto Record = Data->Dispatches[Index];
	if (Bytes.size() < Record.ByteCount)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::memmove(Bytes.data(), Data->DispatchBytes.data() + Data->DispatchOffsets[Index], Record.ByteCount);
	Out = Record;
	return ERuntimeStatus::Ready;
}
bool FRuntimeVisionState::DispatchReplayComplete() const noexcept
{
	return !Data ||
		   (!Data->bDispatchMismatch && (Data->JournalMode != EVisionJournalMode::Replay || Data->DispatchUsed == Data->ExpectedCount));
}
void FRuntimeVisionData::ClearCredit(std::uint32_t Index) noexcept
{
	if (!Credits[Index].bHeld && !Credits[Index].bTicket)
	{
		Credits[Index] = {};
	}
}
void FRuntimeVisionData::CancelCredit(std::uint32_t Index, std::uint64_t Tick) noexcept
{
	if (Index == VisionNoSlot || Index >= Credits.size())
	{
		return;
	}
	auto& Credit = Credits[Index];
	if (Credit.bUsed && Credit.bTicket)
	{
		static_cast<void>(Ledger.RequestCancel(Credit.Ticket, Tick));
		FProviderResult Result;
		if (Ledger.Poll(Credit.Ticket, ResultBytes, Result) == EProviderStatus::Ready)
		{
			Credit.bTicket = false;
		}
	}
	ClearCredit(Index);
}
EProviderStatus FRuntimeVisionData::Dispatch(std::uint32_t LinkIndex, std::uint32_t Batch, std::uint64_t Capability,
											 std::span<const Vision::FVisionRayRequest> Rays,
											 std::span<const Foliage::FTransmittanceQuery> Queries, std::uint32_t& OutCredit) noexcept
{
	if (LinkIndex >= Links.size())
	{
		return EProviderStatus::Unavailable;
	}
	auto& Link = Links[LinkIndex];
	if (bClosed || !Link.bUsed || !Link.bActive || Link.bClosed || Link.Descriptor.Capabilities != Capability)
	{
		return EProviderStatus::Unavailable;
	}
	std::uint32_t Free = VisionNoSlot;
	const auto Begin = LinkIndex * Config.LogicalCreditsPerLink;
	for (std::uint32_t I = Begin; I < Begin + Config.LogicalCreditsPerLink; ++I)
	{
		if (!Credits[I].bUsed)
		{
			Free = I;
			break;
		}
	}
	if (Free == VisionNoSlot)
	{
		return EProviderStatus::Full;
	}
	auto Input = RuntimeVisionWire::FArchive::Write(WireBytes);
	std::size_t Count = Rays.empty() ? Queries.size() : Rays.size();
	Input.Count(Count);
	for (const auto& Ray : Rays)
	{
		auto Value = Ray;
		Input.Ray(Value);
	}
	for (const auto& Query : Queries)
	{
		auto Value = Query;
		Input.Query(Value);
	}
	if (!Input.bValid)
	{
		return EProviderStatus::Invalid;
	}
	FProviderReservation Reservation;
	FProviderDispatchView View;
	auto Status = Ledger.Reserve(Link.Binding, LastTick,
								 {Capability, Link.Descriptor.RequestSchema, 0, std::span{WireBytes}.first(Input.Position), Link.Context},
								 Reservation, View);
	if (Status != EProviderStatus::Ready)
	{
		return Status;
	}
	FVisionProviderRequestView Packet;
	Packet.Record = {LastTick, View.Key, Capability, View.Schema, View.ExpiryTick, 0, static_cast<std::uint32_t>(Count)};
	Packet.Owner = Owner;
	Packet.DomainIncarnation = DomainIncarnation;
	Packet.SceneRevision = Banks[ActiveBank].Frame.SceneRevision;
	Packet.LocalScene = Banks[ActiveBank].Frame.LocalScene;
	Packet.MediaAccuracy = Config.MediaAccuracy;
	Packet.ContextRevision = Link.Context->GetRevision();
	Packet.Solid = Rays;
	Packet.Media = Queries;
	std::size_t Written = 0;
	if (!View.Data.empty() || EncodeVisionProviderRequest(Packet, WireBytes, Written) != ERuntimeStatus::Ready)
	{
		static_cast<void>(Ledger.Abort(Reservation));
		return EProviderStatus::Invalid;
	}
	Packet.Record.ByteCount = static_cast<std::uint32_t>(Written);
	if (JournalMode != EVisionJournalMode::Manual &&
		(DispatchUsed >= Dispatches.size() || Written > DispatchBytes.size() - DispatchByteCount))
	{
		static_cast<void>(Ledger.Abort(Reservation));
		return EProviderStatus::Full;
	}
	if (JournalMode == EVisionJournalMode::Replay)
	{
		if (DispatchUsed < ExpectedCount)
		{
			Packet.Record.Outcome = ExpectedDispatches[DispatchUsed].Outcome;
		}
		if (DispatchUsed >= ExpectedCount || ExpectedDispatches[DispatchUsed] != Packet.Record ||
			!RuntimeVisionProviderState::Equal(
				std::span{WireBytes}.first(Written),
				std::span{ExpectedBytes}.subspan(ExpectedOffsets[DispatchUsed], ExpectedDispatches[DispatchUsed].ByteCount)))
		{
			static_cast<void>(Ledger.Abort(Reservation));
			bDispatchMismatch = true;
			return EProviderStatus::Failed;
		}
	}
	else
	{
		const auto Sent = Link.Outbound.TrySend(View.Schema, std::span{WireBytes}.first(Written));
		if (Sent == AITransport::ETransportStatus::Full)
		{
			Packet.Record.Outcome = EVisionDispatchOutcome::Full;
		}
		else if (Sent == AITransport::ETransportStatus::Closed)
		{
			Packet.Record.Outcome = EVisionDispatchOutcome::Closed;
		}
		else if (Sent != AITransport::ETransportStatus::Success)
		{
			static_cast<void>(Ledger.Abort(Reservation));
			bDispatchMismatch = true;
			return EProviderStatus::Failed;
		}
	}
	if (JournalMode != EVisionJournalMode::Manual)
	{
		Dispatches[DispatchUsed] = Packet.Record;
		DispatchOffsets[DispatchUsed] = DispatchByteCount;
		std::copy_n(WireBytes.data(), Written, DispatchBytes.data() + DispatchByteCount);
		DispatchByteCount += static_cast<std::uint32_t>(Written);
		++DispatchUsed;
	}
	if (Packet.Record.Outcome != EVisionDispatchOutcome::Published)
	{
		static_cast<void>(Ledger.Abort(Reservation));
		return Packet.Record.Outcome == EVisionDispatchOutcome::Full ? EProviderStatus::Full : EProviderStatus::Unavailable;
	}
	FProviderTicket Ticket;
	Status = Ledger.Commit(Reservation, Ticket);
	if (Status != EProviderStatus::Ready)
	{
		bDispatchMismatch = true;
		return Status;
	}
	auto& Credit = Credits[Free];
	Credit.Key = Packet.Record.Key;
	Credit.Peer = Link.Descriptor.Peer;
	Credit.Ticket = Ticket;
	Credit.Context = Link.Context;
	Credit.Link = LinkIndex;
	Credit.Batch = Batch;
	Credit.Elements = Packet.Record.Elements;
	Credit.Capability = Capability;
	Credit.ResultSchema = Link.Descriptor.ResultSchema;
	Credit.bUsed = true;
	Credit.bHeld = true;
	Credit.bTicket = true;
	OutCredit = Free;
	return EProviderStatus::Ready;
}
EVisionDisposition FRuntimeVisionData::AdmitAck(FProviderPeerKey Peer, FProviderWireKey Key, std::uint64_t Tick) noexcept
{
	for (std::uint32_t I = 0; I < Credits.size(); ++I)
	{
		auto& Credit = Credits[I];
		if (!Credit.bUsed || Credit.Key != Key || Credit.Peer != Peer)
		{
			continue;
		}
		Credit.bHeld = false;
		ClearCredit(I);
		LastTick = Tick;
		return EVisionDisposition::Ready;
	}
	return EVisionDisposition::Invalid;
}
EVisionDisposition FRuntimeVisionData::AdmitResult(FProviderPeerKey Peer, const FVisionProviderResultView& Packet, std::uint64_t Tick,
												   EProviderStatus& OutStatus) noexcept
{
	for (std::uint32_t I = 0; I < Credits.size(); ++I)
	{
		auto& Credit = Credits[I];
		if (!Credit.bUsed || Credit.Key != Packet.Key || Credit.Peer != Peer)
		{
			continue;
		}
		if (Credit.Capability != Packet.Capability || Credit.ResultSchema != Packet.Schema ||
			!RuntimeVisionProviderState::Equal(Packet.ContextRevision, Credit.Context->GetRevision()))
		{
			OutStatus = EProviderStatus::StaleRevision;
			return EVisionDisposition::Invalid;
		}
		const bool bIsSolidResult = Credit.Capability == RuntimeVisionProviderState::SolidCapability;
		const auto Count = bIsSolidResult ? Packet.Solid.size() : Packet.Media.size();
		if (Packet.Outcome == EProviderStatus::Ready && Count != Credit.Elements)
		{
			OutStatus = EProviderStatus::Invalid;
			return EVisionDisposition::Invalid;
		}
		if (Credit.bTicket && Packet.Outcome == EProviderStatus::Ready)
		{
			const auto Offset = std::size_t(Credit.Batch) * Config.Profile.Limits.MaxRaysPerFrame;
			for (std::size_t R = 0; R < Count; ++R)
			{
				const auto Sequence = bIsSolidResult ? Packet.Solid[R].Sequence : Packet.Media[R].Sequence;
				bool Matched = false;
				for (std::size_t S = 0; S < Credit.Elements; ++S)
				{
					if (bIsSolidResult && SolidRequests[Offset + S].Sequence == Sequence)
					{
						Matched = true;
					}
					if (!bIsSolidResult && MediaRequests[Offset + S].Sequence == Sequence &&
						MediaRequests[Offset + S].Revision == Packet.Media[R].Revision)
					{
						Matched = true;
					}
				}
				for (std::size_t S = 0; S < R; ++S)
				{
					if ((bIsSolidResult ? Packet.Solid[S].Sequence : Packet.Media[S].Sequence) == Sequence)
					{
						Matched = false;
						break;
					}
				}
				if (!Matched)
				{
					OutStatus = EProviderStatus::Invalid;
					return EVisionDisposition::Invalid;
				}
			}
		}
		if (!Credit.bTicket)
		{
			Credit.bHeld = false;
			ClearCredit(I);
			OutStatus = EProviderStatus::StaleTicket;
			return EVisionDisposition::StaleFrame;
		}
		std::size_t Written = 0;
		const auto Encoded = EncodeVisionProviderResult(Packet, ResultBytes, Written);
		if (Encoded != ERuntimeStatus::Ready)
		{
			OutStatus = EProviderStatus::Invalid;
			return EVisionDisposition::Invalid;
		}
		OutStatus = Ledger.AdmitResult(Tick, Peer, Packet.Key, Packet.Capability, Packet.Schema, Packet.ContextRevision, Packet.Outcome,
									   std::span{ResultBytes}.first(Written));
		if (OutStatus != EProviderStatus::Ready)
		{
			return EVisionDisposition::Invalid;
		}
		Credit.bHeld = false;
		return EVisionDisposition::Ready;
	}
	OutStatus = EProviderStatus::StaleTicket;
	return EVisionDisposition::Invalid;
}
EVisionDisposition FRuntimeVisionData::Activate(std::uint32_t Index, bool Active, bool Replace, std::uint64_t Tick) noexcept
{
	if (Index >= Links.size() || !Links[Index].bUsed)
	{
		return EVisionDisposition::UnknownProvider;
	}
	auto& Link = Links[Index];
	if (Link.bClosed)
	{
		return EVisionDisposition::Unavailable;
	}
	if (Link.bActive == Active && !Replace)
	{
		return EVisionDisposition::Ready;
	}
	FProviderBinding Binding;
	const auto Status =
		Active ? (Link.bActive ? Ledger.Replace(Link.Binding, Link.Descriptor, {}, Binding) : Ledger.Bind(Link.Descriptor, {}, Binding))
		: Link.bActive ? Ledger.RemoveBinding(Link.Binding)
					   : EProviderStatus::Ready;
	if (Status != EProviderStatus::Ready)
	{
		return Status == EProviderStatus::IdentityExhausted ? EVisionDisposition::IdentityExhausted : EVisionDisposition::Capacity;
	}
	if (SelectedSolid == Index || SelectedMedia == Index)
	{
		const auto Drained = DrainAndReset(Tick);
		if (Drained != ERuntimeStatus::Ready)
		{
			bDispatchMismatch = true;
		}
		LastStatus = Vision::EVisionStatus::AdapterUnavailable;
		bFreshFrame = false;
	}
	Link.bActive = Active;
	if (Active)
	{
		Link.Binding = Binding;
	}
	return EVisionDisposition::Ready;
}
ERuntimeStatus FRuntimeVisionState::ActivateProvider(FVisionProviderHandle Handle, bool Active, bool Replace, std::uint64_t Tick) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::NotPrepared;
	}
	if (Handle.Instance != Data->Instance || Handle.Epoch != Data->Epoch || Handle.Slot >= Data->ProviderCount ||
		Handle.Generation != Handle.Slot + 1)
	{
		return ERuntimeStatus::InvalidConfiguration;
	}
	return Data->Activate(Handle.Slot, Active, Replace, Tick) == EVisionDisposition::Ready ? ERuntimeStatus::Ready
																						   : ERuntimeStatus::InvalidConfiguration;
}
} // namespace Nexus::AIRuntime
