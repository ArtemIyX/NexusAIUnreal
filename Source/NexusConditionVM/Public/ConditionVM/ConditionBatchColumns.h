#pragma once

#include <cstdint>
#include <span>

namespace Nexus::ConditionVM
{
class FConditionProgram;
struct FConditionContext;

class FConditionBatchColumns
{
public:
	FConditionBatchColumns() noexcept = default;
	FConditionBatchColumns(const FConditionBatchColumns&) = delete;
	FConditionBatchColumns& operator=(const FConditionBatchColumns&) = delete;

private:
	friend class FConditionProgram;

	const FConditionProgram* Program = nullptr;
	std::span<const FConditionContext> Contexts;
	std::span<const std::uint32_t> Words;
};
}
