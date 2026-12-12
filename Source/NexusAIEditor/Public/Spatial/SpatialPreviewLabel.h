#pragma once

#include "Spatial/SpatialPreviewDrawRecord.h"
#include "Containers/UnrealString.h"

namespace Nexus::Spatial::Editor
{
struct FSpatialPreviewLabel
{
	FSpatialPreviewDrawRecord Record;
	FString Text;
};
}
