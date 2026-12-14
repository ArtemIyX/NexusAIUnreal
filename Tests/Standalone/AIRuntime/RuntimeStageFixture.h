#pragma once

#include "AIRuntime/RuntimeInstance.h"

#include <array>

namespace Nexus::AIRuntime::Tests
{
struct FStageValue
{
	std::uint64_t Value = 0;
	std::uint64_t SourceRevision = 0;
	std::uint64_t SourceTick = 0;
	std::uint64_t Age = 0;
	std::uint64_t Numerator = 0;
	std::uint64_t Denominator = 0;
	bool operator==(const FStageValue&) const = default;
};

inline constexpr std::size_t StageValueBytes = 48;

[[nodiscard]] inline std::array<std::byte, StageValueBytes> Encode(const FStageValue& Value) noexcept
{
	const std::array<std::uint64_t, 6> Fields{{Value.Value, Value.SourceRevision, Value.SourceTick,
		Value.Age, Value.Numerator, Value.Denominator}};
	std::array<std::byte, StageValueBytes> Bytes;
	for (std::size_t Field = 0; Field < Fields.size(); ++Field)
	{
		for (std::size_t Byte = 0; Byte < sizeof(std::uint64_t); ++Byte)
		{
			Bytes[Field * sizeof(std::uint64_t) + Byte] = static_cast<std::byte>((Fields[Field] >> (Byte * 8)) & 255);
		}
	}
	return Bytes;
}

[[nodiscard]] inline FStageValue Decode(std::span<const std::byte> Bytes) noexcept
{
	std::array<std::uint64_t, 6> Fields{};
	for (std::size_t Field = 0; Field < Fields.size(); ++Field)
	{
		for (std::size_t Byte = 0; Byte < sizeof(std::uint64_t); ++Byte)
		{
			Fields[Field] |= static_cast<std::uint64_t>(Bytes[Field * sizeof(std::uint64_t) + Byte]) << (Byte * 8);
		}
	}
	return {Fields[0], Fields[1], Fields[2], Fields[3], Fields[4], Fields[5]};
}

enum class ETransformMode : std::uint8_t { Normal, FailSecondTick, OversizeSecondTick };

class FTransformStage final : public IRuntimeStage
{
public:
	explicit FTransformStage(std::uint64_t InSource = 0, ETransformMode InMode = ETransformMode::Normal) noexcept
		: Source(InSource), Mode(InMode) {}
	std::uint64_t RetainedBytes() const noexcept override { return sizeof(*this); }

private:
	void ResetForInstance() noexcept override { Counter = 0; }
	ERuntimeStatus Execute(FStageContext& Context) noexcept override
	{
		FStageValue Value{Counter + 1, 0, 0, 0, Context.RateNumerator(), Context.RateDenominator()};
		if (Source != 0)
		{
			FStageReadView Read;
			const ERuntimeStatus Status = Context.Read(Source, Read);
			if (Status != ERuntimeStatus::Ready)
			{
				return Status;
			}
			if (!Read.Bytes.empty() && Read.Bytes.size() != StageValueBytes)
			{
				return ERuntimeStatus::InvalidConfiguration;
			}
			Value.Value = Read.Bytes.empty() ? 1 : Decode(Read.Bytes).Value + 1;
			Value.SourceRevision = Read.Publication.Revision;
			Value.SourceTick = Read.Publication.Tick;
			Value.Age = Read.AgeTicks;
		}
		if (Mode == ETransformMode::OversizeSecondTick && Context.Tick() == 2)
		{
			const std::array<std::byte, StageValueBytes + 1> Oversize{};
			static_cast<void>(Context.Publish(Oversize));
			return ERuntimeStatus::Ready;
		}
		const std::array<std::byte, StageValueBytes> Bytes = Encode(Value);
		const ERuntimeStatus Published = Context.Publish(Bytes);
		if (Mode == ETransformMode::FailSecondTick && Context.Tick() == 2)
		{
			return ERuntimeStatus::InvalidTransition;
		}
		if (Published == ERuntimeStatus::Ready)
		{
			++Counter;
		}
		return Published;
	}

	std::uint64_t Source;
	ETransformMode Mode;
	std::uint64_t Counter = 0;
};

[[nodiscard]] inline FRuntimeConfig StageConfig() noexcept
{
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	Config.MaxStages = 4;
	Config.MaxStageDependencies = 4;
	Config.MaxStageOutputBytes = StageValueBytes;
	Config.StageBudget = 4;
	return Config;
}

[[nodiscard]] inline FStageRegistration Registration(std::uint64_t Id, RuntimeSupport::TShared<IRuntimeStage> Stage,
	std::uint64_t Period = 1, std::uint64_t Owner = 0, std::uint32_t Cost = 1, std::int32_t Priority = 0) noexcept
{
	return {{Id, Owner, Period, Cost, Priority, EStageWorkClass::Normal}, Stage};
}

[[nodiscard]] inline bool ReadValue(FRuntimeInstance& Instance, FRuntimeOwner Owner, std::uint64_t Id,
	FStageValue& Value, FStagePublication& Publication) noexcept
{
	std::array<std::byte, StageValueBytes> Bytes;
	if (Instance.CopyStagePublication(Owner, Id, Bytes, Publication) != ERuntimeStatus::Ready
		|| Publication.ByteCount != StageValueBytes)
	{
		return false;
	}
	Value = Decode(Bytes);
	return true;
}
}
