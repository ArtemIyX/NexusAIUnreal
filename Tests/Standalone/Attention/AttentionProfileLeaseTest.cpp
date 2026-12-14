#include "AttentionFixture.h"
#include "Attention/AttentionProfileLease.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../AITransport/TransportAllocationProbe.h"
#include <cstdio>
#include <thread>
namespace Nexus::Attention::Tests
{
#define LEASE_REQUIRE(...)                                                                                                                 \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)
bool ProfileLease()
{
	FAttentionProfileLease Empty;
	LEASE_REQUIRE(!Empty.IsValid() && !Empty.ReadProfile() && Empty.GetRevision() == 0 && Empty.GetPreparedStorageBytes() == 0);
	auto Categories = FAttentionFixture::Categories();
	auto View = FAttentionFixture::Profile(Categories);
	FAttentionProfileLease Lease;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	LEASE_REQUIRE(FAttention::PrepareProfile(View, Lease) == EAttentionStatus::Ok);
	const auto Count = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	std::size_t Bytes = 0;
	LEASE_REQUIRE(Count == 2 && FAttention::MeasurePreparation(View, Bytes) == EAttentionStatus::Ok &&
				  Bytes == Lease.GetPreparedStorageBytes());
	const auto* Saved = Lease.ReadProfile();
	for (std::size_t I = 0; I < Count; ++I)
	{
		RuntimeSupport::FAllocationFailureScope Failure(I);
		LEASE_REQUIRE(FAttention::PrepareProfile(View, Lease) == EAttentionStatus::AllocationFailure && Lease.ReadProfile() == Saved);
	}
	Categories[0].Id = 99;
	LEASE_REQUIRE(Lease.ReadProfile()->Categories[0].Id == FAttentionFixture::OrdinaryId);
	FAttention E;
	LEASE_REQUIRE(E.BindProfile(Lease) == EAttentionStatus::Ok);
	const auto Old = E.GetPreparedStorageBytes();
	LEASE_REQUIRE(E.BindProfile(Empty) == EAttentionStatus::InvalidProfile && E.GetRevision() == 1 && E.GetPreparedStorageBytes() == Old);
	bool Good = false;
	std::size_t Attempts = 99, NewCalls = 99;
	std::thread Owner(
		[&]
		{
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Cal = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				auto* P = RuntimeSupport::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !P && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Cal + 1;
				RuntimeSupport::FFallibleAllocation::Free(P, alignof(std::max_align_t));
			}
			const auto Start = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				AITransport::Tests::AllocationProbe::Begin();
				for (int I = 0; I < 100; ++I)
				{
					FAttention Candidate;
					Good &= Candidate.BindProfile(Lease) == EAttentionStatus::Ok && Candidate.GetPreparedStorageBytes() == Bytes;
				}
				NewCalls = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Start;
		});
	Owner.join();
	LEASE_REQUIRE(Good && Attempts == 0 && NewCalls == 0);
	FAttentionProfileLease Retained;
	LEASE_REQUIRE(FAttention::PrepareProfile(View, Retained) == EAttentionStatus::Ok);
	bool Released = false;
	std::thread Last(
		[Keep = std::move(Retained), &Released]() mutable
		{
			Keep = {};
			Released = true;
		});
	Last.join();
	LEASE_REQUIRE(Released && !Retained.IsValid());
	LEASE_REQUIRE(E.GetRevision() == 1 && E.GetPreparedStorageBytes() == Bytes);
	return true;
}
} // namespace Nexus::Attention::Tests
int main()
{
	return Nexus::Attention::Tests::ProfileLease() ? 0 : 1;
}
