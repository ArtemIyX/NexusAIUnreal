#pragma once

#include "Blackboard/BlackboardAbi.h"

namespace Nexus::Blackboard
{
class FBlackboardLayout;

struct FBlackboardKeyReference
{
	const FBlackboardLayout* Layout = nullptr;
	FBlackboardKeyId Id = FBlackboardAbi::InvalidKey;
};
}
