#pragma once

namespace Nexus::Reservations
{
struct FReservationOwner;
struct FReservationOwnerBucket;

class FReservationOwnerSimd
{
public:
	[[nodiscard]] static bool HasAvx2() noexcept;
	[[nodiscard]] static bool HasAvx512() noexcept;
	[[nodiscard]] static bool MatchAvx2(const FReservationOwnerBucket& Bucket, const FReservationOwner& Owner) noexcept;
	[[nodiscard]] static bool MatchAvx512(
		const FReservationOwnerBucket& Bucket, const FReservationOwner& Owner) noexcept;

private:
	[[nodiscard]] static unsigned DetectFeatures() noexcept;
	static constexpr unsigned Avx2 = 1U;
	static constexpr unsigned Avx512 = 2U;
};
}
