#include "RuntimeVisionData.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
namespace RuntimeVisionOwnedPorts
{
bool Cancelled(EProviderStatus Status) noexcept
{
	return Status == EProviderStatus::Cancelled || Status == EProviderStatus::Replaced || Status == EProviderStatus::Stopped;
}
Vision::EVisionSubmitStatus SubmitStatus(EProviderStatus Status) noexcept
{
	return Status == EProviderStatus::Full || Status == EProviderStatus::CapacityExceeded ? Vision::EVisionSubmitStatus::Backpressure
																						  : Vision::EVisionSubmitStatus::Unavailable;
}
void Accuracy(Foliage::FTransmittanceResult& Result, EVisionMediaAccuracyPolicy Policy) noexcept
{
	if (Policy == EVisionMediaAccuracyPolicy::ExactOnly && Result.Status == Foliage::ETransmittanceStatus::RegionalFallback)
	{
		Result.Status = Foliage::ETransmittanceStatus::Unavailable;
	}
}
} // namespace RuntimeVisionOwnedPorts
Vision::EVisionSubmitStatus FVisionOwnedSolidPort::Submit(Vision::FVisionSequence Ticket,
														  std::span<const Vision::FVisionRayRequest> Requests) noexcept
{
	if (!Ticket || Requests.empty() || Requests.size() > Data.Config.Profile.Limits.MaxRaysPerFrame)
	{
		return Vision::EVisionSubmitStatus::Unavailable;
	}
	std::uint32_t Free = VisionNoSlot;
	for (std::uint32_t I = 0; I < Data.SolidBatches.size(); ++I)
	{
		if (Data.SolidBatches[I].bUsed && Data.SolidBatches[I].Ticket == Ticket)
		{
			return Vision::EVisionSubmitStatus::Unavailable;
		}
		if (!Data.SolidBatches[I].bUsed && Free == VisionNoSlot)
		{
			Free = I;
		}
	}
	if (Free == VisionNoSlot)
	{
		return Vision::EVisionSubmitStatus::Backpressure;
	}
	const auto Offset = std::size_t(Free) * Data.Config.Profile.Limits.MaxRaysPerFrame;
	std::copy(Requests.begin(), Requests.end(), Data.SolidRequests.begin() + Offset);
	std::uint32_t Credit = VisionNoSlot;
	const auto Status = Data.Dispatch(Data.SelectedSolid, Free, static_cast<std::uint64_t>(EVisionProviderCapability::SolidRays),
									  std::span{Data.SolidRequests}.subspan(Offset, Requests.size()), {}, Credit);
	if (Status != EProviderStatus::Ready)
	{
		return RuntimeVisionOwnedPorts::SubmitStatus(Status);
	}
	Data.SolidBatches[Free] = {Ticket, Credit, Requests.size(), true, false};
	return Vision::EVisionSubmitStatus::Accepted;
}
void FVisionOwnedSolidPort::RequestCancel(Vision::FVisionSequence Ticket) noexcept
{
	for (auto& Batch : Data.SolidBatches)
	{
		if (Batch.bUsed && Batch.Ticket == Ticket && !Batch.bCancelled)
		{
			Batch.bCancelled = true;
			Data.CancelCredit(Batch.Credit, Data.LastTick);
			return;
		}
	}
}
Vision::FVisionPoll FVisionOwnedSolidPort::Poll(Vision::FVisionSequence Ticket, std::span<Vision::FVisionRayResult> Out) noexcept
{
	for (auto& Batch : Data.SolidBatches)
	{
		if (!Batch.bUsed || Batch.Ticket != Ticket)
		{
			continue;
		}
		if (Out.size() < Batch.Count)
		{
			return {};
		}
		if (Batch.bCancelled)
		{
			Batch = {};
			return {Vision::EVisionPollStatus::Cancelled, 0};
		}
		auto& Credit = Data.Credits[Batch.Credit];
		FProviderResult Result;
		const auto Polled = Data.Ledger.Poll(Credit.Ticket, Data.ResultBytes, Result);
		if (Polled == EProviderStatus::Pending)
		{
			return {};
		}
		const auto Count = Batch.Count;
		const auto Index = Batch.Credit;
		const auto Offset = static_cast<std::size_t>(&Batch - Data.SolidBatches.data()) * Data.Config.Profile.Limits.MaxRaysPerFrame;
		if (Polled == EProviderStatus::Ready)
		{
			Credit.bTicket = false;
		}
		if (Polled == EProviderStatus::Ready && RuntimeVisionOwnedPorts::Cancelled(Result.Outcome))
		{
			Batch = {};
			Data.ClearCredit(Index);
			return {Vision::EVisionPollStatus::Cancelled, 0};
		}
		bool Valid = false;
		if (Polled == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Ready)
		{
			FVisionProviderResultView Packet;
			Valid = DecodeVisionProviderResult(std::span{Data.ResultBytes}.first(Result.ResultBytes), {{}, {}, Data.SolidResults, {}},
											   Packet) == ERuntimeStatus::Ready &&
					Packet.Solid.size() == Count;
			if (Valid)
			{
				std::copy(Packet.Solid.begin(), Packet.Solid.end(), Out.begin());
			}
		}
		if (!Valid)
		{
			for (std::size_t I = 0; I < Count; ++I)
			{
				Out[I] = {Data.SolidRequests[Offset + I].Sequence, Vision::EVisionRayOutcome::Failed, 0};
			}
		}
		Batch = {};
		Data.ClearCredit(Index);
		return {Vision::EVisionPollStatus::Complete, Count};
	}
	return {Vision::EVisionPollStatus::Cancelled, 0};
}
Foliage::ETransmittanceSubmitStatus FVisionOwnedMediaPort::Submit(Foliage::FFoliageSequence Ticket,
																  std::span<const Foliage::FTransmittanceQuery> Queries) noexcept
{
	if (!Ticket || Queries.empty() || Queries.size() > Data.Config.Profile.Limits.MaxRaysPerFrame ||
		Data.Config.MediaSupport == EVisionMediaSupport::Disabled)
	{
		return Foliage::ETransmittanceSubmitStatus::Unavailable;
	}
	std::uint32_t Free = VisionNoSlot;
	for (std::uint32_t I = 0; I < Data.MediaBatches.size(); ++I)
	{
		if (Data.MediaBatches[I].bUsed && Data.MediaBatches[I].Ticket == Ticket)
		{
			return Foliage::ETransmittanceSubmitStatus::InvalidInput;
		}
		if (!Data.MediaBatches[I].bUsed && Free == VisionNoSlot)
		{
			Free = I;
		}
	}
	if (Free == VisionNoSlot)
	{
		return Foliage::ETransmittanceSubmitStatus::Capacity;
	}
	const auto Offset = std::size_t(Free) * Data.Config.Profile.Limits.MaxRaysPerFrame;
	std::copy(Queries.begin(), Queries.end(), Data.MediaRequests.begin() + Offset);
	auto Owned = std::span{Data.MediaRequests}.subspan(Offset, Queries.size());
	const bool Local = Data.Banks[Data.ActiveBank].Frame.MediaBackend == EVisionMediaBackend::FoliageGrid;
	std::uint32_t Credit = VisionNoSlot;
	if (Local)
	{
		if (Data.SelectedScene >= Data.LocalScenes.size() || !Data.LocalScenes[Data.SelectedScene].bPublished)
		{
			return Foliage::ETransmittanceSubmitStatus::Unavailable;
		}
		const auto Status = Data.LocalScenes[Data.SelectedScene].Port.Submit(Ticket, Owned);
		if (Status != Foliage::ETransmittanceSubmitStatus::Accepted)
		{
			return Status;
		}
	}
	else
	{
		const auto Status = Data.Dispatch(Data.SelectedMedia, Free,
										  static_cast<std::uint64_t>(EVisionProviderCapability::MediaTransmittance), {}, Owned, Credit);
		if (Status != EProviderStatus::Ready)
		{
			return Status == EProviderStatus::Full || Status == EProviderStatus::CapacityExceeded
					   ? Foliage::ETransmittanceSubmitStatus::Capacity
					   : Foliage::ETransmittanceSubmitStatus::Unavailable;
		}
	}
	Data.MediaBatches[Free] = {Ticket, Credit, Data.SelectedScene, Queries.size(), true, false, Local};
	return Foliage::ETransmittanceSubmitStatus::Accepted;
}
void FVisionOwnedMediaPort::RequestCancel(Foliage::FFoliageSequence Ticket) noexcept
{
	for (std::size_t I = 0; I < Data.MediaBatches.size(); ++I)
	{
		auto& Batch = Data.MediaBatches[I];
		if (!Batch.bUsed || Batch.Ticket != Ticket || Batch.bCancelled)
		{
			continue;
		}
		Batch.bCancelled = true;
		if (Batch.bLocal)
		{
			Data.LocalScenes[Batch.SceneSlot].Port.RequestCancel(Ticket);
		}
		else
		{
			Data.CancelCredit(Batch.Credit, Data.LastTick);
		}
		return;
	}
}
Foliage::FTransmittancePoll FVisionOwnedMediaPort::Poll(Foliage::FFoliageSequence Ticket,
														std::span<Foliage::FTransmittanceResult> Out) noexcept
{
	for (std::size_t I = 0; I < Data.MediaBatches.size(); ++I)
	{
		auto& Batch = Data.MediaBatches[I];
		if (!Batch.bUsed || Batch.Ticket != Ticket)
		{
			continue;
		}
		if (Out.size() < Batch.Count)
		{
			return {};
		}
		if (Batch.bLocal)
		{
			const auto Result = Data.LocalScenes[Batch.SceneSlot].Port.Poll(Ticket, Out);
			if (Result.Status == Foliage::ETransmittancePollStatus::Pending)
			{
				return Result;
			}
			if (Result.Status == Foliage::ETransmittancePollStatus::Complete)
			{
				for (std::size_t R = 0; R < Result.Count; ++R)
				{
					RuntimeVisionOwnedPorts::Accuracy(Out[R], Data.Config.MediaAccuracy);
				}
			}
			Batch = {};
			return Result;
		}
		if (Batch.bCancelled)
		{
			Batch = {};
			return {Foliage::ETransmittancePollStatus::Cancelled, 0};
		}
		auto& Credit = Data.Credits[Batch.Credit];
		FProviderResult Result;
		const auto Polled = Data.Ledger.Poll(Credit.Ticket, Data.ResultBytes, Result);
		if (Polled == EProviderStatus::Pending)
		{
			return {};
		}
		const auto Count = Batch.Count;
		const auto Index = Batch.Credit;
		const auto Offset = I * Data.Config.Profile.Limits.MaxRaysPerFrame;
		if (Polled == EProviderStatus::Ready)
		{
			Credit.bTicket = false;
		}
		if (Polled == EProviderStatus::Ready && RuntimeVisionOwnedPorts::Cancelled(Result.Outcome))
		{
			Batch = {};
			Data.ClearCredit(Index);
			return {Foliage::ETransmittancePollStatus::Cancelled, 0};
		}
		bool Valid = false;
		if (Polled == EProviderStatus::Ready && Result.Outcome == EProviderStatus::Ready)
		{
			FVisionProviderResultView Packet;
			Valid = DecodeVisionProviderResult(std::span{Data.ResultBytes}.first(Result.ResultBytes), {{}, {}, {}, Data.MediaResults},
											   Packet) == ERuntimeStatus::Ready &&
					Packet.Media.size() == Count;
			if (Valid)
			{
				std::copy(Packet.Media.begin(), Packet.Media.end(), Out.begin());
			}
		}
		for (std::size_t R = 0; R < Count; ++R)
		{
			if (!Valid)
			{
				Out[R] = {Data.MediaRequests[Offset + R].Sequence,
						  Data.MediaRequests[Offset + R].Revision,
						  Foliage::ETransmittanceStatus::Unavailable,
						  0,
						  0,
						  {}};
			}
			RuntimeVisionOwnedPorts::Accuracy(Out[R], Data.Config.MediaAccuracy);
		}
		Batch = {};
		Data.ClearCredit(Index);
		return {Foliage::ETransmittancePollStatus::Complete, Count};
	}
	return {Foliage::ETransmittancePollStatus::Cancelled, 0};
}
} // namespace Nexus::AIRuntime
