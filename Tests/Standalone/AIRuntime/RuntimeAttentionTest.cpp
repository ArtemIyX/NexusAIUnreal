#include "RuntimeCognitionTestSupport.h"
#include <string_view>
namespace Nexus::AIRuntime::Tests
{
bool CognitionLifecycle()
{
	FCognitionFixture F;
	F.B.bEnabled = false;
	COG_REQUIRE(F.Prepare());
	COG_REQUIRE(F.State.SetSeeds({UINT64_C(0x100000008), 1, 1}) == ERuntimeStatus::Ready);
	F.Time(1, 14285);
	const auto R = F.Register();
	COG_REQUIRE(R.Disposition == ECognitionDisposition::Ready && R.Audience.Incarnation > UINT32_MAX);
	COG_REQUIRE(F.Slot(R.Audience).KernelGeneration == 2);
	const auto Before = F.State.GetSeeds();
	COG_REQUIRE(F.Register(CognitionOwner, 2).Disposition == ECognitionDisposition::Capacity && F.State.GetSeeds() == Before);
	const auto Other = F.Register(CognitionOther);
	COG_REQUIRE(Other.Disposition == ECognitionDisposition::Ready && Other.Audience != R.Audience);
	FRuntimeAttentionCommand C;
	C.Kind = ERuntimeAttentionCommand::RemoveAudience;
	C.Audience = R.Audience;
	COG_REQUIRE(F.State.Data->Command(CognitionOther, C).Disposition == ECognitionDisposition::Forbidden);
	F.State.CloseSource(CognitionOwner, 2);
	COG_REQUIRE(F.State.Data->Find(R.Audience) == UINT32_MAX && F.State.Data->Find(Other.Audience) != UINT32_MAX);
	const FAgentSourceKey Reconnected{10, 1, 2};
	const auto New = F.Register(Reconnected);
	COG_REQUIRE(New.Disposition == ECognitionDisposition::Ready && New.Audience.Incarnation > R.Audience.Incarnation &&
				F.Slot(New.Audience).KernelGeneration == 3);
	COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::StaleAudience);
	auto& S = F.Slot(New.Audience);
	S.KernelGeneration = UINT32_MAX;
	C.Audience = New.Audience;
	COG_REQUIRE(F.State.Data->Command(Reconnected, C).Disposition == ECognitionDisposition::Ready);
	const auto Exhausted = F.State.GetSeeds();
	COG_REQUIRE(F.Register(Reconnected).Disposition == ECognitionDisposition::IdentityExhausted && F.State.GetSeeds() == Exhausted);
	FCognitionFixture Limit;
	Limit.B.bEnabled = false;
	COG_REQUIRE(Limit.Prepare());
	COG_REQUIRE(Limit.State.SetSeeds({UINT64_MAX - 1, UINT64_MAX - 1, 1}) == ERuntimeStatus::Ready);
	Limit.Time(1, 14285);
	const auto Last = Limit.Register();
	COG_REQUIRE(Last.Disposition == ECognitionDisposition::Ready && Last.Audience.Incarnation == UINT64_MAX - 1);
	Limit.Time(2, 28571);
	auto Heard = Limit.Heard(Last.Audience);
	Limit.Capture(Heard);
	COG_REQUIRE(Limit.State.GetSeeds().NextCue == UINT64_MAX);
	++Heard.Ordinal;
	++Heard.Sound.Sequence;
	Limit.Capture(Heard);
	COG_REQUIRE(Limit.State.GetSeeds().NextCue == UINT64_MAX);
	C.Audience = Last.Audience;
	COG_REQUIRE(Limit.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready);
	COG_REQUIRE(Limit.Register().Disposition == ECognitionDisposition::IdentityExhausted &&
				Limit.State.Shutdown(2) == ERuntimeStatus::Ready);
	FCognitionFixture Reuse;
	Reuse.B.bEnabled = false;
	COG_REQUIRE(Reuse.Prepare());
	Reuse.Time(1, 14285);
	const auto Old = Reuse.Register();
	COG_REQUIRE(Old.Disposition == ECognitionDisposition::Ready);
	C.Kind = ERuntimeAttentionCommand::RemoveAudience;
	C.Audience = Old.Audience;
	COG_REQUIRE(Reuse.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready);
	C.Kind = ERuntimeAttentionCommand::CancelSound;
	C.Sound = Reuse.Heard(Old.Audience).Sound;
	COG_REQUIRE(Reuse.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::StaleAudience);
	const auto Current = Reuse.Register();
	COG_REQUIRE(Current.Disposition == ECognitionDisposition::Ready && Current.Audience.Id == Old.Audience.Id &&
				Current.Audience.Incarnation != Old.Audience.Incarnation);
	Reuse.Time(2, 28571);
	Reuse.Capture(Reuse.Heard(Current.Audience));
	const auto LiveCue = Reuse.Slot(Current.Audience).Cues[0].Value;
	const auto ReuseSeeds = Reuse.State.GetSeeds();
	COG_REQUIRE(Reuse.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::StaleAudience);
	COG_REQUIRE(Reuse.State.GetSeeds() == ReuseSeeds && Reuse.State.Data->Find(Current.Audience) != UINT32_MAX &&
				Reuse.Slot(Current.Audience).Cues[0].Value.Key == LiveCue.Key &&
				Reuse.Slot(Current.Audience).Cues[0].Value.Sound == LiveCue.Sound &&
				Reuse.Slot(Current.Audience).Cues[0].Value.Disposition == LiveCue.Disposition &&
				!Reuse.Slot(Current.Audience).Cues[0].Value.bCommitted);
	C.Audience = Current.Audience;
	++C.Sound.Sequence;
	COG_REQUIRE(Reuse.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::NotFound);
	--C.Sound.Sequence;
	C.Audience = {};
	COG_REQUIRE(Reuse.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Cancelled &&
				Reuse.Slot(Current.Audience).Cues[0].Value.Disposition == ECognitionDisposition::Cancelled);
	return true;
}
bool CognitionDelay()
{
	FCognitionFixture F;
	F.B.bEnabled = false;
	COG_REQUIRE(F.Prepare());
	F.Time(1, 14285);
	const auto R = F.Register();
	COG_REQUIRE(R.Disposition == ECognitionDisposition::Ready);
	F.Time(2, 28571);
	auto H = F.Heard(R.Audience);
	F.Capture(H);
	const auto Seeds = F.State.GetSeeds();
	F.Capture(H);
	COG_REQUIRE(F.State.GetSeeds() == Seeds && F.Slot(R.Audience).Cues[0].Value.ReceptionUs == 20000);
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	F.Time(3, 80000);
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	auto& Q = F.Slot(R.Audience).Cues[0];
	COG_REQUIRE(Q.Value.bHasReflex && !Q.Value.bHasCognitive);
	FRuntimeAttentionCommand C;
	C.Kind = ERuntimeAttentionCommand::CancelCue;
	C.Cue = Q.Value.Key;
	COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Cancelled);
	F.Time(4, 200000);
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready && !Q.Value.bHasCognitive && Q.Value.bHasReflex);
	H.Ordinal = 2;
	H.Sound.Sequence = 2;
	H.Propagation.ArrivalUs = 200000;
	H.ReceptionSampleUs = 200000;
	F.Capture(H);
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	F.Time(5, 400000);
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	auto& Delivered = F.Slot(R.Audience).Cues[1];
	COG_REQUIRE(Delivered.Value.bCommitted && Delivered.Value.bHasCognitive &&
				Delivered.Value.Cognitive.Disposition == ECognitionDisposition::Ready);
	COG_REQUIRE(F.State.Data->CognitiveCount == 1 && F.State.Data->CognitiveOutput[0].Disposition == ECognitionDisposition::Ready);
	std::array<std::byte, 512> Bytes{};
	std::array<FRuntimeAttentionCognitive, 1> Rows{};
	FRuntimeAttentionFrame Frame{F.State.Data->LastTick, {}, {}, {}, std::span{F.State.Data->CognitiveOutput}.first(1)}, Decoded;
	std::size_t Written = 0;
	COG_REQUIRE(EncodeAttentionFrame(Frame, Bytes, Written) == ERuntimeStatus::Ready);
	COG_REQUIRE(DecodeAttentionFrame(std::span{Bytes}.first(Written), {{}, {}, Rows}, Decoded) == ERuntimeStatus::Ready &&
				Decoded.Cognitive[0].Disposition == ECognitionDisposition::Ready);
	C.Cue = Delivered.Value.Key;
	COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::AlreadyDelivered);
	return true;
}
bool CognitionPressure()
{
	FCognitionFixture F;
	F.B.bEnabled = false;
	COG_REQUIRE(F.Prepare());
	F.Time(1, 14285);
	const auto R = F.Register();
	const auto O = F.Register(CognitionOther);
	F.Time(2, 28571);
	for (std::uint64_t I = 1; I <= 4; ++I)
	{
		auto H = F.Heard(R.Audience, I);
		F.Capture(H);
	}
	const auto Seeds = F.State.GetSeeds();
	auto H = F.Heard(R.Audience, 5);
	F.Capture(H);
	COG_REQUIRE(F.State.GetSeeds() == Seeds && F.State.Data->Counters.Capacity == 1);
	H.Listener = {CognitionOther, 7, 9};
	F.Capture(H);
	COG_REQUIRE(F.State.GetSeeds().NextCue == Seeds.NextCue + 1 && F.Slot(O.Audience).Cues[0].bUsed);
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	F.State.CloseSource(CognitionEmitter, 3);
	for (const auto& P : F.State.Data->Audiences)
	{
		for (const auto& Q : P->Cues)
		{
			if (Q.bUsed)
			{
				COG_REQUIRE(Q.Value.Disposition == ECognitionDisposition::Cancelled);
			}
		}
	}
	COG_REQUIRE(F.State.Shutdown(3) == ERuntimeStatus::Ready);
	return true;
}
bool CognitionAttentionHot()
{
	bool Good = false;
	std::size_t Attempts = 99, NewCalls = 99;
	std::thread Owner(
		[&]
		{
			FCognitionFixture F;
			F.B.bEnabled = false;
			auto Profile = *F.A.Profile.ReadProfile();
			Profile.ReflexLatency = {0, 0};
			Profile.CognitiveLatency = {0, 0};
			if (Attention::FAttention::PrepareProfile(Profile, F.A.Profile) != Attention::EAttentionStatus::Ok)
			{
				return;
			}
			if (!F.Prepare())
			{
				return;
			}
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Cal = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				auto* P = RuntimeSupport::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !P && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Cal + 1;
				RuntimeSupport::FFallibleAllocation::Free(P, alignof(std::max_align_t));
			}
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				AITransport::Tests::AllocationProbe::Begin();
				for (std::uint64_t I = 1; I <= 100 && Good; ++I)
				{
					F.Time(I, I * 1000000);
					const auto R = F.Register();
					Good &= R.Disposition == ECognitionDisposition::Ready;
					if (!Good)
					{
						break;
					}
					auto H = F.Heard(R.Audience, I, I * 1000000 - 2, I * 1000000 - 1);
					F.Capture(H);
					Good &= F.State.Data->AttentionStep() == ERuntimeStatus::Ready && F.Slot(R.Audience).Cues[0].Value.bCommitted;
					FRuntimeAttentionCommand C;
					C.Kind = ERuntimeAttentionCommand::RemoveAudience;
					C.Audience = R.Audience;
					Good &= F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready;
				}
				Good &= F.State.Shutdown(100) == ERuntimeStatus::Ready;
				NewCalls = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	COG_REQUIRE(Good && Attempts == 0 && NewCalls == 0);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
int main(int N, char** V)
{
	using namespace Nexus::AIRuntime::Tests;
	if (N != 2)
	{
		return 2;
	}
	const std::string_view C = V[1];
	return (C == "lifecycle"  ? CognitionLifecycle()
			: C == "delay"	  ? CognitionDelay()
			: C == "pressure" ? CognitionPressure()
			: C == "hot"	  ? CognitionAttentionHot()
							  : false)
			   ? 0
			   : 1;
}
