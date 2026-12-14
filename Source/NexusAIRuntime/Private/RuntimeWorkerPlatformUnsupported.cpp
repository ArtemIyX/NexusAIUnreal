#include "RuntimeWorkerPlatform.h"

#if !defined(_WIN32) && !defined(__linux__)
namespace Nexus::AIRuntime
{
struct FWorkerPlatformState {};
FWorkerPlatform::FWorkerPlatform() noexcept = default;
FWorkerPlatform::~FWorkerPlatform() noexcept = default;
ERuntimeWorkerStatus FWorkerPlatform::Prepare() noexcept { return ERuntimeWorkerStatus::UnsupportedPlatform; }
ERuntimeWorkerStatus FWorkerPlatform::Start(FWorkerThreadEntry, void*) noexcept { return ERuntimeWorkerStatus::UnsupportedPlatform; }
ERuntimeWorkerStatus FWorkerPlatform::Signal() noexcept { return ERuntimeWorkerStatus::UnsupportedPlatform; }
ERuntimeWorkerStatus FWorkerPlatform::WaitUntil(std::uint64_t) noexcept { return ERuntimeWorkerStatus::UnsupportedPlatform; }
ERuntimeWorkerStatus FWorkerPlatform::WaitIndefinitely() noexcept { return ERuntimeWorkerStatus::UnsupportedPlatform; }
ERuntimeWorkerStatus FWorkerPlatform::Join() noexcept { return ERuntimeWorkerStatus::UnsupportedPlatform; }
bool FWorkerPlatform::IsCurrentThread() const noexcept { return false; }
void FWorkerPlatform::CloseSignal() noexcept {}
ERuntimeWorkerStatus FWorkerPlatform::ReadNowNanoseconds(std::uint64_t&) noexcept { return ERuntimeWorkerStatus::UnsupportedPlatform; }
void FWorkerPlatform::Yield() noexcept {}
std::uint32_t Tests::FWorkerPlatformTestAccess::SetFailures(std::uint32_t) noexcept { return 0; }
Tests::FWorkerPlatformResources Tests::FWorkerPlatformTestAccess::ReadResources() noexcept { return {}; }
Tests::FWorkerPlatformWaits Tests::FWorkerPlatformTestAccess::ReadWaits() noexcept { return {}; }
}
#endif
