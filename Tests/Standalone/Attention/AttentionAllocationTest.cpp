#include "AttentionAllocationProbe.h"
#include "AttentionFixture.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"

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

bool FAttentionAllocationTest::Run()
{
	FAttention Attention;
	FAttentionListener Listener;
	if (!FAttentionAllocationProbe::Calibrate()
		|| !FAttentionFixture::Prepare(Attention, Listener, {FAttentionFixture::Binding.Listener, CuesPerTick, 2, 2}))
	{
		return false;
	}
	const std::size_t Prepared = FAttentionAllocationProbe::GetCount();
	for (std::size_t Tick = 0; Tick < Iterations; ++Tick)
	{
		if (!Exercise(Listener, Tick))
		{
			return false;
		}
	}
	return FAttentionFixture::Check(FAttentionAllocationProbe::GetCount() == Prepared,
		"no C++ allocations after listener preparation across scoring, saturation, habituation and both releases");
}
}

int main()
{
	return Nexus::Attention::Tests::FAttentionAllocationTest::Run() ? 0 : 1;
}
