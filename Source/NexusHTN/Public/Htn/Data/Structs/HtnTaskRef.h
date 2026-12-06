#pragma once

#include "Htn/Data/Enums/HtnTaskKind.h"
#include "Htn/HtnTypes.h"

namespace Nexus::HTN
{
struct FHtnTaskRef
{
	EHtnTaskKind Kind = EHtnTaskKind::Primitive;
	FHtnTaskId Index = InvalidHtnIndex;
};
}
