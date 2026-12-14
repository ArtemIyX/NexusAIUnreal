#include "AITransport/OwnedMessageLane.h"

#include <algorithm>
#include <limits>

namespace Nexus::AITransport
{
struct FOwnedMessageLaneState
{
	TSpscChannel<FEnvelope, MaxOwnedMessageBytes> Channel;
	FOwnedMessageLaneDescription Description;
};

namespace
{
std::atomic_uint64_t NextLaneId{1};

std::uint64_t AcquireLaneId() noexcept
{
	std::uint64_t Candidate = NextLaneId.load(std::memory_order_relaxed);
	while (Candidate != (std::numeric_limits<std::uint64_t>::max)())
	{
		if (NextLaneId.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}

bool Valid(FEndpointHandle Endpoint) noexcept
{
	return Endpoint.Registry != 0 && Endpoint.Id != 0 && Endpoint.Generation != 0;
}

FChannelConfig ChannelConfig(const FOwnedMessageLaneConfig& Config) noexcept
{
	const auto Budget = static_cast<std::size_t>((std::min)(Config.MaxReservedBytes,
		static_cast<std::uint64_t>((std::numeric_limits<std::ptrdiff_t>::max)())));
	return {Config.QueueSlots, Config.MaxPayloadBytes, Budget - RuntimeSupport::SharedAllocationSize<FOwnedMessageLaneState>()};
}
}

FOwnedMessageLane::~FOwnedMessageLane() noexcept
{
	Close();
}

ETransportStatus FOwnedMessageLane::Measure(const FOwnedMessageLaneConfig& Config, FChannelCapacity& Out) noexcept
{
	constexpr auto StateBytes = RuntimeSupport::SharedAllocationSize<FOwnedMessageLaneState>();
	const auto Budget = (std::min)(Config.MaxReservedBytes,
		static_cast<std::uint64_t>((std::numeric_limits<std::ptrdiff_t>::max)()));
	if (Budget < StateBytes)
	{
		return ETransportStatus::CapacityExceeded;
	}
	FChannelCapacity Channel;
	const auto Status = TSpscChannel<FEnvelope, MaxOwnedMessageBytes>::Measure(ChannelConfig(Config), Channel);
	if (Status != ETransportStatus::Success)
	{
		return Status;
	}
	Out = {StateBytes + Channel.ReservedBytes, Channel.AllocationCount + 1};
	return ETransportStatus::Success;
}

ETransportStatus FOwnedMessageLane::Prepare(const FOwnedMessageLaneConfig& Config, FEndpointHandle Source, FEndpointHandle Destination) noexcept
{
	if (State && !State.IsUnique())
	{
		return ETransportStatus::Busy;
	}
	if (!Valid(Source) || !Valid(Destination) || Source == Destination)
	{
		return ETransportStatus::InvalidConfiguration;
	}
	FChannelCapacity Capacity;
	const auto Measured = Measure(Config, Capacity);
	if (Measured != ETransportStatus::Success)
	{
		return Measured;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FOwnedMessageLaneState>();
	if (!Candidate)
	{
		return ETransportStatus::AllocationFailure;
	}
	const auto Prepared = Candidate->Channel.Prepare(ChannelConfig(Config));
	if (Prepared != ETransportStatus::Success)
	{
		return Prepared;
	}
	const auto Identity = AcquireLaneId();
	if (Identity == 0)
	{
		return ETransportStatus::IdentityExhausted;
	}
	Candidate->Description.Source = Source;
	Candidate->Description.Destination = Destination;
	Candidate->Description.QueueSlots = Config.QueueSlots;
	Candidate->Description.MaxPayloadBytes = Config.MaxPayloadBytes;
	Candidate->Description.RetainedStorageBytes = Capacity.ReservedBytes;
	Candidate->Description.LaneId.Value = Identity;
	State.swap(Candidate);
	bRolesOpened = false;
	return ETransportStatus::Success;
}

ETransportStatus FOwnedMessageLane::OpenRoles(FOwnedMessageProducer& OutProducer, FOwnedMessageConsumer& OutConsumer) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (bRolesOpened)
	{
		return ETransportStatus::RolesAlreadyOpened;
	}
	if (OutProducer.State || OutConsumer.State)
	{
		return ETransportStatus::InvalidConfiguration;
	}
	FChannelCutoff Cutoff;
	const auto Status = State->Channel.CaptureCutoff(Cutoff);
	if (Status != ETransportStatus::Success)
	{
		return Status;
	}
	if (Cutoff.IsClosed())
	{
		return ETransportStatus::Closed;
	}
	OutProducer.State = State;
	OutProducer.bHasPublished = false;
	OutConsumer.State = State;
	bRolesOpened = true;
	return ETransportStatus::Success;
}

ETransportStatus FOwnedMessageLane::Describe(FOwnedMessageLaneDescription& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	Out = State->Description;
	return ETransportStatus::Success;
}

std::size_t FOwnedMessageLane::GetRetainedStorageBytes() const noexcept
{
	return State ? State->Description.RetainedStorageBytes : 0;
}

void FOwnedMessageLane::Close() noexcept
{
	if (State)
	{
		State->Channel.Close();
	}
}

ETransportStatus FOwnedMessageProducer::TrySend(std::uint32_t Schema, std::span<const std::byte> Payload) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (Schema == 0 || Payload.size() > State->Description.MaxPayloadBytes)
	{
		return ETransportStatus::InvalidPayload;
	}
	FOwnedMessage Message;
	Message.Header = {State->Description.Source, State->Description.Destination, Schema};
	Message.PayloadBytes = static_cast<std::uint32_t>(Payload.size());
	std::copy(Payload.begin(), Payload.end(), Message.Payload.begin());
	const auto Status = State->Channel.TryPush(Message);
	if (Status == ETransportStatus::Success)
	{
		bHasPublished = true;
	}
	return Status;
}

bool FOwnedMessageProducer::IsClosed() const noexcept
{
	if (!State)
	{
		return true;
	}
	FChannelCutoff Cutoff;
	return State->Channel.CaptureCutoff(Cutoff) != ETransportStatus::Success || Cutoff.IsClosed();
}

ETransportStatus FOwnedMessageProducer::Describe(FOwnedMessageLaneDescription& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	Out = State->Description;
	return ETransportStatus::Success;
}

std::size_t FOwnedMessageProducer::GetRetainedStorageBytes() const noexcept
{
	return State ? State->Description.RetainedStorageBytes : 0;
}

ETransportStatus FOwnedMessageConsumer::TryReceive(FOwnedMessage& Out) noexcept
{
	return State ? State->Channel.TryPop(Out) : ETransportStatus::NotPrepared;
}

ETransportStatus FOwnedMessageConsumer::Describe(FOwnedMessageLaneDescription& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	Out = State->Description;
	return ETransportStatus::Success;
}

std::size_t FOwnedMessageConsumer::GetRetainedStorageBytes() const noexcept
{
	return State ? State->Description.RetainedStorageBytes : 0;
}
}
