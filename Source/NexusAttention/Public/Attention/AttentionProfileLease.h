#pragma once
#include "Attention/AttentionApi.h"
#include "Attention/Data/AttentionTypes.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <cstddef>
namespace Nexus::Attention
{
class FAttentionPrepared;
class FAttention;
struct FAttentionProfile;
// Immutable prepared profile; ReadProfile borrows only while this owned lease remains valid.
class NEXUSATTENTION_API FAttentionProfileLease
{
public:
	FAttentionProfileLease() noexcept;
	~FAttentionProfileLease() noexcept;
	FAttentionProfileLease(const FAttentionProfileLease&) noexcept;
	FAttentionProfileLease(FAttentionProfileLease&&) noexcept;
	FAttentionProfileLease& operator=(const FAttentionProfileLease&) noexcept;
	FAttentionProfileLease& operator=(FAttentionProfileLease&&) noexcept;
	[[nodiscard]] bool IsValid() const noexcept
	{
		return bool(Prepared);
	}
	[[nodiscard]] const FAttentionProfile* ReadProfile() const noexcept;
	[[nodiscard]] FAttentionRevision GetRevision() const noexcept;
	[[nodiscard]] std::size_t GetPreparedStorageBytes() const noexcept;

private:
	friend class FAttention;
	RuntimeSupport::TShared<const FAttentionPrepared> Prepared;
};
} // namespace Nexus::Attention
