#pragma once
#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeAttentionProtocol.h"
#include "AIRuntime/RuntimeBeliefsProtocol.h"
#include "AIRuntime/RuntimeVisionProtocol.h"
#include "AIRuntime/RuntimeHearingProtocol.h"
#include "AIRuntime/RuntimeStimulusProtocol.h"
namespace Nexus::Perception::Tests
{
class FBeliefRuntimeFixture final
{
public:
	FBeliefRuntimeFixture() noexcept;
	~FBeliefRuntimeFixture();
	[[nodiscard]] static AIRuntime::FRuntimeConfig Config(bool WithAttention = true, bool FastAttention = false) noexcept;
	[[nodiscard]] bool Prepare(const AIRuntime::FRuntimeConfig&) noexcept;
	[[nodiscard]] bool Step(std::uint32_t Count = 1) noexcept;
	[[nodiscard]] bool Register(std::uint64_t Id, AIRuntime::EBeliefAbsenceAuthority, AIRuntime::FRuntimeAudienceKey&) noexcept;
	[[nodiscard]] bool SelectNavigation(AIRuntime::FRuntimeAudienceKey, const Beliefs::FBeliefNavigationLease&) noexcept;
	[[nodiscard]] bool Observe(AIRuntime::FRuntimeAudienceKey, Beliefs::FBeliefVector Point, std::uint32_t Frames = 16) noexcept;
	[[nodiscard]] bool ReadFrame() noexcept;
	[[nodiscard]] bool Coverage(std::span<const AIRuntime::FRuntimeBeliefCoverageFact>) noexcept;
	[[nodiscard]] const AIRuntime::FRuntimeBeliefsFrame& Frame() const noexcept;
	[[nodiscard]] bool Attention(const AIRuntime::FRuntimeAttentionCommand&, AIRuntime::FRuntimeAttentionReply&) noexcept;
	[[nodiscard]] bool Beliefs(const AIRuntime::FRuntimeBeliefsCommand&, AIRuntime::FRuntimeBeliefsReply&) noexcept;
	[[nodiscard]] bool Hearing(const AIRuntime::FHearingCommandView&, AIRuntime::FHearingCommandReply&) noexcept;
	[[nodiscard]] bool Listen(AIRuntime::FRuntimeAudienceKey, AIRuntime::FHearingListenerKey&) noexcept;
	[[nodiscard]] bool RefreshListener(AIRuntime::FHearingListenerKey, Beliefs::FBeliefVector Position = {}) noexcept;
	[[nodiscard]] bool Emit(std::uint64_t Sequence, Beliefs::FBeliefVector Position, AIRuntime::FStimulusLogicalKey&) noexcept;
	[[nodiscard]] std::uint64_t Tick() const noexcept;
	[[nodiscard]] std::uint64_t NextSampleUs() const noexcept;
	[[nodiscard]] AIRuntime::FRuntimeInstance& Runtime() noexcept;
	[[nodiscard]] AIRuntime::FRuntimeOwner Owner() const noexcept;
private:
	struct FImpl;
	RuntimeSupport::TUnique<FImpl> Impl;
};
}
