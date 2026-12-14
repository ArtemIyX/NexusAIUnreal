#include "RuntimeVisionData.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include <algorithm>
#include <array>
namespace Nexus::AIRuntime
{
Vision::IVisionRayPort& FRuntimeVisionData::CurrentPort() noexcept
{
	return Banks[ActiveBank].Frame.Mode == EVisionBackendMode::SolidAndMedia ? static_cast<Vision::IVisionRayPort&>(*Composer)
																			 : static_cast<Vision::IVisionRayPort&>(Solid);
}
ERuntimeStatus FRuntimeVisionData::DrainAndReset(std::uint64_t Tick) noexcept
{
	LastTick = Tick;
	for (std::size_t I = 0; I < SolidBatches.size(); ++I)
	{
		if (SolidBatches[I].bUsed)
		{
			Solid.RequestCancel(SolidBatches[I].Ticket);
		}
	}
	for (std::size_t I = 0; I < MediaBatches.size(); ++I)
	{
		if (MediaBatches[I].bUsed)
		{
			Media.RequestCancel(MediaBatches[I].Ticket);
		}
	}
	const auto Status = Core.Shutdown(CurrentPort());
	for (std::size_t I = 0; I < SolidBatches.size(); ++I)
	{
		if (SolidBatches[I].bUsed)
		{
			static_cast<void>(Solid.Poll(SolidBatches[I].Ticket, SolidResults));
		}
	}
	for (std::size_t I = 0; I < MediaBatches.size(); ++I)
	{
		if (MediaBatches[I].bUsed)
		{
			static_cast<void>(Media.Poll(MediaBatches[I].Ticket, MediaResults));
		}
	}
	if (Status != Vision::EVisionStatus::Ok || Core.ResetAfterDrain() != Vision::EVisionStatus::Ok)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	return ERuntimeStatus::Ready;
}
FVisionCommandReply FRuntimeVisionData::Command(FAgentSourceKey Source, const FVisionCommandView& Command, std::uint64_t Tick) noexcept
{
	FVisionCommandReply Reply;
	Reply.Kind = Command.Kind;
	Reply.Tick = Tick;
	Reply.FrameSequence = Banks[ActiveBank].Frame.Sequence;
	Reply.DomainIncarnation = DomainIncarnation;
	Reply.DomainStatus = LastStatus;
	Reply.Counters = Core.GetCounters();
	const auto Done = [&](EVisionDisposition Status)
	{
		Reply.Disposition = Status;
		Reply.FrameSequence = Banks[ActiveBank].Frame.Sequence;
		Reply.DomainIncarnation = DomainIncarnation;
		Reply.DomainStatus = LastStatus;
		Reply.Counters = Core.GetCounters();
		return Reply;
	};
	if (bClosed)
	{
		return Done(EVisionDisposition::Closed);
	}
	if (Command.Kind == EVisionCommand::ReadCounters)
	{
		return Done(EVisionDisposition::Ready);
	}
	if (Command.Kind == EVisionCommand::SetProviderActive)
	{
		const auto Index = FindLink(Command.Provider);
		if (Index == VisionNoSlot)
		{
			return Done(EVisionDisposition::UnknownProvider);
		}
		const auto Peer = Links[Index].Descriptor.Peer;
		if (FAgentSourceKey{Peer.Source, Peer.Generation, Peer.Connection} != Source)
		{
			return Done(EVisionDisposition::Forbidden);
		}
		return Done(Activate(Index, Command.bActive, Command.bReplace, Tick));
	}
	if (Owner.Id && Owner != Source)
	{
		return Done(EVisionDisposition::Forbidden);
	}
	if (Command.Kind == EVisionCommand::CancelFrame)
	{
		if (!Owner.Id)
		{
			return Done(EVisionDisposition::AlreadyTerminal);
		}
		if (Command.ExpectedSequence && Command.ExpectedSequence != Banks[ActiveBank].Frame.Sequence)
		{
			return Done(EVisionDisposition::StaleFrame);
		}
		if (DrainAndReset(Tick) != ERuntimeStatus::Ready)
		{
			bDispatchMismatch = true;
			return Done(EVisionDisposition::Unavailable);
		}
		bFreshFrame = false;
		LastStatus = Vision::EVisionStatus::Ok;
		return Done(EVisionDisposition::Cancelled);
	}
	const auto& Frame = Command.Frame;
	if (Frame.SampleTick != Tick)
	{
		return Done(EVisionDisposition::StaleFrame);
	}
	if (Frame.Sequence <= Banks[ActiveBank].Frame.Sequence)
	{
		return Done(EVisionDisposition::StaleFrame);
	}
	if (Frame.Mode == EVisionBackendMode::SolidAndMedia && Config.MediaSupport == EVisionMediaSupport::Disabled)
	{
		return Done(EVisionDisposition::Unavailable);
	}
	if (Frame.Mode == EVisionBackendMode::SolidOnly &&
		(Frame.MediaProvider || Frame.SceneRevision || Frame.LocalScene.Id || Frame.LocalScene.Revision))
	{
		return Done(EVisionDisposition::Invalid);
	}
	const auto SolidLink = FindLink(Frame.SolidProvider);
	if (SolidLink == VisionNoSlot ||
		Links[SolidLink].Descriptor.Capabilities != static_cast<std::uint64_t>(EVisionProviderCapability::SolidRays))
	{
		return Done(EVisionDisposition::UnknownProvider);
	}
	if (!Links[SolidLink].bActive || Links[SolidLink].bClosed)
	{
		return Done(EVisionDisposition::Unavailable);
	}
	std::uint32_t MediaLink = VisionNoSlot, SceneSlot = VisionNoSlot;
	FRuntimeFoliageSceneLease Scene;
	if (Frame.Mode == EVisionBackendMode::SolidAndMedia)
	{
		if (!Frame.SceneRevision)
		{
			return Done(EVisionDisposition::Invalid);
		}
		if (Frame.MediaBackend == EVisionMediaBackend::External)
		{
			if (Frame.LocalScene.Id || Frame.LocalScene.Revision)
			{
				return Done(EVisionDisposition::Invalid);
			}
			MediaLink = FindLink(Frame.MediaProvider);
			if (MediaLink == VisionNoSlot ||
				Links[MediaLink].Descriptor.Capabilities != static_cast<std::uint64_t>(EVisionProviderCapability::MediaTransmittance))
			{
				return Done(EVisionDisposition::UnknownProvider);
			}
			if (!Links[MediaLink].bActive || Links[MediaLink].bClosed)
			{
				return Done(EVisionDisposition::Unavailable);
			}
		}
		else
		{
			if (Config.MediaSupport != EVisionMediaSupport::LocalOrExternal || !Catalog || Frame.MediaProvider || !Frame.LocalScene.Id ||
				Frame.LocalScene.Revision != Frame.SceneRevision)
			{
				return Done(EVisionDisposition::Invalid);
			}
			for (std::uint32_t I = 0; I < VisiblePrefix; ++I)
			{
				FRuntimeFoliageCatalogEntryView Entry;
				if (Catalog->ReadEntry(I, VisiblePrefix, Entry) == EFoliageSceneStatus::Ready && Entry.Key == Frame.LocalScene)
				{
					SceneSlot = I;
					Scene = Entry.Lease;
					break;
				}
			}
			if (SceneSlot >= LocalScenes.size() || !Scene)
			{
				return Done(EVisionDisposition::UnknownScene);
			}
		}
	}
	std::uint64_t Time = 0;
	if (SimulationTickToMicroseconds(Tick, Numerator, Denominator, Time) != ERuntimeStatus::Ready)
	{
		return Done(EVisionDisposition::Invalid);
	}
	const Vision::FVisionFrame Candidate{Tick, Time, Frame.Observers, Frame.Targets, nullptr};
	if (Core.ValidateFrame(Candidate, CurrentPort()) != Vision::EVisionStatus::Ok)
	{
		return Done(EVisionDisposition::Invalid);
	}
	if (!Owner.Id && NextDomain == UINT64_MAX)
	{
		return Done(EVisionDisposition::IdentityExhausted);
	}
	if (SceneSlot != VisionNoSlot && !LocalScenes[SceneSlot].bPublished)
	{
		if (LocalScenes[SceneSlot].Port.Publish(Scene.GetSnapshot()) != Foliage::EFoliageBuildStatus::Ready)
		{
			return Done(EVisionDisposition::Capacity);
		}
		LocalScenes[SceneSlot].Lease = Scene;
		LocalScenes[SceneSlot].bPublished = true;
	}
	const auto& Previous = Banks[ActiveBank].Frame;
	if (Frame.Mode != Previous.Mode ||
		(Owner.Id && (SelectedSolid != SolidLink || Frame.MediaBackend != Previous.MediaBackend || SelectedMedia != MediaLink ||
					  Frame.SceneRevision != Previous.SceneRevision || Frame.LocalScene != Previous.LocalScene)))
	{
		if (DrainAndReset(Tick) != ERuntimeStatus::Ready)
		{
			bDispatchMismatch = true;
			return Done(EVisionDisposition::Unavailable);
		}
	}
	if (!Owner.Id)
	{
		Owner = Source;
		DomainIncarnation = NextDomain++;
	}
	const auto Bank = 1U - ActiveBank;
	Banks[Bank].Frame = Frame;
	ActiveBank = Bank;
	SelectedSolid = SolidLink;
	SelectedMedia = MediaLink;
	SelectedScene = SceneSlot;
	SampleTick = Frame.SampleTick;
	bFreshFrame = true;
	return Done(EVisionDisposition::Ready);
}
ERuntimeStatus FRuntimeVisionData::Publish(FStageContext& Context) noexcept
{
	FRuntimeVisionOutputView Output;
	Output.Owner = Owner;
	Output.DomainIncarnation = DomainIncarnation;
	Output.FrameSequence = Banks[ActiveBank].Frame.Sequence;
	Output.Tick = Context.Tick();
	Output.SampleTick = SampleTick;
	Output.Mode = Banks[ActiveBank].Frame.Mode;
	Output.MediaBackend = Banks[ActiveBank].Frame.MediaBackend;
	Output.MediaAccuracy = Config.MediaAccuracy;
	Output.SceneRevision = Banks[ActiveBank].Frame.SceneRevision;
	Output.LocalScene = Banks[ActiveBank].Frame.LocalScene;
	if (SelectedSolid < Links.size())
	{
		Output.SolidContextRevision = Links[SelectedSolid].Context->GetRevision();
	}
	if (Output.Mode == EVisionBackendMode::SolidAndMedia)
	{
		if (Output.MediaBackend == EVisionMediaBackend::External && SelectedMedia < Links.size())
		{
			Output.MediaContextRevision = Links[SelectedMedia].Context->GetRevision();
		}
		else if (SelectedScene < LocalScenes.size())
		{
			Output.MediaContextRevision = LocalScenes[SelectedScene].Lease.GetContext()->GetRevision();
		}
	}
	Output.DomainStatus = LastStatus;
	Output.Counters = Core.GetCounters();
	Output.Observations = Core.GetObservations();
	Output.Transitions = Core.GetTransitions();
	std::size_t Written = 0;
	const auto Status = EncodeVisionOutput(Output, OutputBytes, Written);
	if (Status != ERuntimeStatus::Ready)
	{
		return Status;
	}
	return Context.Publish(std::span{OutputBytes}.first(Written));
}
ERuntimeStatus FRuntimeVisionState::Execute(FStageContext& Context) noexcept
{
	if (!Data || Data->bClosed)
	{
		return ERuntimeStatus::NotPrepared;
	}
	auto& D = *Data;
	if (D.bDispatchMismatch)
	{
		return ERuntimeStatus::InvalidReplay;
	}
	std::uint64_t Now = 0;
	const auto Time = SimulationTickToMicroseconds(Context.Tick(), D.Numerator, D.Denominator, Now);
	if (Time != ERuntimeStatus::Ready)
	{
		return Time;
	}
	D.LastTick = Context.Tick();
	D.bPristine = false;
	D.bFreshFrame = false;
	const auto Complete = [&](const FRuntimeRequestView& Request, const FVisionCommandReply& Reply) noexcept
	{
		std::array<std::byte, VisionReplyBytes> Bytes{};
		std::size_t Written = 0;
		const auto Status = EncodeVisionReply(Reply, Bytes, Written);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
		return Context.CompleteRequest(Request.Key, VisionReplySchema, std::span{Bytes}.first(Written));
	};
	for (const auto& Request : Context.Requests())
	{
		if (Request.ReplyCapacity < VisionReplyBytes)
		{
			const auto Status =
				Context.CompleteRequest(Request.Key, VisionReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
			continue;
		}
		FVisionCommandReply Reply;
		Reply.Tick = Context.Tick();
		const FAgentSourceKey Source{Request.Key.Source, Request.Key.Generation, Request.Key.Connection};
		if (Request.Schema == VisionCommandSchema)
		{
			auto& Bank = D.Banks[1U - D.ActiveBank];
			FVisionCommandView Command;
			const bool SnapshotValid = !Request.bHasSnapshot || Request.SnapshotSchema == VisionCommandSchema;
			const auto Status = SnapshotValid ? DecodeVisionCommand(Request.Payload, Request.SnapshotBytes,
																	{Bank.Observers, Bank.Targets, Bank.Discoveries}, Command)
											  : ERuntimeStatus::InvalidConfiguration;
			if (Status == ERuntimeStatus::Ready && ((Command.Kind == EVisionCommand::SubmitFrame) == Request.bHasSnapshot))
			{
				if (Command.Kind == EVisionCommand::ReadCounters)
				{
					continue;
				}
				Reply = D.Command(Source, Command, Context.Tick());
			}
		}
		else if (Request.Schema == VisionProviderAckSchema && !Request.bHasSnapshot)
		{
			FProviderWireKey Key;
			if (DecodeVisionProviderAck(Request.Payload, Key) == ERuntimeStatus::Ready)
			{
				Reply.Disposition = D.AdmitAck({Source.Id, Source.Generation, Source.Connection}, Key, Context.Tick());
			}
		}
		else if (Request.Schema == VisionSolidResultSchema || Request.Schema == VisionMediaResultSchema)
		{
			const bool Shape =
				Request.bHasSnapshot ? Request.Payload.empty() && Request.SnapshotSchema == Request.Schema : Request.SnapshotBytes.empty();
			const auto Bytes = Request.bHasSnapshot ? Request.SnapshotBytes : Request.Payload;
			FVisionProviderResultView Packet;
			if (Shape && Bytes.size() <= D.Config.ProviderResultBytes &&
				DecodeVisionProviderResult(Bytes, {{}, {}, D.SolidResults, D.MediaResults}, Packet) == ERuntimeStatus::Ready &&
				Packet.Schema == Request.Schema)
			{
				Reply.Disposition =
					D.AdmitResult({Source.Id, Source.Generation, Source.Connection}, Packet, Context.Tick(), Reply.ProviderStatus);
			}
		}
		else
		{
			const auto Status =
				Context.CompleteRequest(Request.Key, VisionReplySchema, {}, {}, AITransport::ERequestOutcome::HandlerFailed);
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
			continue;
		}
		const auto Status = Complete(Request, Reply);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	const auto Advanced = D.Ledger.Tick(Context.Tick());
	if (Advanced != EProviderStatus::Ready)
	{
		return ERuntimeStatus::InvalidTransition;
	}
	if (D.bFreshFrame)
	{
		const auto& Frame = D.Banks[D.ActiveBank].Frame;
		if (D.Composer)
		{
			D.Composer->SetAdmission({Context.Tick(), Now, Frame.SceneRevision});
		}
		D.LastStatus = D.Core.Update({Context.Tick(), Now, Frame.Observers, Frame.Targets, nullptr}, D.CurrentPort());
	}
	else
	{
		D.LastStatus = D.Core.AdvanceWithoutFrame(Context.Tick(), Now, D.CurrentPort());
		if (D.Owner.Id && (D.SelectedSolid >= D.Links.size() || !D.Links[D.SelectedSolid].bActive ||
						   (D.Banks[D.ActiveBank].Frame.Mode == EVisionBackendMode::SolidAndMedia &&
							D.Banks[D.ActiveBank].Frame.MediaBackend == EVisionMediaBackend::External &&
							(D.SelectedMedia >= D.Links.size() || !D.Links[D.SelectedMedia].bActive))))
		{
			D.LastStatus = Vision::EVisionStatus::AdapterUnavailable;
		}
	}
	if (D.bDispatchMismatch)
	{
		return ERuntimeStatus::InvalidReplay;
	}
	for (const auto& Request : Context.Requests())
	{
		if (Request.Schema != VisionCommandSchema || Request.ReplyCapacity < VisionReplyBytes || Request.bHasSnapshot)
		{
			continue;
		}
		FVisionCommandView Command;
		if (DecodeVisionCommand(Request.Payload, {}, {}, Command) != ERuntimeStatus::Ready || Command.Kind != EVisionCommand::ReadCounters)
		{
			continue;
		}
		const auto Reply = D.Command({Request.Key.Source, Request.Key.Generation, Request.Key.Connection}, Command, Context.Tick());
		const auto Status = Complete(Request, Reply);
		if (Status != ERuntimeStatus::Ready)
		{
			return Status;
		}
	}
	return D.Publish(Context);
}
void FRuntimeVisionState::CloseSource(FAgentSourceKey Source, std::uint64_t Tick) noexcept
{
	if (!Data)
	{
		return;
	}
	auto& D = *Data;
	D.LastTick = Tick;
	if (D.Owner == Source)
	{
		if (D.DrainAndReset(Tick) != ERuntimeStatus::Ready)
		{
			D.bDispatchMismatch = true;
		}
		D.Owner = {};
		D.DomainIncarnation = 0;
		D.Banks[D.ActiveBank].Frame = {};
		D.SelectedSolid = VisionNoSlot;
		D.SelectedMedia = VisionNoSlot;
		D.SelectedScene = VisionNoSlot;
		D.SampleTick = 0;
		D.bFreshFrame = false;
	}
	for (std::uint32_t I = 0; I < D.ProviderCount; ++I)
	{
		const auto Peer = D.Links[I].Descriptor.Peer;
		if (FAgentSourceKey{Peer.Source, Peer.Generation, Peer.Connection} == Source)
		{
			static_cast<void>(D.Activate(I, false, false, Tick));
			D.Links[I].bClosed = true;
		}
	}
	D.bPristine = false;
}
ERuntimeStatus FRuntimeVisionState::Shutdown(std::uint64_t Tick) noexcept
{
	if (!Data)
	{
		return ERuntimeStatus::Ready;
	}
	auto& D = *Data;
	if (D.bClosed)
	{
		return DispatchReplayComplete() ? ERuntimeStatus::Ready : ERuntimeStatus::InvalidReplay;
	}
	D.LastTick = Tick;
	const auto Drained = D.DrainAndReset(Tick);
	D.Ledger.Stop();
	for (std::uint32_t I = 0; I < D.Credits.size(); ++I)
	{
		auto& Credit = D.Credits[I];
		if (Credit.bTicket)
		{
			FProviderResult Result;
			static_cast<void>(D.Ledger.Poll(Credit.Ticket, D.ResultBytes, Result));
		}
		Credit = {};
	}
	D.bClosed = true;
	if (!DispatchReplayComplete())
	{
		return ERuntimeStatus::InvalidReplay;
	}
	return Drained;
}
} // namespace Nexus::AIRuntime
