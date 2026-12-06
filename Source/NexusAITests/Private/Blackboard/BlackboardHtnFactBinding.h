#pragma once

#include "Blackboard/BlackboardKey.h"
#include "Blackboard/BlackboardView.h"
#include "Htn/HtnTypes.h"

namespace Nexus::Blackboard::Tests
{
struct FBlackboardHtnFactBinding
{
	FBlackboardView View;
	TBlackboardKey<bool> Key;
	HTN::FHtnFactMask Bit = 0;
};
}
