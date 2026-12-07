#pragma once

#include <cstdint>

namespace Nexus::Scheduler
{
enum class ESchedulerBackend : std::uint8_t
{
	ScalarFast,
	AVX2,
	AVX512,
	Auto,
};
}
