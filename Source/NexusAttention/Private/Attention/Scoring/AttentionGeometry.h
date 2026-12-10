#pragma once

#include "Attention/Data/Enums/AttentionQuadrant.h"

namespace Nexus::Attention
{
struct FAttentionDirection;
struct FAttentionProfile;
struct FAttentionSnapshot;
struct FAttentionCue;

class FAttentionGeometry
{
public:
	[[nodiscard]] static bool IsUnit(const FAttentionDirection& Direction) noexcept;
	[[nodiscard]] static EAttentionQuadrant GetQuadrant(
		const FAttentionSnapshot& Snapshot, const FAttentionCue& Cue) noexcept;
	[[nodiscard]] static double GetFocusGain(
		const FAttentionProfile& Profile, const FAttentionSnapshot& Snapshot, const FAttentionCue& Cue) noexcept;

private:
	[[nodiscard]] static bool HasHorizontalDirection(const FAttentionDirection& Direction) noexcept;
	[[nodiscard]] static double Dot(const FAttentionDirection& Left, const FAttentionDirection& Right) noexcept;
};
}
