#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::AITransport::Tests::RequestTestHooks
{
// Available only when the linked Transport library is built with NEXUS_TRANSPORT_TEST_SEAMS.
// Arms one producer pause after slot preparation and before descriptor publication; no callbacks.
void ArmBeforePublish() noexcept;
[[nodiscard]] bool BeforePublishReached() noexcept;
[[nodiscard]] bool AwaitBeforePublish(std::uint32_t MaxYields) noexcept;
void ReleaseBeforePublish() noexcept;
}
