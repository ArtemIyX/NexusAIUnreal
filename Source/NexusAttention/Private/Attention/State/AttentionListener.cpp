#include "Attention/AttentionListener.h"

#include "AttentionListenerStorage.h"
#include "../Scoring/AttentionPrepared.h"
#include "Attention/Attention.h"
#include "Attention/Data/Structs/AttentionResult.h"

#include <new>
#include <utility>

namespace Nexus::Attention
{
FAttentionListener::FAttentionListener() noexcept = default;
FAttentionListener::~FAttentionListener() = default;

FAttentionResult FAttentionListener::Prepare(
	const FAttention& Attention, const FAttentionListenerConfig& Config) noexcept
{
	if (!Attention.Prepared)
	{
		return {EAttentionStatus::Unprepared};
	}
	if (!FAttentionListenerStorage::IsValidConfig(Config))
	{
		return {EAttentionStatus::InvalidConfig};
	}

	const FAttentionBinding Next{Config.Listener, Attention.GetRevision()};
	if (Storage)
	{
		const EAttentionStatus Status = Storage->ValidateRebind(Next);
		if (Status != EAttentionStatus::Ok)
		{
			return {Status};
		}
	}
	try
	{
		std::unique_ptr<FAttentionListenerStorage> Candidate =
			std::make_unique<FAttentionListenerStorage>(Attention.Prepared, Config);
		FAttentionResult Result{EAttentionStatus::Ok};
		if (Storage)
		{
			Candidate->ResetFrom(*Storage, Result);
		}
		Storage = std::move(Candidate);
		return Result;
	}
	catch (const std::bad_alloc&)
	{
		return {EAttentionStatus::AllocationFailure};
	}
}

FAttentionResult FAttentionListener::Submit(const FAttentionSubmitRequest& Request) noexcept
{
	return Storage ? Storage->Submit(Request) : FAttentionResult{EAttentionStatus::Unprepared};
}

FAttentionResult FAttentionListener::Release(const FAttentionReleaseRequest& Request) noexcept
{
	return Storage ? Storage->Release(Request) : FAttentionResult{EAttentionStatus::Unprepared};
}

std::size_t FAttentionListener::GetReservedBytes() const noexcept
{
	return Storage ? Storage->GetReservedBytes() : 0;
}

std::uint64_t FAttentionListener::GetStateDigest() const noexcept
{
	return Storage ? Storage->GetStateDigest() : 0;
}
}
