#pragma once

#include "CoreTypes.h"

class AActor;
class UWorld;

namespace Nexus::Perception::Tests
{
class FBeliefLiveWorld final
{
public:
	FBeliefLiveWorld() noexcept = default;
	~FBeliefLiveWorld();
	FBeliefLiveWorld(const FBeliefLiveWorld&) = delete;
	FBeliefLiveWorld& operator=(const FBeliefLiveWorld&) = delete;

	[[nodiscard]] bool Build();
	void Reset();
	[[nodiscard]] UWorld* Get() const noexcept { return World; }

private:
	[[nodiscard]] static bool AddBox(AActor& Actor, double ExtentCm, double HeightCm, bool bIsFloor);

	UWorld* World = nullptr;
};
}
