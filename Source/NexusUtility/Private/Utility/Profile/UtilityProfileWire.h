#pragma once

#include "UtilityProfileHeader.h"
#include "UtilityProfileStorageView.h"

namespace Nexus::Utility
{
class FUtilityProfileArchive;

class FUtilityProfileWire
{
public:
	[[nodiscard]] static bool TransferHeader(FUtilityProfileArchive& Archive, FUtilityProfileHeader& Header) noexcept;
	[[nodiscard]] static bool TransferRows(FUtilityProfileArchive& Archive, const FUtilityProfileHeader& Header,
		const FUtilityProfileStorageView& Storage, FUtilityIndex& OutFactBytes) noexcept;

private:
	static void TransferFact(FUtilityProfileArchive& Archive, FUtilityProfileFact& Fact) noexcept;
	static void TransferBucket(FUtilityProfileArchive& Archive, FUtilityProfileBucket& Bucket) noexcept;
	[[nodiscard]] static bool TransferOption(FUtilityProfileArchive& Archive, FUtilityProfileOption& Option) noexcept;
	static void TransferClauses(FUtilityProfileArchive& Archive, FUtilityProfileOption& Option) noexcept;
	static void TransferConsiderations(FUtilityProfileArchive& Archive, FUtilityProfileOption& Option) noexcept;
};
}
