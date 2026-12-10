#pragma once

#include "Attention/Data/Enums/AttentionQuadrant.h"

namespace Nexus::Attention
{
struct FAttentionDirection;

class FAttentionGeometry
{
public:
	[[nodiscard]] static bool IsUnit(const FAttentionDirection& Direction) noexcept;
	[[nodiscard]] static EAttentionQuadrant GetQuadrant(
		const FAttentionDirection* Heading, const FAttentionDirection* Direction) noexcept;
	[[nodiscard]] static bool HasHorizontalDirection(const FAttentionDirection& Direction) noexcept;
	[[nodiscard]] static double Dot(const FAttentionDirection& Left, const FAttentionDirection& Right) noexcept;
};
}
