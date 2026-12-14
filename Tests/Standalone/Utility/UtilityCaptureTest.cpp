#include "Utility/UtilityAgentKernel.h"
#include "Utility/UtilityDecisionCaptureCodec.h"
#include "UtilityProfileFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>
#include <vector>
#if defined(_MSC_VER)
#include <malloc.h>
#endif

namespace
{
thread_local bool bProbe = false;
thread_local std::size_t NewAttempts = 0;
void Count() noexcept { if (bProbe) { ++NewAttempts; } }
}
void* operator new(std::size_t Bytes)
{
	Count();
	void* Memory = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (!Memory) { std::exit(EXIT_FAILURE); }
	return Memory;
}
void* operator new[](std::size_t Bytes) { return ::operator new(Bytes); }
void operator delete(void* Memory) noexcept { std::free(Memory); }
void operator delete[](void* Memory) noexcept { std::free(Memory); }
void operator delete(void* Memory, std::size_t) noexcept { std::free(Memory); }
void operator delete[](void* Memory, std::size_t) noexcept { std::free(Memory); }
void* operator new(std::size_t Bytes, std::align_val_t Alignment)
{
	Count();
	const auto Align = static_cast<std::size_t>(Alignment);
#if defined(_MSC_VER)
	void* Memory = _aligned_malloc(Bytes == 0 ? 1 : Bytes, Align);
#else
	void* Memory = std::aligned_alloc(Align, ((Bytes == 0 ? 1 : Bytes) + Align - 1) / Align * Align);
#endif
	if (!Memory) { std::exit(EXIT_FAILURE); }
	return Memory;
}
void* operator new[](std::size_t Bytes, std::align_val_t Alignment) { return ::operator new(Bytes, Alignment); }
void operator delete(void* Memory, std::align_val_t) noexcept
{
#if defined(_MSC_VER)
	_aligned_free(Memory);
#else
	std::free(Memory);
#endif
}
void operator delete[](void* Memory, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete(void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }
void operator delete[](void* Memory, std::size_t, std::align_val_t Alignment) noexcept { ::operator delete(Memory, Alignment); }

namespace Nexus::Utility::Tests
{
struct FUtilityAgentKernelTestAccess
{
	static void Exhaust(FUtilityAgentKernel& Kernel) noexcept
	{
		Kernel.Observation.EvaluationCount = (std::numeric_limits<std::uint64_t>::max)();
	}
};
}

namespace
{
using namespace Nexus::Utility;
using namespace Nexus::Utility::Tests;
namespace Support = Nexus::RuntimeSupport;
using FCodec = FUtilityDecisionCaptureCodec;
void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Capture failure: %s\n", Message);
		std::exit(EXIT_FAILURE);
	}
}
constexpr std::array<FUtilityFactSample, 2> Body{{
	{11, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25},
	{14, EUtilityFactType::Bool, EUtilityFactSource::OwnBody, 0.0}}};

FUtilityRuntimeProfileLease Cook(const FUtilityProfileFixture& Fixture)
{
	FUtilityRuntimeProfileLease Result;
	Require(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Result), "cook");
	return Result;
}
std::vector<std::byte> Encode(const FUtilityDecisionCapture& Capture)
{
	std::size_t Count = 0;
	Require(!FCodec::Measure(Capture, Count), "measure");
	std::vector<std::byte> Bytes(Count);
	Require(!FCodec::Write(Capture, Bytes, Count) && Count == Bytes.size(), "write");
	return Bytes;
}
void Replay(const FUtilityDecisionCapture& Capture)
{
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	Require(!Evaluator.Evaluate(*Capture.Profile, Capture.MakeInput(), Result, true), "explained replay");
	const auto& Original = *Capture.Result.Evaluation.Selection;
	const auto& Replayed = *Result.Evaluation.Selection;
	Require(Capture.Result.Evaluation.Status == Result.Evaluation.Status && Capture.Result.Target == Result.Target
		&& Original.Key == Replayed.Key && Original.Rank == Replayed.Rank
		&& Original.AdjustedScore == Replayed.AdjustedScore && Original.Reason == Replayed.Reason, "replay result");
	FUtilityRuntimeProfileLease Default;
	Require(!FUtilityRuntimeProfile::Load(Capture.Profile->GetCooked().GetBytes(), Default), "accelerated reference");
	FUtilityRuntimeEvaluator Reference{};
	FUtilityRuntimeResult ReferenceResult;
	Require(!Reference.Evaluate(*Default, Capture.MakeInput(), ReferenceResult, true), "reference replay");
	const auto Rows = Evaluator.GetRows();
	const auto ReferenceRows = Reference.GetRows();
	const auto Diagnostics = Evaluator.GetDiagnostics();
	const auto ReferenceDiagnostics = Reference.GetDiagnostics();
	Require(Rows.size() == ReferenceRows.size() && Diagnostics.size() == ReferenceDiagnostics.size(), "replay counts");
	for (std::size_t Index = 0; Index < Rows.size(); ++Index)
	{
		Require(Rows[Index].Key == ReferenceRows[Index].Key && Rows[Index].Target == ReferenceRows[Index].Target
			&& Rows[Index].Rejection == ReferenceRows[Index].Rejection, "replay rows");
	}
	for (std::size_t Index = 0; Index < Diagnostics.size(); ++Index)
	{
		const auto& A = Diagnostics[Index];
		const auto& B = ReferenceDiagnostics[Index];
		Require(A.Key == B.Key && A.Disposition == B.Disposition && A.Scores.has_value() == B.Scores.has_value()
			&& (!A.Scores || (A.Scores->Base == B.Scores->Base && A.Scores->Adjusted == B.Scores->Adjusted)),
			"replay diagnostic scores");
	}
}
FUtilityDecisionCapture MakeCapture()
{
	FUtilityProfileFixture Fixture;
	auto Profile = Cook(Fixture);
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	FUtilityDecisionCapture Capture;
	Require(!Kernel.Prepare(Profile) && !Kernel.SetFacts(*Profile, Body, true), "capture inputs");
	Require(!Kernel.Evaluate(Evaluator, {}, 1, 123, 1, true, Result, false, &Capture), "capture evaluation");
	return Capture;
}
void KernelCapture()
{
	FUtilityProfileFixture Fixture;
	Fixture.Options[0].CooldownTicks = 20;
	auto Original = Cook(Fixture);
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	FUtilityDecisionCapture Capture;
	Require(!Kernel.Prepare(Original) && !Kernel.SetFacts(*Original, Body, true), "kernel inputs");
	Require(!Kernel.Evaluate(Evaluator, {}, 1, 123, 1, true, Result, false, &Capture), "first capture");
	Require(Capture.Current.Option == 0 && Capture.Result.Evaluation.Selection->Key.OptionId == 75
		&& Capture.Profile.get() == Original.get() && Capture.Tick == 1 && Capture.Seed == 123, "pretransition first input");
	Kernel.Complete(2);
	Require(!Kernel.Evaluate(Evaluator, {}, 2, 124, 2, true, Result), "cooldown selection");
	Require(Result.Evaluation.Selection->Key.OptionId == 99, "fallback incumbent");
	Fixture.Options[0].Id = 76;
	Fixture.Options[1].Id = 100;
	Fixture.Settings.FallbackOptionId = 100;
	auto Replacement = Cook(Fixture);
	Require(!Kernel.Evaluate(Evaluator, Replacement, 3, 125, 3, true, Result, false, &Capture), "retired capture");
	Require(Capture.Profile.get() == Replacement.get() && Capture.Current.Option == 99
		&& Capture.Entered == 2 && Capture.CooldownCount == 1 && Capture.Cooldowns[0].Option == 75
		&& Capture.Cooldowns[0].Until == 22 && !Replacement->GetCooked().FindOption(Capture.Current.Option)
		&& !Replacement->GetCooked().FindOption(Capture.Cooldowns[0].Option), "retired state preserved");
	Replay(Capture);
	const auto Bytes = Encode(Capture);
	FUtilityAgentKernelTestAccess::Exhaust(Kernel);
	Require(Kernel.Evaluate(Evaluator, {}, 4, 126, 4, false, Result, false, &Capture).Status
		== EUtilityProfileStatus::CountLimit && Encode(Capture) == Bytes, "late failure preserves capture");

	FUtilityAgentKernel Fallback;
	Require(!Fallback.Prepare(Original) && !Fallback.SetFacts(*Original, Body, true), "fallback inputs");
	Fixture.Facts[0].Type = EUtilityFactType::Int32;
	Fixture.Facts[0].Unit = EUtilityFactUnit::Unitless;
	Fixture.Facts[0].DefaultValue = 0.0;
	Fixture.Options[0].Clauses[1].Operand = 0.0;
	auto Incompatible = Cook(Fixture);
	Require(!Fallback.Evaluate(Evaluator, Incompatible, 5, 127, 5, true, Result, false, &Capture)
		&& Capture.Profile.get() == Original.get() && Capture.Agent.HasExplicitSample(0), "successful fallback capture");
	Replay(Capture);
}
void RoundTrip()
{
	auto Capture = MakeCapture();
	// Frozen evaluator inputs may include expired/invalid targets and retired cooldowns.
	Capture.TargetCount = 4;
	for (std::size_t Index = 0; Index < Capture.TargetCount; ++Index)
	{
		Capture.Targets[Index] = {{static_cast<FUtilitySubjectId>(Index + 1), 7}, Index, Index % 2 == 0, Capture.Agent};
	}
	Capture.CooldownCount = Capture.Cooldowns.size();
	for (std::size_t Index = 0; Index < Capture.CooldownCount; ++Index)
	{
		Capture.Cooldowns[Index] = {static_cast<FUtilityOptionId>(1000 + Index), Index + 10};
	}
	Capture.bHasTargetFrame = true;
	const auto Bytes = Encode(Capture);
	std::vector<std::byte> Assembled(Bytes.size(), std::byte{0x77});
	for (std::size_t Offset = 0; Offset < Bytes.size();)
	{
		std::size_t Written = 999;
		Require(!FCodec::WriteRange(Capture, Offset, std::span{Assembled}.subspan(Offset, std::min<std::size_t>(37, Bytes.size() - Offset)),
			Written) && Written > 0, "range");
		Offset += Written;
	}
	Require(Assembled == Bytes, "range byte parity");
	std::array<std::byte, 17> Sentinel;
	Sentinel.fill(std::byte{0x55});
	const auto Before = Sentinel;
	std::size_t Written = 999;
	Require(!FCodec::WriteRange(Capture, Bytes.size(), Sentinel, Written) && Written == 0 && Sentinel == Before, "EOF");
	Written = 999;
	Require(FCodec::WriteRange(Capture, Bytes.size() + 1, Sentinel, Written).Status == EUtilityProfileStatus::InvalidBytes
		&& Written == 999 && Sentinel == Before, "offset rollback");
	Require(FCodec::Write(Capture, Sentinel, Written).Status == EUtilityProfileStatus::CountLimit
		&& Written == 999 && Sentinel == Before, "short output rollback");
	Capture.Profile.reset();
	FUtilityDecisionCapture Loaded;
	Require(!FCodec::LoadScalar(Bytes, Loaded) && !Loaded.Profile->GetStaticEvaluator(), "self contained scalar decode");
	Require(Encode(Loaded) == Bytes && Loaded.Targets[3].Key.Generation == 7
		&& Loaded.Targets[3].ValidThrough == 3 && !Loaded.Targets[3].bHasValidFacts
		&& Loaded.CooldownCount == 64 && Loaded.Cooldowns[63].Option == 1063, "owned exact decode");
	Replay(Loaded);
	FUtilityProfileFixture Fixture;
	auto Profile = Cook(Fixture);
	FUtilityFactSnapshot Defaults;
	Require(!Profile->PrepareFacts({}, Defaults) && Defaults.Read(0).has_value() && !Defaults.HasExplicitSample(0)
		&& !Defaults.Read(1).has_value(), "default/unavailable inputs");
	Loaded.Agent = Defaults;
	auto DefaultBytes = Encode(Loaded);
	Require(!FCodec::LoadScalar(DefaultBytes, Loaded) && Loaded.Agent.Read(0).has_value()
		&& !Loaded.Agent.HasExplicitSample(0) && !Loaded.Agent.Read(1).has_value(), "default/unavailable round trip");
}
void Bounds()
{
	std::array<FUtilityProfileFact, FUtilityProfileLimits::MaxFacts> Facts{};
	std::array<FUtilityProfileBucket, FUtilityProfileLimits::MaxBuckets> Buckets{};
	std::array<FUtilityProfileOption, FUtilityProfileLimits::MaxOptions> Options{};
	for (std::size_t Index = 0; Index < Facts.size(); ++Index)
	{
		Facts[Index].Id = static_cast<std::uint32_t>(Index + 1);
		Facts[Index].bHasDefault = true;
		Facts[Index].DefaultValue = 0.25;
	}
	for (std::size_t Index = 0; Index < Buckets.size(); ++Index)
	{
		Buckets[Index] = {static_cast<std::uint32_t>(100 + Index), static_cast<FUtilityBucketRank>(Buckets.size() - Index), 0.0F};
	}
	for (std::size_t Index = 0; Index < Options.size(); ++Index)
	{
		auto& Option = Options[Index];
		Option.Id = static_cast<FUtilityOptionId>(Index + 1);
		Option.HfsmStateId = Option.Id;
		Option.BucketId = Buckets[Index % (Buckets.size() - 1)].Id;
		Option.Gate = EUtilityGateMode::All;
		Option.ClauseCount = FUtilityProfileLimits::MaxGateClauses;
		Option.ConsiderationCount = FUtilityProfileLimits::MaxConsiderations;
		for (std::size_t Clause = 0; Clause < Option.ClauseCount; ++Clause)
		{
			Option.Clauses[Clause] = {static_cast<std::uint32_t>(Clause + 1), EUtilityGateComparison::LessEqual, 0.5};
		}
		for (std::size_t Value = 0; Value < Option.ConsiderationCount; ++Value)
		{
			Option.Considerations[Value].FactId = static_cast<std::uint32_t>(Value + 1);
			Option.Considerations[Value].Samples.fill(0.75F);
		}
	}
	Options.back() = {.Id = 64, .BucketId = Buckets.back().Id, .HfsmStateId = 64};
	FUtilityProfileSettings Settings{.Id = 10, .FallbackOptionId = 64};
	FUtilityRuntimeProfileLease Profile;
	Require(!FUtilityRuntimeProfile::Cook({Settings, Facts, Buckets, Options}, Profile), "maximum count profile");
	std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> Samples{};
	for (std::size_t Index = 0; Index < Samples.size(); ++Index)
	{
		Samples[Index] = {Facts[Index].Id, Facts[Index].Type, Facts[Index].Source, 0.25};
	}
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	FUtilityDecisionCapture Capture;
	const std::array<FUtilityTargetSample, 4> Targets{{{{1, 2}, 0, 0.0F, {}}, {{2, 2}, 0, 0.0F, {}},
		{{3, 2}, 0, 0.0F, {}}, {{4, 2}, 0, 0.0F, {}}}};
	Require(!Kernel.Prepare(Profile) && !Kernel.SetFacts(*Profile, Samples, true)
		&& !Kernel.SetTargets(*Profile, 1, Targets), "maximum count inputs");
	Require(!Kernel.Evaluate(Evaluator, {}, 1, 0, 1, true, Result, false, &Capture), "maximum count capture");
	Require(Capture.TargetCount == 4 && Capture.bHasTargetFrame && !Capture.Targets[3].bHasValidFacts
		&& Capture.Targets[3].ValidThrough == 0, "expired target capture");
	Capture.CooldownCount = Capture.Cooldowns.size();
	for (std::size_t Index = 0; Index < Capture.CooldownCount; ++Index)
	{
		Capture.Cooldowns[Index] = {static_cast<FUtilityOptionId>(1000 + Index), 100};
	}
	const auto Bytes = Encode(Capture);
	Require(Profile->GetCooked().GetBytes().size() > 64 * 1024 && Bytes.size() <= FCodec::MaxEncodedBytes,
		"large profile derived bound");
	Profile.reset();
	Kernel.Reset();
	Capture.Profile.reset();
	FUtilityDecisionCapture Loaded;
	Require(!FCodec::LoadScalar(Bytes, Loaded) && Encode(Loaded) == Bytes, "maximum count owned decode");
	Replay(Loaded);
	std::vector<std::byte> Assembled(Bytes.size());
	for (std::size_t Offset = 0; Offset < Bytes.size();)
	{
		std::size_t Count = 0;
		Require(!FCodec::WriteRange(Loaded, Offset, std::span{Assembled}.subspan(Offset,
			std::min<std::size_t>(3839, Bytes.size() - Offset)), Count), "large chunk");
		Offset += Count;
	}
	Require(Assembled == Bytes, "large chunk parity");
	std::vector<std::byte> Oversize(FCodec::MaxEncodedBytes + 1);
	Require(FCodec::LoadScalar(Oversize, Loaded).Status == EUtilityProfileStatus::CountLimit
		&& Encode(Loaded) == Bytes, "oversize artifact rollback");
	std::printf("Maximum-count cooked profile: %zu bytes; capture: %zu; bound: %zu\n",
		Loaded.Profile->GetCooked().GetBytes().size(), Bytes.size(), FCodec::MaxEncodedBytes);
}
void CheckSemanticValidation()
{
	const auto Capture = MakeCapture();
	auto Invalid = Capture;
	Invalid.TargetCount = 1;
	Invalid.Targets[0] = {{1, 1}, Capture.Tick, true, {}};
	auto RejectWriter = [&](const FUtilityDecisionCapture& Value, EUtilityProfileStatus Expected)
	{
		std::size_t Count = 987;
		std::vector<std::byte> Output(FCodec::MaxEncodedBytes, std::byte{0x77});
		const auto Before = Output;
		const std::size_t Attempts = Support::FFallibleAllocation::AllocationAttempts();
		Require(FCodec::Measure(Value, Count).Status == Expected && Count == 987, "semantic measure rollback");
		Require(FCodec::Write(Value, Output, Count).Status == Expected && Count == 987 && Output == Before,
			"semantic full writer rollback");
		Require(FCodec::WriteRange(Value, 0, std::span{Output}.first(17), Count).Status == Expected
			&& Count == 987 && Output == Before, "semantic range writer rollback");
		Require(Attempts == Support::FFallibleAllocation::AllocationAttempts(), "semantic preflight no allocations");
	};
	RejectWriter(Invalid, EUtilityProfileStatus::InvalidLayout);
	auto Valid = Invalid;
	Valid.Targets[0].Facts = Valid.Agent;
	const auto Bytes = Encode(Valid);
	auto RejectWire = [&](std::vector<std::byte> WireBytes, EUtilityProfileStatus Expected)
	{
		FUtilityDecisionCapture Output = Capture;
		Output.Tick = 987;
		const auto Before = Encode(Output);
		Require(FCodec::LoadScalar(WireBytes, Output).Status == Expected && Encode(Output) == Before,
			"semantic decoder rollback");
	};
	// Header and agent snapshot precede target key, expiry, validity, then its schema.
	constexpr std::size_t TargetSchemaOffset = 69 + (8 + 64 * 9) + 8 + 8 + 1;
	auto BadSchema = Bytes;
	std::fill_n(BadSchema.begin() + TargetSchemaOffset, 8, std::byte{0});
	RejectWire(BadSchema, EUtilityProfileStatus::InvalidLayout);
	FUtilityDecisionCapture Loaded;
	Require(!FCodec::LoadScalar(Bytes, Loaded), "inclusive live target accepted");
	Replay(Loaded);
	for (bool bInvalidFacts : {false, true})
	{
		auto Permissive = Invalid;
		Permissive.Targets[0].bHasValidFacts = !bInvalidFacts;
		Permissive.Targets[0].ValidThrough = bInvalidFacts ? Capture.Tick : Capture.Tick - 1;
		const auto Preserved = Encode(Permissive);
		Require(!FCodec::LoadScalar(Preserved, Loaded) && Encode(Loaded) == Preserved
			&& Loaded.Targets[0].Facts.GetSchemaFingerprint() == 0, "inactive target schema preserved");
		Replay(Loaded);
	}
	Invalid = Capture;
	Invalid.Result.Evaluation.Selection->Key.OptionId = 0xFFFFFFFE;
	RejectWriter(Invalid, EUtilityProfileStatus::InvalidOption);
	auto BadOption = Encode(Capture);
	constexpr std::size_t SelectedOptionOffset = 69 + (8 + 64 * 9) + 2;
	for (std::size_t Index = 0; Index < 4; ++Index)
	{
		BadOption[SelectedOptionOffset + Index] = Index == 0 ? std::byte{0xFE} : std::byte{0xFF};
	}
	RejectWire(BadOption, EUtilityProfileStatus::InvalidOption);
	Invalid = Capture;
	++Invalid.Result.Evaluation.Selection->Rank;
	RejectWriter(Invalid, EUtilityProfileStatus::InvalidSelection);
	Invalid = Capture;
	Invalid.Result.Evaluation.Status = EUtilityResultStatus::NoChoice;
	RejectWriter(Invalid, EUtilityProfileStatus::InvalidSelection);
	Invalid.Result = {};
	const auto NoChoice = Encode(Invalid);
	Require(!FCodec::LoadScalar(NoChoice, Loaded) && !Loaded.Result.Evaluation.Selection
		&& Loaded.Result.Evaluation.Status == EUtilityResultStatus::NoChoice, "no-choice codec status");
	Invalid.Result.Evaluation.Status = EUtilityResultStatus::InvalidRequest;
	RejectWriter(Invalid, EUtilityProfileStatus::InvalidSelection);

	FUtilityProfileFixture Fixture;
	Fixture.Options[0].CooldownTicks = 20;
	const auto Profile = Cook(Fixture);
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	Require(!Kernel.Prepare(Profile) && !Kernel.SetFacts(*Profile, Body, true)
		&& !Kernel.Evaluate(Evaluator, {}, 1, 0, 1, true, Result), "fallback semantic setup");
	Kernel.Complete(2);
	Require(!Kernel.Evaluate(Evaluator, {}, 2, 0, 2, true, Result, false, &Loaded)
		&& Loaded.Result.Evaluation.Selection->Key.OptionId == Fixture.Settings.FallbackOptionId,
		"fallback semantic capture");
	const auto Fallback = Encode(Loaded);
	Require(!FCodec::LoadScalar(Fallback, Loaded), "fallback selection accepted");
	Replay(Loaded);
}

void Malformed()
{
	CheckSemanticValidation();
	const auto Capture = MakeCapture();
	const auto Bytes = Encode(Capture);
	FUtilityDecisionCapture Out = Capture;
	Out.Tick = 987;
	for (std::size_t Length = 0; Length < Bytes.size(); ++Length)
	{
		Require(static_cast<bool>(FCodec::LoadScalar(std::span{Bytes}.first(Length), Out)) && Out.Tick == 987
			&& Out.Profile.get() == Capture.Profile.get(), "truncation rollback");
	}
	for (std::size_t Offset : {std::size_t{0}, std::size_t{4}, std::size_t{8}, std::size_t{12}, std::size_t{20},
		std::size_t{60}, std::size_t{61}, std::size_t{65}, std::size_t{69}, std::size_t{77}, std::size_t{653}, std::size_t{654}})
	{
		auto Invalid = Bytes;
		Invalid[Offset] = std::byte{0xFF};
		Require(static_cast<bool>(FCodec::LoadScalar(Invalid, Out)) && Out.Tick == 987, "malformed rollback");
	}
	auto Invalid = Bytes;
	Invalid.push_back(std::byte{0});
	Require(static_cast<bool>(FCodec::LoadScalar(Invalid, Out)) && Out.Tick == 987, "trailing bytes rollback");
	auto InvalidCapture = Capture;
	InvalidCapture.TargetCount = 5;
	std::size_t Count = 987;
	Require(FCodec::Measure(InvalidCapture, Count).Status == EUtilityProfileStatus::CountLimit && Count == 987,
		"measure rollback");
	std::array<std::byte, 17> Sentinel{};
	Sentinel.fill(std::byte{0x77});
	const auto Before = Sentinel;
	Require(FCodec::WriteRange(InvalidCapture, 0, Sentinel, Count).Status == EUtilityProfileStatus::CountLimit
		&& Count == 987 && Sentinel == Before, "invalid capture writer rollback");
}
void Faults()
{
	const auto Capture = MakeCapture();
	const auto Bytes = Encode(Capture);
	FUtilityDecisionCapture Loaded;
	const std::size_t Before = Support::FFallibleAllocation::AllocationAttempts();
	Require(!FCodec::LoadScalar(Bytes, Loaded), "load measurement");
	const std::size_t Count = Support::FFallibleAllocation::AllocationAttempts() - Before;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Loaded = Capture;
		Loaded.Tick = 987;
		FUtilityProfileError Error;
		{
			const Support::FAllocationFailureScope Failure(Index);
			Error = FCodec::LoadScalar(Bytes, Loaded);
		}
		Require(Error.Status == EUtilityProfileStatus::AllocationFailure && Loaded.Tick == 987
			&& Loaded.Profile.get() == Capture.Profile.get(), "load fault rollback");
		Require(!FCodec::LoadScalar(Bytes, Loaded) && Encode(Loaded) == Bytes, "load fault recovery");
	}
	Require(Count > 4, "mandatory allocation coverage");
}
void Allocations()
{
	auto Capture = MakeCapture();
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	Require(!Kernel.Prepare(Capture.Profile) && !Kernel.SetFacts(*Capture.Profile, Body, true), "hot setup");
	std::array<std::byte, FCodec::MaxEncodedBytes> Storage{};
	bProbe = true;
	const std::size_t Calibration = NewAttempts;
	void* Plain = ::operator new(17);
	void* Aligned = ::operator new(64, std::align_val_t{64});
	::operator delete(Plain);
	::operator delete(Aligned, std::align_val_t{64});
	bProbe = false;
	Require(NewAttempts == Calibration + 2, "calibrated allocator");
	const std::size_t NewBefore = NewAttempts;
	const std::size_t Before = Support::FFallibleAllocation::AllocationAttempts();
	bProbe = true;
	for (FUtilityTick Tick = 0; Tick < 100; ++Tick)
	{
		std::size_t Count = 0;
		Require(!Kernel.Evaluate(Evaluator, {}, Tick, Tick, Tick, true, Result, false, &Capture), "hot capture");
		Require(!FCodec::Measure(Capture, Count) && !FCodec::Write(Capture, Storage, Count), "hot full write");
		Require(!FCodec::WriteRange(Capture, Tick, std::span{Storage}.first(47), Count), "hot range write");
	}
	bProbe = false;
	Require(NewBefore == NewAttempts && Before == Support::FFallibleAllocation::AllocationAttempts(), "zero hot allocation");
}
}

int main(int Argc, char** Argv)
{
	if (Argc != 2) { return 1; }
	const std::string_view Case = Argv[1];
	if (Case == "kernel") { KernelCapture(); }
	else if (Case == "roundtrip") { RoundTrip(); }
	else if (Case == "bounds") { Bounds(); }
	else if (Case == "malformed") { Malformed(); }
	else if (Case == "faults") { Faults(); }
	else if (Case == "allocations") { Allocations(); }
	else { return 1; }
	return 0;
}
