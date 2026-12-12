#pragma once

#include "CoreTypes.h"

class UWorld;
class UNexusSpatialWorldSubsystem;

namespace Nexus::Spatial::Tests
{
class FSpatialWorldFixture
{
public:
	~FSpatialWorldFixture();
	[[nodiscard]] bool Start();
	void Step(int32 Count = 1);
	void Stop();
	[[nodiscard]] UNexusSpatialWorldSubsystem* GetHost() const { return Host; }

private:
	UWorld* World = nullptr;
	UNexusSpatialWorldSubsystem* Host = nullptr;
};
}
