#pragma once

#include "ConditionBatchPacket.h"

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionBatchBackend
{
public:
	[[nodiscard]] static bool CanUseAvx2() noexcept;
	[[nodiscard]] static bool Evaluate(std::span<const FConditionInstruction> Instructions,
		FConditionBatchPacket::FInputs Inputs, FConditionBatchPacket::FWords& OutWords) noexcept;

private:
	[[nodiscard]] static bool DetectAvx2() noexcept;
};
}
