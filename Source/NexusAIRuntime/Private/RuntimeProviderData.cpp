#include "AIRuntime/RuntimeProviderData.h"

#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime
{
EProviderStatus FProviderData::Measure(std::uint32_t InSchema, std::span<const std::byte> InRevision,
	std::span<const std::byte> InBytes, FProviderCapacity& Out, std::uint64_t MaxBytes) noexcept
{
	if (InSchema == 0 || InRevision.empty() || InRevision.size() > MaxProviderRevisionBytes) { return EProviderStatus::Invalid; }
	constexpr auto Max = static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max());
	const auto Base = RuntimeSupport::SharedAllocationSize<FProviderData>();
	if (InBytes.size() > MaxBytes || Base > Max || InBytes.size() > Max - Base) { return EProviderStatus::CapacityExceeded; }
	Out = {Base + InBytes.size(), InBytes.empty() ? 1u : 2u};
	return EProviderStatus::Ready;
}
EProviderStatus FProviderData::Prepare(std::uint32_t InSchema, std::span<const std::byte> InRevision,
	std::span<const std::byte> InBytes, FProviderDataLease& Out, std::uint64_t MaxBytes) noexcept
{
	FProviderCapacity Capacity;
	const auto Status = Measure(InSchema, InRevision, InBytes, Capacity, MaxBytes);
	if (Status != EProviderStatus::Ready) { return Status; }
	auto Candidate = RuntimeSupport::TryMakeShared<FProviderData>(FConstructionToken{});
	if (!Candidate || (!InBytes.empty() && !Candidate->Bytes.TryResize(InBytes.size()))) { return EProviderStatus::AllocationFailure; }
	Candidate->Schema = InSchema;
	Candidate->RevisionBytes = InRevision.size();
	std::copy(InRevision.begin(), InRevision.end(), Candidate->Revision.begin());
	if (!InBytes.empty()) { std::copy(InBytes.begin(), InBytes.end(), Candidate->Bytes.begin()); }
	Out = std::move(Candidate);
	return EProviderStatus::Ready;
}
std::uint64_t FProviderData::GetRetainedBytes() const noexcept
{
	return RuntimeSupport::SharedAllocationSize<FProviderData>() + Bytes.capacity();
}
}
