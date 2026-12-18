#pragma once

#include "Spatial/NexusSpatialQueryProgram.h"

namespace Nexus::Spatial::Editor
{
// A C++ authoring extension supplies persisted stage defaults. Custom measurements
// bind a portable measurement provider by extension ID and version.
struct FSpatialGraphNodeDescriptor
{
	FName Key;
	FText Label;
	FText Category;
	FText ToolTip;
	FNexusSpatialProgramStage Defaults;
};

class NEXUSAIEDITOR_API FSpatialGraphNodeRegistry
{
public:
	[[nodiscard]] static bool Register(FSpatialGraphNodeDescriptor Descriptor);
	static void Unregister(FName Key);
	[[nodiscard]] static TArray<FSpatialGraphNodeDescriptor> GetRegistered();
};
}
