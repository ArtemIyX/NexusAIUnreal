#pragma once

#include "AIRuntime/RuntimeStage.h"

namespace Nexus::AIRuntime
{
struct FRuntimeStimulusState;
struct FRuntimeHearingState;
class FPlanningAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
class FActionsAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
class FBlackboardAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
class FStimulusAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
class FVisionAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
class FAttentionAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
class FBeliefsAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
class FHearingAdapterStage final : public IRuntimeStage
{
public:
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }
	void ResetForInstance() noexcept override {}
	ERuntimeStatus Execute(FStageContext& Context) noexcept override;
};
}
