#include "AttentionFixture.h"
#include "Attention/Data/Structs/AttentionResult.h"
#include "Attention/Data/Structs/AttentionSubmitRequest.h"
#include "Attention/Data/Structs/AttentionReleaseRequest.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <cstdio>
#include <limits>
#include <thread>

namespace Nexus::Attention::Tests
{
#define REQUIRE(...)                                                                                                                       \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
bool Measurement()
{
	auto Categories = FAttentionFixture::Categories();
	auto Profile = FAttentionFixture::Profile(Categories);
	FAttentionListenerConfig Config{FAttentionFixture::Binding.Listener, 64, 64, 64};
	std::size_t ProfileBytes = 0, ListenerBytes = 0;
	REQUIRE(FAttention::MeasurePreparation(Profile, ProfileBytes) == EAttentionStatus::Ok);
	REQUIRE(FAttentionListener::MeasurePreparation(Profile, Config, ListenerBytes) == EAttentionStatus::Ok);
	FAttention Attention;
	FAttentionListener Listener;
	auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Attention.Prepare(Profile) == EAttentionStatus::Ok);
	const auto ProfileAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(ProfileAttempts == 2 && Attention.GetPreparedStorageBytes() == ProfileBytes);
	Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Listener.Prepare(Attention, Config).Status == EAttentionStatus::Ok);
	const auto ListenerAttempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	REQUIRE(ListenerAttempts == 9 && Listener.GetReservedBytes() == ListenerBytes);
	const auto Digest = Listener.GetStateDigest();
	auto NewProfile = Profile;
	NewProfile.Revision = 2;
	for (std::size_t Index = 0; Index < ProfileAttempts; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Attention.Prepare(NewProfile) == EAttentionStatus::AllocationFailure && Attention.GetRevision() == 1);
		REQUIRE(Listener.GetStateDigest() == Digest);
	}
	for (std::size_t Index = 0; Index < ListenerAttempts; ++Index)
	{
		FAttentionListener Candidate;
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Candidate.Prepare(Attention, Config).Status == EAttentionStatus::AllocationFailure);
		REQUIRE(Candidate.GetReservedBytes() == 0 && Listener.GetStateDigest() == Digest);
	}
	REQUIRE(Attention.Prepare(NewProfile) == EAttentionStatus::Ok);
	auto Replacement = Config;
	Replacement.Listener.Generation = 2;
	for (std::size_t Index = 0; Index < ListenerAttempts; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Failure(Index);
		REQUIRE(Listener.Prepare(Attention, Replacement).Status == EAttentionStatus::AllocationFailure &&
				Listener.GetStateDigest() == Digest);
	}
	for (std::size_t Capacity : {0U, 1U, 16U, 63U, 64U})
	{
		FAttentionListenerConfig Variant{Replacement.Listener, 1, Capacity, Capacity};
		FAttentionListener Prepared;
		std::size_t Measured = 0;
		REQUIRE(FAttentionListener::MeasurePreparation(NewProfile, Variant, Measured) == EAttentionStatus::Ok);
		REQUIRE(Prepared.Prepare(Attention, Variant).Status == EAttentionStatus::Ok && Prepared.GetReservedBytes() == Measured);
	}
	auto Invalid = Config;
	Invalid.InputCapacity = (std::numeric_limits<std::size_t>::max)();
	std::size_t Output = 123;
	Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FAttentionListener::MeasurePreparation(Profile, Invalid, Output) == EAttentionStatus::InvalidConfig && Output == 123);
	Categories[1].Id = Categories[0].Id;
	NewProfile.Revision = 3;
	REQUIRE(FAttention::MeasurePreparation(Profile, Output) == EAttentionStatus::InvalidProfile && Output == 123);
	REQUIRE(Attention.Prepare(NewProfile) == EAttentionStatus::InvalidProfile && Attention.GetRevision() == 2);
	REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	std::fprintf(stdout, "Attention profile=%zu bytes/%zu allocations; listener=%zu bytes/%zu allocations\n", ProfileBytes, ProfileAttempts,
				 ListenerBytes, ListenerAttempts);
	return true;
}
bool Lifecycle()
{
	FAttention Attention;
	FAttentionListener Listener, Control;
	const FAttentionListenerConfig Config{FAttentionFixture::Binding.Listener, 64, 64, 64};
	REQUIRE(FAttentionFixture::Prepare(Attention, Listener, Config));
	REQUIRE(Control.Prepare(Attention, Config).Status == EAttentionStatus::Ok);
	auto Snapshot = FAttentionFixture::Snapshot(0);
	std::array Cues{FAttentionFixture::Cue(1), FAttentionFixture::Cue(2)};
	Cues[0].Category = FAttentionFixture::StartleId;
	Cues[1].Category = FAttentionFixture::StartleId;
	REQUIRE(Listener.Submit({Snapshot, Cues}).Status == EAttentionStatus::Ok);
	REQUIRE(Control.Submit({Snapshot, Cues}).Status == EAttentionStatus::Ok);
	REQUIRE(Listener.CancelCue(Snapshot.Binding, Cues[0].Key) == EAttentionStatus::Ok);
	const auto Cancelled = Listener.GetStateDigest();
	REQUIRE(Listener.CancelCue(Snapshot.Binding, Cues[0].Key) == EAttentionStatus::Ok && Listener.GetStateDigest() == Cancelled);
	auto Stale = Snapshot.Binding;
	++Stale.Listener.Generation;
	REQUIRE(Listener.CancelCue(Stale, Cues[1].Key) == EAttentionStatus::StaleBinding && Listener.GetStateDigest() == Cancelled);
	REQUIRE(Listener.CancelCue(Snapshot.Binding, {EAttentionModality::Hearing, 0}) == EAttentionStatus::InvalidCue &&
			Listener.GetStateDigest() == Cancelled);
	auto NextCue = FAttentionFixture::Cue(3);
	NextCue.Category = FAttentionFixture::StartleId;
	NextCue.ArrivalUs = 1;
	Snapshot.SampleUs = 1;
	std::array<FAttentionDiagnostic, 1> Actual{}, Expected{};
	REQUIRE(Listener.Submit({Snapshot, {&NextCue, 1}, Actual}).Status == EAttentionStatus::Ok);
	REQUIRE(Control.Submit({Snapshot, {&NextCue, 1}, Expected}).Status == EAttentionStatus::Ok && Actual == Expected);
	std::array<FAttentionReflex, 64> Reflex{};
	std::array<FAttentionCognitive, 64> Cognitive{};
	const auto Released = Listener.Release({Snapshot.Binding, 2'000'000, true, true, Reflex, Cognitive});
	REQUIRE(Released.Status == EAttentionStatus::Ok && Released.Reflex.Released >= 1 && Released.Cognitive.Released >= 1);
	bool HasOther = false;
	for (std::size_t I = 0; I < Released.Reflex.Released; ++I)
	{
		REQUIRE(Reflex[I].Cue != Cues[0].Key);
	}
	for (std::size_t I = 0; I < Released.Cognitive.Released; ++I)
	{
		REQUIRE(Cognitive[I].Cue != Cues[0].Key);
		HasOther |= Cognitive[I].Cue == Cues[1].Key;
	}
	REQUIRE(HasOther);
	const auto Old = Listener.GetStateDigest();
	REQUIRE(Listener.ResetBinding({999, 1}).Status == EAttentionStatus::StaleBinding && Listener.GetStateDigest() == Old);
	REQUIRE(Listener.ResetBinding({0, 2}).Status == EAttentionStatus::InvalidConfig && Listener.GetStateDigest() == Old);
	REQUIRE(Listener.ResetBinding({999, 2}).Status == EAttentionStatus::Ok);
	REQUIRE(Listener.Release({Snapshot.Binding, 2'000'000, true, true, Reflex, Cognitive}).Status == EAttentionStatus::StaleBinding);
	Snapshot.Binding.Listener = {999, 2};
	Snapshot.SampleUs = 1'999'999;
	REQUIRE(Listener.Submit({Snapshot, {&NextCue, 1}}).Status == EAttentionStatus::ClockRegression);
	Snapshot.SampleUs = 2'000'000;
	NextCue.ArrivalUs = 2'000'000;
	REQUIRE(Listener.Submit({Snapshot, {&NextCue, 1}}).Status == EAttentionStatus::Ok);
	REQUIRE(Listener.GetReservedBytes() == Control.GetReservedBytes());
	return true;
}
bool Hot()
{
	bool Good = false;
	std::size_t Attempts = 99, NewCalls = 99;
	std::thread Owner(
		[&]
		{
			FAttention A;
			FAttentionListener L;
			if (!FAttentionFixture::Prepare(A, L))
			{
				return;
			}
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Calibration = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				void* Value = RuntimeSupport::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !Value && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Calibration + 1;
				RuntimeSupport::FFallibleAllocation::Free(Value, alignof(std::max_align_t));
			}
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Failure(0);
				AITransport::Tests::AllocationProbe::Begin();
				auto Binding = FAttentionFixture::Binding;
				for (FAttentionGeneration Generation = 2; Generation < 102; ++Generation)
				{
					Good &= L.ResetBinding({42, Generation}).Status == EAttentionStatus::Ok;
					Binding.Listener.Generation = Generation;
					auto Snapshot = FAttentionFixture::Snapshot(Generation);
					Snapshot.Binding = Binding;
					auto Cue = FAttentionFixture::Cue(Generation);
					Cue.ArrivalUs = Generation;
					Good &= L.Submit({Snapshot, {&Cue, 1}}).Status == EAttentionStatus::Ok;
					Good &= L.CancelCue(Binding, Cue.Key) == EAttentionStatus::Ok;
					std::array<FAttentionReflex, 16> R{};
					std::array<FAttentionCognitive, 16> C{};
					const auto Released = L.Release({Binding, Generation, true, true, R, C});
					Good &= Released.Status == EAttentionStatus::Ok && Released.Reflex.Deferred == 0 && Released.Cognitive.Deferred == 0;
				}
				NewCalls = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	REQUIRE(Good && Attempts == 0 && NewCalls == 0);
	return true;
}
} // namespace Nexus::Attention::Tests
int main()
{
	using namespace Nexus::Attention::Tests;
	return Measurement() && Lifecycle() && Hot() ? 0 : 1;
}
