#pragma once

#include <cstddef>

namespace Nexus::AITransport::Tests::AllocationProbe
{
void Begin() noexcept;
[[nodiscard]] std::size_t End() noexcept;
[[nodiscard]] bool Calibrate() noexcept;
}
