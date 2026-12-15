#include "AITransport/OwnedMessageLane.h"
#include "Budget.h"

#include <algorithm>
#include <initializer_list>
#include <limits>

namespace Nexus::AITransport
{
using FOwnedMessageQueue = TSpscChannel<FEnvelope, MaxOwnedMessageBytes>;
struct FOwnedMessageLaneState
{
	FOwnedMessageQueue Channel;
	FOwnedMessageLaneDescription Description;
	bool IsClosed() const noexcept
	{
		FChannelCutoff Cutoff;
		return Channel.CaptureCutoff(Cutoff) != Status::Success || Cutoff.IsClosed();
	}
};

static Status DescribeLane(const LaneRef& Lane, FOwnedMessageLaneDescription& Out) noexcept
{
	if (!Lane)
	{
		return Status::NotPrepared;
	}
	Out = Lane->Description;
	return Status::Success;
}

static Size RetainedLaneBytes(const LaneRef& Lane) noexcept
{
	return Lane ? Lane->Description.RetainedStorageBytes : 0;
}

static Status PlanLane(
	const FOwnedMessageLaneConfig& Config, FChannelCapacity& Out, FChannelConfig& QueueConfig) noexcept
{
	constexpr Size StateBytes = RuntimeSupport::SharedAllocationSize<FOwnedMessageLaneState>();
	const auto Budget = (std::min)(Config.MaxReservedBytes, U64(PTRDIFF_MAX));
	if (Budget < StateBytes)
	{
		return Status::CapacityExceeded;
	}
	QueueConfig = {Config.QueueSlots, Config.MaxPayloadBytes, Size(Budget - StateBytes)};
	const auto Result = FOwnedMessageQueue::Measure(QueueConfig, Out);
	if (Result == Status::Success)
	{
		++Out.AllocationCount;
		Out.ReservedBytes += StateBytes;
	}
	return Result;
}

Status FOwnedMessageLane::Measure(const FOwnedMessageLaneConfig& Config, FChannelCapacity& Out) noexcept
{
	FChannelConfig QueueConfig;
	return PlanLane(Config, Out, QueueConfig);
}
Status FOwnedMessageLane::Prepare(
	const FOwnedMessageLaneConfig& Config, FEndpointHandle Source, FEndpointHandle Destination) noexcept
{
	if (State && !State.IsUnique())
	{
		return Status::Busy;
	}
	if (Source == Destination)
	{
		return Status::InvalidConfiguration;
	}
	for (const FEndpointHandle Endpoint : {Source, Destination})
	{
		if (!Endpoint.Id || !Endpoint.Generation || !Endpoint.Registry)
		{
			return Status::InvalidConfiguration;
		}
	}
	FChannelConfig QueueConfig;
	FChannelCapacity Capacity;
	auto Result = PlanLane(Config, Capacity, QueueConfig);
	if (Result != Status::Success)
	{
		return Result;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FOwnedMessageLaneState>();
	if (!Candidate)
	{
		return Status::AllocationFailure;
	}
	Result = Candidate->Channel.Prepare(QueueConfig);
	if (Result != Status::Success)
	{
		return Result;
	}
	static std::atomic_uint64_t NextLaneId{1};
	FOwnedMessageLaneId LaneId;
	LaneId.Value = Detail::Issue(NextLaneId);
	if (!LaneId.IsValid())
	{
		return Status::IdentityExhausted;
	}
	Candidate->Description = {
		Source, Destination, Config.QueueSlots, Config.MaxPayloadBytes, Capacity.ReservedBytes, LaneId};
	bRolesOpened = false;
	State.swap(Candidate);
	return Result;
}
Status FOwnedMessageLane::OpenRoles(FOwnedMessageProducer& OutProducer, FOwnedMessageConsumer& OutConsumer) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	if (bRolesOpened)
	{
		return Status::RolesAlreadyOpened;
	}
	if (OutConsumer.State || OutProducer.State)
	{
		return Status::InvalidConfiguration;
	}
	if (State->IsClosed())
	{
		return Status::Closed;
	}
	bRolesOpened = true;
	OutProducer.bHasPublished = false;
	OutProducer.State = State;
	OutConsumer.State = State;
	return Status::Success;
}
FOwnedMessageLane::~FOwnedMessageLane() noexcept
{
	Close();
}
void FOwnedMessageLane::Close() noexcept
{
	if (State)
	{
		State->Channel.Close();
	}
}
bool FOwnedMessageProducer::IsClosed() const noexcept
{
	return !State || State->IsClosed();
}
Status FOwnedMessageProducer::TrySend(U32 Schema, ByteView Payload) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	const auto& Description = State->Description;
	if (!Schema || Payload.size() > Description.MaxPayloadBytes)
	{
		return Status::InvalidPayload;
	}
	FOwnedMessage Message;
	Message.Header = {Description.Source, Description.Destination, Schema};
	Detail::Fill(Message, Payload);
	const auto Result = State->Channel.TryPush(Message);
	if (Result == Status::Success)
	{
		bHasPublished = true;
	}
	return Result;
}
Status FOwnedMessageConsumer::TryReceive(FOwnedMessage& Out) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	return State->Channel.TryPop(Out);
}
Status FOwnedMessageConsumer::Describe(FOwnedMessageLaneDescription& Out) const noexcept
{
	return DescribeLane(State, Out);
}
Size FOwnedMessageConsumer::GetRetainedStorageBytes() const noexcept
{
	return RetainedLaneBytes(State);
}
Status FOwnedMessageProducer::Describe(FOwnedMessageLaneDescription& Out) const noexcept
{
	return DescribeLane(State, Out);
}
Size FOwnedMessageProducer::GetRetainedStorageBytes() const noexcept
{
	return RetainedLaneBytes(State);
}
Status FOwnedMessageLane::Describe(FOwnedMessageLaneDescription& Out) const noexcept
{
	return DescribeLane(State, Out);
}
Size FOwnedMessageLane::GetRetainedStorageBytes() const noexcept
{
	return RetainedLaneBytes(State);
}
}
