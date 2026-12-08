#include "StimulusBus/Data/Structs/AmbientReplacement.h"
#include "StimulusBus/Data/Structs/StimulusBurstCategory.h"
#include "StimulusBus/Data/Structs/StimulusBurstConfig.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"
#include "StimulusBus/Data/Structs/StimulusInput.h"
#include "StimulusBus/Producer/StimulusBurstCoalescer.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"

#include <array>
#include <cstdio>
#include <limits>

namespace Nexus::StimulusBus::Tests
{
class FAmbientReceiver
{
public:
	void Apply(const FAmbientMessage& Message) noexcept;
	[[nodiscard]] bool IsActive(const std::uint32_t Generation) const noexcept
	{
		return bIsActive && Generation == CurrentGeneration;
	}
	[[nodiscard]] bool IsInactive() const noexcept { return !bIsActive; }

private:
	std::uint32_t CurrentGeneration = 0;
	bool bIsActive = false;
};

void FAmbientReceiver::Apply(const FAmbientMessage& Message) noexcept
{
	const std::uint32_t Generation = Message.Key.Source.Generation;
	if (Message.Operation == EAmbientOperation::Start && Generation >= CurrentGeneration)
	{
		CurrentGeneration = Generation;
		bIsActive = true;
	}
	if (Message.Operation == EAmbientOperation::Stop && Generation == CurrentGeneration)
	{
		bIsActive = false;
	}
}

class FStimulusBusLifecycleTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EStimulusStatus;
	static constexpr std::array<FStimulusCategory, 2> Categories{
		{{1, EStimulusKind::Sound}, {2, EStimulusKind::Sound}}};
	static constexpr FStimulusTime WindowUs = 200'000;
	static constexpr FStimulusBurstCategory BurstCategory{1, WindowUs};

	[[nodiscard]] static FAmbientMessage MakeControl(
		EAmbientOperation Operation, FStimulusTime Time, std::uint32_t Generation, FStimulusSequence Sequence);
	[[nodiscard]] static bool CheckAmbientRetry();
	[[nodiscard]] static bool CheckAmbientFailure();
	[[nodiscard]] static bool ReadAmbient(FStimulusConsumer& Consumer, FAmbientReceiver& Receiver,
		FStimulusLease& Lease, FStimulusCount Count, FStimulusFrameId Frame);
	[[nodiscard]] static FStimulusInput MakeSample(FStimulusTime Time, FStimulusSequence Sequence, float Strength);
	[[nodiscard]] static bool CheckBurstWindow();
	[[nodiscard]] static bool CheckBurstPressure();
};

FAmbientMessage FStimulusBusLifecycleTest::MakeControl(const EAmbientOperation Operation, const FStimulusTime Time,
	const std::uint32_t Generation, const FStimulusSequence Sequence)
{
	return {{Time, {9, Generation}, 1, Sequence, 1}, Operation, {}, 0.0F, 0.0F, 0};
}

bool FStimulusBusLifecycleTest::ReadAmbient(FStimulusConsumer& Consumer, FAmbientReceiver& Receiver,
	FStimulusLease& Lease, const FStimulusCount Count, const FStimulusFrameId Frame)
{
	if (Consumer.TryAcquireNext(Lease) != EStatus::Ok || Lease.GetFrame()->Id != Frame
		|| Lease.GetAmbient().size() != Count || !Lease.GetEvents().empty())
	{
		return false;
	}
	for (const FAmbientMessage& Message : Lease.GetAmbient())
	{
		Receiver.Apply(Message);
	}
	return true;
}

bool FStimulusBusLifecycleTest::CheckAmbientRetry()
{
	constexpr std::uint32_t First = 1;
	constexpr std::uint32_t Second = 2;
	FStimulusBus Bus;
	FStimulusBusConfig Config;
	Config.RingSlots = 2;
	Config.OutputEvents = 0;
	Config.AmbientOperations = 2;
	const FStimulusInput Ordinary = MakeSample(0, 0, 1.0F);
	const FAmbientMessage Start = MakeControl(EAmbientOperation::Start, 0, First, 0);
	if (Bus.Initialize(Config, Categories) != EStatus::Ok || Bus.BeginFrame(0, 0) != EStatus::Ok
		|| Bus.TryEmit(0, Ordinary) != EStatus::Ok || Bus.TryEmitAmbient(Start) != EStatus::Ok
		|| Bus.SealFrame() != EStatus::Ok || Bus.TryPublish() != EStatus::Ok)
	{
		return false;
	}

	FStimulusLease Lease;
	FAmbientReceiver Receiver;
	FStimulusConsumer Consumer = Bus.GetConsumer();
	const FAmbientMessage Repeated = MakeControl(EAmbientOperation::Start, 1, First, 1);
	const FAmbientReplacement Restart{
		MakeControl(EAmbientOperation::Stop, 2, First, 2), MakeControl(EAmbientOperation::Start, 2, Second, 3)};
	if (!ReadAmbient(Consumer, Receiver, Lease, 1, 0) || !Receiver.IsActive(First)
		|| Lease.GetFrame()->Stats.DroppedForEventCap != 1 || Bus.BeginFrame(1, 1) != EStatus::Ok
		|| Bus.TryEmitAmbient(Repeated) != EStatus::Ok || Bus.SealFrame() != EStatus::Ok
		|| Bus.TryPublish() != EStatus::Ok || Bus.BeginFrame(2, 2) != EStatus::Ok
		|| Bus.TryReplaceAmbient(Restart) != EStatus::Ok || Bus.SealFrame() != EStatus::Ok
		|| Bus.TryPublish() != EStatus::RingFull || Bus.DiscardFrame() != EStatus::AmbientReconciliationRequired
		|| Lease.GetAmbient().front() != Start)
	{
		return false;
	}
	Lease.Release();
	if (Bus.TryPublish() != EStatus::Ok || !ReadAmbient(Consumer, Receiver, Lease, 1, 1) || !Receiver.IsActive(First))
	{
		return false;
	}
	Lease.Release();
	if (!ReadAmbient(Consumer, Receiver, Lease, 2, 2) || !Receiver.IsActive(Second))
	{
		return false;
	}
	Lease.Release();

	const FAmbientMessage StaleStop = MakeControl(EAmbientOperation::Stop, 3, First, 4);
	const FAmbientMessage ActiveStop = MakeControl(EAmbientOperation::Stop, 4, Second, 5);
	if (Bus.BeginFrame(3, 3) != EStatus::Ok || Bus.TryEmitAmbient(StaleStop) != EStatus::Ok
		|| Bus.SealFrame() != EStatus::Ok || Bus.TryPublish() != EStatus::Ok
		|| !ReadAmbient(Consumer, Receiver, Lease, 1, 3) || !Receiver.IsActive(Second))
	{
		return false;
	}
	Lease.Release();
	return Bus.BeginFrame(4, 4) == EStatus::Ok && Bus.TryEmitAmbient(ActiveStop) == EStatus::Ok
		&& Bus.SealFrame() == EStatus::Ok && Bus.TryPublish() == EStatus::Ok
		&& ReadAmbient(Consumer, Receiver, Lease, 1, 4) && Receiver.IsInactive();
}

bool FStimulusBusLifecycleTest::CheckAmbientFailure()
{
	FStimulusBus Bus;
	FStimulusBusConfig Config;
	Config.AmbientOperations = 1;
	FAmbientReplacement Pair{
		MakeControl(EAmbientOperation::Stop, 0, 1, 0), MakeControl(EAmbientOperation::Start, 0, 1, 1)};
	if (Bus.Initialize(Config, Categories) != EStatus::Ok || Bus.BeginFrame(0, 0) != EStatus::Ok
		|| Bus.TryReplaceAmbient(Pair) != EStatus::AmbientLimit || Bus.DiscardFrame() != EStatus::Ok)
	{
		return false;
	}
	Pair.Stop.Key.Category = 2;
	if (Bus.BeginFrame(1, 1) != EStatus::Ok || Bus.TryReplaceAmbient(Pair) != EStatus::InvalidInput
		|| Bus.SealFrame() != EStatus::InvalidInput || Bus.TryPublish() != EStatus::WrongState
		|| Bus.DiscardFrame() != EStatus::Ok)
	{
		return false;
	}
	const FAmbientMessage Start = MakeControl(EAmbientOperation::Start, 2, 1, 0);
	return Bus.BeginFrame(2, 2) == EStatus::Ok && Bus.TryEmitAmbient(Start) == EStatus::Ok
		&& Bus.TryEmitAmbient(Start) == EStatus::AmbientLimit && Bus.SealFrame() == EStatus::AmbientLimit
		&& Bus.DiscardFrame() == EStatus::Ok;
}

FStimulusInput FStimulusBusLifecycleTest::MakeSample(
	const FStimulusTime Time, const FStimulusSequence Sequence, const float Strength)
{
	FStimulusInput Input;
	Input.Key = {Time, {9, 1}, 1, Sequence, 1};
	Input.Position.X = static_cast<float>(Sequence);
	Input.Strength = Strength;
	return Input;
}

bool FStimulusBusLifecycleTest::CheckBurstWindow()
{
	FStimulusBurstCoalescer Helper;
	const std::span<const FStimulusBurstCategory> Table(&BurstCategory, 1);
	constexpr FStimulusBurstConfig Config{2, 2, 3};
	if (Helper.Initialize(Config, Table) != EStatus::Ok || Helper.TrySubmit(MakeSample(0, 0, 1.0F)) != EStatus::Ok
		|| Helper.TrySubmit(MakeSample(1, 1, 2.0F)) != EStatus::Ok
		|| Helper.TrySubmit(MakeSample(WindowUs - 1, 2, 2.0F)) != EStatus::Ok
		|| Helper.TryFlush(WindowUs - 1) != EStatus::Ok || !Helper.GetPending().empty()
		|| Helper.TrySubmit(MakeSample(WindowUs, 3, 3.0F)) != EStatus::Ok)
	{
		return false;
	}
	const std::span<const FStimulusInput> Rows = Helper.GetPending();
	if (Rows.size() != 1 || Rows[0].Key.SimTimeUs != 0 || Rows[0].Key.Sequence != 0 || Rows[0].Count != 3
		|| Rows[0].Position.X != 1.0F || Rows[0].Strength != 2.0F || Helper.GetCountSplits() != 0)
	{
		return false;
	}
	return Helper.TrySubmit(MakeSample(WindowUs, 3, 3.0F)) == EStatus::InvalidInput && Helper.TryFinish() == EStatus::Ok
		&& Helper.GetPending().size() == 2 && Helper.GetPending()[1].Count == 1
		&& Helper.ConsumePending(2) == EStatus::Ok
		&& Helper.TrySubmit(MakeSample(WindowUs + 1U, 4, 4.0F)) == EStatus::WrongState;
}

bool FStimulusBusLifecycleTest::CheckBurstPressure()
{
	constexpr FStimulusTime LastTime = (std::numeric_limits<FStimulusTime>::max)();
	constexpr FStimulusBurstConfig Config{1, 1, 1};
	FStimulusBurstCoalescer Helper;
	const std::span<const FStimulusBurstCategory> Table(&BurstCategory, 1);
	FStimulusInput Other = MakeSample(LastTime - 2, 0, 1.0F);
	Other.Key.Emitter = 2;
	if (Helper.Initialize(Config, Table) != EStatus::Ok
		|| Helper.TrySubmit(MakeSample(LastTime - 3, 0, 1.0F)) != EStatus::Ok
		|| Helper.TrySubmit(Other) != EStatus::ActiveGroupsFull
		|| Helper.TrySubmit(MakeSample(LastTime - 2, 1, 1.0F)) != EStatus::Ok || Helper.GetCountSplits() != 1
		|| Helper.TrySubmit(MakeSample(LastTime - 1, 2, 1.0F)) != EStatus::PendingOutputsFull
		|| Helper.GetCountSplits() != 1 || Helper.GetPending().size() != 1 || Helper.GetPending()[0].Key.Sequence != 0
		|| Helper.ConsumePending(1) != EStatus::Ok
		|| Helper.TrySubmit(MakeSample(LastTime - 1, 2, 1.0F)) != EStatus::Ok)
	{
		return false;
	}
	return Helper.TryFlush(LastTime) == EStatus::Ok && Helper.GetPending().size() == 1
		&& Helper.GetPending()[0].Key.Sequence == 1 && Helper.GetCountSplits() == 2
		&& Helper.TryFinish() == EStatus::PendingOutputsFull && Helper.ConsumePending(1) == EStatus::Ok
		&& Helper.TryFinish() == EStatus::Ok && Helper.GetPending().size() == 1
		&& Helper.GetPending()[0].Key.Sequence == 2;
}

bool FStimulusBusLifecycleTest::Run()
{
	const bool bIsAmbientRetry = CheckAmbientRetry();
	const bool bIsAmbientFailure = CheckAmbientFailure();
	const bool bIsWindow = CheckBurstWindow();
	const bool bIsPressure = CheckBurstPressure();
	if (!(bIsAmbientRetry && bIsAmbientFailure && bIsWindow && bIsPressure))
	{
		std::fprintf(stderr, "Stimulus lifecycle ambient retry=%d failure=%d burst window=%d pressure=%d\n",
			bIsAmbientRetry, bIsAmbientFailure, bIsWindow, bIsPressure);
		return false;
	}
	return true;
}
} // namespace Nexus::StimulusBus::Tests

int main()
{
	return Nexus::StimulusBus::Tests::FStimulusBusLifecycleTest::Run() ? 0 : 1;
}
