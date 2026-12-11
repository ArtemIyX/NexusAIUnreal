#pragma once

#include "Beliefs/BeliefTypes.h"

#include <span>

namespace Nexus::Beliefs
{
class IBeliefNavigation;
struct FBeliefEvidence;

struct FBeliefUpdate
{
	FBeliefTimeUs NowUs = 0;
	std::span<const FBeliefEvidence> Evidence{};
	const IBeliefNavigation* Navigation = nullptr;
};
}
