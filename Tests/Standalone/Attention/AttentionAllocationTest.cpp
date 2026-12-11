#include "AttentionAllocationProbe.h"
#include "AttentionFixture.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <array>

namespace Nexus::Attention::Tests
{
class FAttentionAllocationTest
{
public:
	[[nodiscard]] static bool Run();

private:
	static constexpr std::size_t Iterations = 128;
	static constexpr std::size_t CuesPerTick = 8;
	static constexpr FAttentionTimeUs StepUs = 10'000;

	[[nodiscard]] static bool Exercise(FAttentionListener& Listener, std::size_t Tick);
	[[nodiscard]] static bool VerifyProfileRecovery(FAttention& Attention);
	[[nodiscard]] static bool VerifyListenerRecovery();
};

bool FAttentionAllocationTest::Exercise(FAttentionListener& Listener, const std::size_t Tick)
{
	using F = FAttentionFixture;
	const FAttentionTimeUs Now = Tick * StepUs;
	const FAttentionSnapshot Snapshot = F::Snapshot(Now);
	std::array<FAttentionCue, CuesPerTick> Cues{};
	for (std::size_t Index = 0; Index < Cues.size(); ++Index)
	{
		Cues[Index] = F::Cue(Tick * CuesPerTick + Index);
		Cues[Index].ArrivalUs = Now;
		// Maintain both repeated directional input and unhabituated cues to keep exercising saturation.
		if (Index % 2 == 0)
		{
			Cues[Index].Direction.reset();
		}
	}
	std::array<FAttentionDiagnostic, CuesPerTick> Diagnostics{};
	std::array<FAttentionReflex, 2> Reflex{};
	std::array<FAttentionCognitive, 2> Cognitive{};
	const FAttentionResult Submitted = Listener.Submit({Snapshot, Cues, Diagnostics});
	const FAttentionResult Released = Listener.Release({F::Binding, Now, true, true, Reflex, Cognitive});
	return Submitted.Status == EAttentionStatus::Ok && Released.Status == EAttentionStatus::Ok;
}

bool FAttentionAllocationTest::VerifyProfileRecovery(FAttention& Attention)
{
	using F = FAttentionFixture;
	const std::array<FAttentionCategory, 3> Categories = F::Categories();
	FAttentionProfile Next = F::Profile(Categories);
	Next.Revision = Attention.GetRevision() + 1;
	const FAttentionRevision Previous = Attention.GetRevision();
	for (std::size_t FailureAt = 0; FailureAt < Iterations; ++FailureAt)
	{
		const RuntimeSupport::FAllocationFailureScope Fault(FailureAt);
		const EAttentionStatus Status = Attention.Prepare(Next);
		if (Status == EAttentionStatus::Ok)
		{
			return F::Check(FailureAt > 0 && Attention.GetRevision() == Next.Revision,
				"successful profile preparation publishes the new revision");
		}
		if (!F::Check(Status == EAttentionStatus::AllocationFailure && Attention.GetRevision() == Previous,
				"failed profile preparation retains the previous revision"))
		{
			return false;
		}
	}
	return false;
}

bool FAttentionAllocationTest::VerifyListenerRecovery()
{
	using F = FAttentionFixture;
	constexpr std::size_t IndexedCapacity = 64;
	FAttention Attention;
	FAttentionListener Listener;
	if (!F::Prepare(Attention, Listener, {F::Binding.Listener, CuesPerTick, 2, 2}) || !Exercise(Listener, 0)
		|| !VerifyProfileRecovery(Attention))
	{
		return false;
	}
	const std::uint64_t PreviousDigest = Listener.GetStateDigest();
	const std::size_t PreviousBytes = Listener.GetReservedBytes();
	const FAttentionListenerConfig Next{F::Binding.Listener, CuesPerTick, IndexedCapacity, IndexedCapacity};
	for (std::size_t FailureAt = 0; FailureAt < Iterations; ++FailureAt)
	{
		const RuntimeSupport::FAllocationFailureScope Fault(FailureAt);
		const EAttentionStatus Status = Listener.Prepare(Attention, Next).Status;
		if (Status == EAttentionStatus::Ok)
		{
			return F::Check(FailureAt > 0 && Listener.GetReservedBytes() > PreviousBytes,
				"successful listener preparation publishes the new capacity");
		}
		if (!F::Check(Status == EAttentionStatus::AllocationFailure && Listener.GetStateDigest() == PreviousDigest
						  && Listener.GetReservedBytes() == PreviousBytes,
				"failed listener preparation preserves the previous state"))
		{
			return false;
		}
	}
	return false;
}

bool FAttentionAllocationTest::Run()
{
	FAttention Attention;
	FAttentionListener Listener;
	if (!FAttentionAllocationProbe::Calibrate() || !VerifyListenerRecovery()
		|| !FAttentionFixture::Prepare(Attention, Listener, {FAttentionFixture::Binding.Listener, CuesPerTick, 2, 2}))
	{
		return false;
	}
	const std::size_t Prepared = FAttentionAllocationProbe::GetCount();
	const std::size_t PreparedFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	for (std::size_t Tick = 0; Tick < Iterations; ++Tick)
	{
		if (!Exercise(Listener, Tick))
		{
			return false;
		}
	}
	return FAttentionFixture::Check(
		FAttentionAllocationProbe::GetCount() == Prepared
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == PreparedFallible,
		"no C++ allocations after listener preparation across scoring, saturation, habituation and both releases");
}
}

int main()
{
	return Nexus::Attention::Tests::FAttentionAllocationTest::Run() ? 0 : 1;
}
