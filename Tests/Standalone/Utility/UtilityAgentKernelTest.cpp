#include "Utility/UtilityAgentKernel.h"
#include "UtilityProfileFixture.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>
#include <type_traits>
#if defined(_MSC_VER)
#include <malloc.h>
#endif

namespace
{
thread_local bool bProbe = false;
thread_local std::size_t NewAttempts = 0;
void Count() noexcept { if (bProbe) { ++NewAttempts; } }
void* Allocate(std::size_t Bytes)
{
	Count();
	void* Memory = std::malloc(Bytes == 0 ? 1 : Bytes);
	if (!Memory) { std::abort(); }
	return Memory;
}
}
void* operator new(std::size_t Bytes) { return Allocate(Bytes); }
void* operator new[](std::size_t Bytes) { return Allocate(Bytes); }
void operator delete(void* Memory) noexcept { std::free(Memory); }
void operator delete[](void* Memory) noexcept { std::free(Memory); }
void operator delete(void* Memory, std::size_t) noexcept { std::free(Memory); }
void operator delete[](void* Memory, std::size_t) noexcept { std::free(Memory); }
void* operator new(std::size_t Bytes, std::align_val_t Alignment)
{
	Count();
#if defined(_MSC_VER)
	void* Memory = _aligned_malloc(Bytes == 0 ? 1 : Bytes, static_cast<std::size_t>(Alignment));
#else
	const auto Align = static_cast<std::size_t>(Alignment);
	void* Memory = std::aligned_alloc(Align, ((Bytes == 0 ? 1 : Bytes) + Align - 1) / Align * Align);
#endif
	if (!Memory) { std::abort(); }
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
#define REQUIRE(Expression) do { if (!(Expression)) { std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #Expression); return false; } } while (false)
struct FUtilityAgentKernelTestAccess
{
	static void Exhaust(FUtilityAgentKernel& Kernel) noexcept
	{
		Kernel.Observation.EvaluationCount = (std::numeric_limits<std::uint64_t>::max)();
	}
};
static_assert(std::is_nothrow_copy_constructible_v<FUtilityAgentKernel>);
static_assert(std::is_nothrow_move_constructible_v<FUtilityAgentKernel>);
static_assert(std::is_nothrow_move_assignable_v<FUtilityAgentKernel>);
constexpr std::array<FUtilityFactSample, 2> Body{{{11, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25},
	{14, EUtilityFactType::Bool, EUtilityFactSource::OwnBody, 0.0}}};
bool Cook(const FUtilityProfileFixture& Fixture, FUtilityRuntimeProfileLease& Out)
{
	return !FUtilityRuntimeProfile::Cook(Fixture.Definition(), Out);
}
bool Evaluate(FUtilityAgentKernel& Kernel, FUtilityRuntimeEvaluator& Evaluator,
	const FUtilityRuntimeProfileLease& Preferred, FUtilityTick Tick, FUtilityRuntimeResult& Out)
{
	return !Kernel.Evaluate(Evaluator, Preferred, Tick, Tick ^ 1, Tick, Kernel.HasWake(Tick, Preferred), Out, true);
}
bool Same(const FUtilityAgentObservation& A, const FUtilityAgentObservation& B)
{
	return A.Choice == B.Choice && A.LastEnter == B.LastEnter && A.LastExit == B.LastExit
		&& A.EnterCount == B.EnterCount && A.ExitCount == B.ExitCount && A.EvaluationCount == B.EvaluationCount
		&& A.LastEvaluation == B.LastEvaluation && A.FirstEligible == B.FirstEligible
		&& A.LastWakeDelay == B.LastWakeDelay && A.bLastEvaluationWoke == B.bLastEvaluationWoke;
}
bool Preparation()
{
	FUtilityProfileFixture Fixture;
	FUtilityRuntimeProfileLease Profile;
	REQUIRE(Cook(Fixture, Profile));
	FUtilityAgentKernel Kernel;
	REQUIRE(!Kernel.Prepare(Profile) && !Kernel.SetFacts(*Profile, Body, true));
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 0, Result) && Result.Evaluation.Selection->Key.OptionId == 75);
	const auto Before = Kernel.ReadObservation();
	const std::array<std::uint32_t, 2> Duplicate{501, 501};
	const std::array<std::uint32_t, 1> Missing{501};
	REQUIRE(Kernel.Prepare(Profile, Duplicate).Status == EUtilityProfileStatus::InvalidOption);
	REQUIRE(Kernel.Prepare(Profile, Missing).Status == EUtilityProfileStatus::InvalidOption);
	REQUIRE(Kernel.Prepare({}).Status == EUtilityProfileStatus::InvalidLayout);
	REQUIRE(Same(Kernel.ReadObservation(), Before) && Kernel.GetActiveProfile().get() == Profile.get());
	REQUIRE(!Kernel.HasWake(1, {}) && !Kernel.HasWake(1, {}));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 1, Result));
	REQUIRE(Kernel.ReadObservation().EnterCount == 1 && Kernel.ReadObservation().Choice.Entered == 0);
	Kernel.Wake();
	REQUIRE(!Kernel.Evaluate(Evaluator, {}, 5, 5 ^ 1, 2, true, Result));
	REQUIRE(Kernel.ReadObservation().LastWakeDelay == 3 && Kernel.ReadObservation().FirstEligible == 2);
	Kernel.Reset();
	REQUIRE(!Kernel.GetActiveProfile() && Kernel.ReadObservation().EvaluationCount == 0);
	return true;
}

bool Revisions()
{
	FUtilityProfileFixture Fixture;
	FUtilityRuntimeProfileLease Original;
	REQUIRE(Cook(Fixture, Original));
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	REQUIRE(!Kernel.Prepare(Original) && !Kernel.SetFacts(*Original, Body, true));
	REQUIRE(Evaluate(Kernel, Evaluator, Original, 1, Result));
	auto RemovedFixture = Fixture;
	RemovedFixture.Facts[0].Type = EUtilityFactType::Int32;
	RemovedFixture.Facts[0].Unit = EUtilityFactUnit::Unitless;
	RemovedFixture.Facts[0].DefaultValue = 0.0;
	RemovedFixture.Options[0].Clauses[1].Operand = 0.0;
	RemovedFixture.Options[0].Id = 76;
	FUtilityRuntimeProfileLease Removed;
	REQUIRE(Cook(RemovedFixture, Removed));
	FUtilityAgentKernel Suppressed = Kernel;
	REQUIRE(Suppressed.HasWake(2, Removed));
	REQUIRE(Evaluate(Suppressed, Evaluator, Removed, 2, Result));
	REQUIRE(Suppressed.GetActiveProfile().get() == Original.get() && !Suppressed.HasWake(3, Removed));
	REQUIRE(!Suppressed.HasWake(3, {}) && !Suppressed.HasWake(4, {}));
	Fixture.Facts[0].Type = EUtilityFactType::Int32;
	Fixture.Facts[0].Unit = EUtilityFactUnit::Unitless;
	Fixture.Facts[0].DefaultValue = 0.0;
	Fixture.Options[0].Clauses[1].Operand = 0.0;
	FUtilityRuntimeProfileLease Replacement;
	REQUIRE(Cook(Fixture, Replacement));
	REQUIRE(Evaluate(Kernel, Evaluator, Replacement, 2, Result));
	REQUIRE(Kernel.GetActiveProfile().get() == Original.get());
	const std::array<FUtilityFactSample, 2> Changed{{{11, EUtilityFactType::Int32, EUtilityFactSource::OwnBody, 0.0}, Body[1]}};
	REQUIRE(!Kernel.SetFacts(*Replacement, Changed, true));
	REQUIRE(Evaluate(Kernel, Evaluator, Replacement, 3, Result));
	REQUIRE(Kernel.GetActiveProfile().get() == Replacement.get() && Kernel.ReadObservation().Choice.Entered == 1);
	Fixture.Options[0].HfsmStateId = 777;
	FUtilityRuntimeProfileLease Unsupported;
	REQUIRE(Cook(Fixture, Unsupported) && !Kernel.CanUse(*Unsupported));
	REQUIRE(Kernel.SelectInputProfile(Unsupported).get() == Replacement.get());
	REQUIRE(Evaluate(Kernel, Evaluator, Unsupported, 4, Result));
	REQUIRE(Kernel.GetActiveProfile().get() == Replacement.get() && !Kernel.HasWake(5, Unsupported));
	REQUIRE(!Kernel.HasWake(5, {}) && !Kernel.HasWake(6, {}));
	return true;
}

FUtilityProfileFixture TargetFixture()
{
	FUtilityProfileFixture Fixture;
	Fixture.Facts[0].Source = EUtilityFactSource::SanitizedTarget;
	Fixture.Options[0].Target = EUtilityTargetBinding::SanitizedTarget;
	return Fixture;
}
bool Targets()
{
	auto Fixture = TargetFixture();
	FUtilityRuntimeProfileLease Profile;
	REQUIRE(Cook(Fixture, Profile));
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	REQUIRE(!Kernel.Prepare(Profile) && !Kernel.SetFacts(*Profile, std::span{Body}.subspan(1), true));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 1, Result) && Result.Evaluation.Selection->Key.OptionId == 99);
	const std::array<FUtilityFactSample, 1> Fact{{{11, EUtilityFactType::Float32, EUtilityFactSource::SanitizedTarget, 0.25}}};
	std::array<FUtilityTargetSample, 6> Frame{};
	for (std::size_t Index = 0; Index < Frame.size(); ++Index)
	{
		Frame[Index] = {{static_cast<FUtilitySubjectId>(6 - Index), 1}, 10, 0.5F, Fact};
	}
	REQUIRE(!Kernel.SetTargets(*Profile, 1, Frame));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 2, Result));
	REQUIRE(Result.Target == (FUtilityTargetKey{1, 1}) && Evaluator.GetRows().size() == 5);
	REQUIRE(!Kernel.IsTargetLost(10) && Kernel.IsTargetLost(11));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 10, Result) && Result.Target.Subject == 1);
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 11, Result) && Result.Evaluation.Selection->Key.OptionId == 99);
	REQUIRE(!Kernel.SetTargets(*Profile, 2, {}));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 12, Result) && Result.Target.Subject == 0);
	bool SawEmpty = false;
	for (const auto& Row : Evaluator.GetRows()) { SawEmpty |= Row.Rejection == EUtilityRejection::NoTarget; }
	REQUIRE(SawEmpty);
	Frame[0].Priority = (std::numeric_limits<float>::quiet_NaN)();
	REQUIRE(Kernel.SetTargets(*Profile, 3, Frame).Status == EUtilityProfileStatus::InvalidFact);
	Frame[0].Priority = 0.9F;
	Frame[0].ValidThrough = 20;
	REQUIRE(!Kernel.SetTargets(*Profile, 3, Frame));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 13, Result) && Result.Target.Subject == 6);
	return true;
}

bool History()
{
	auto Fixture = TargetFixture();
	FUtilityRuntimeProfileLease Profile;
	REQUIRE(Cook(Fixture, Profile));
	FUtilityAgentKernel Kernel;
	REQUIRE(!Kernel.Prepare(Profile));
	const std::array<FUtilityFactSample, 1> Fact{{{11, EUtilityFactType::Float32, EUtilityFactSource::SanitizedTarget, 0.25}}};
	for (std::uint32_t Subject = 1; Subject <= FUtilityAgentKernel::MaxSubjects; ++Subject)
	{
		const FUtilityTargetSample Target{{Subject, 1}, 1000, 0.5F, Fact};
		REQUIRE(!Kernel.SetTargets(*Profile, Subject, std::span{&Target, 1}));
	}
	FUtilityTargetSample Target{{257, 1}, 1000, 0.5F, Fact};
	REQUIRE(Kernel.SetTargets(*Profile, 257, std::span{&Target, 1}).Status == EUtilityProfileStatus::CountLimit);
	Target.Key = {256, 2};
	REQUIRE(!Kernel.SetTargets(*Profile, 257, std::span{&Target, 1}));
	Target.Key.Generation = 1;
	REQUIRE(Kernel.SetTargets(*Profile, 258, std::span{&Target, 1}).Status == EUtilityProfileStatus::InvalidFact);
	REQUIRE(!Kernel.SetTargets(*Profile, 258, {}));
	REQUIRE(Kernel.SetTargets(*Profile, 259, std::span{&Target, 1}).Status == EUtilityProfileStatus::InvalidFact);
	Target.Key.Generation = 2;
	REQUIRE(!Kernel.SetTargets(*Profile, 259, std::span{&Target, 1}));
	return true;
}

bool Cooldowns()
{
	FUtilityProfileFixture Fixture;
	Fixture.Options[0].CooldownTicks = 5;
	FUtilityRuntimeProfileLease Profile;
	REQUIRE(Cook(Fixture, Profile));
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	REQUIRE(!Kernel.Prepare(Profile) && !Kernel.SetFacts(*Profile, Body, true));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 1, Result) && Result.Evaluation.Selection->Key.OptionId == 75);
	Kernel.Complete(2);
	REQUIRE(Kernel.GetCooldowns().size() == 1 && Kernel.GetCooldowns()[0].Until == 7);
	Kernel.Complete(2);
	REQUIRE(Kernel.GetCooldowns().size() == 1);
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 2, Result) && Result.Evaluation.Selection->Key.OptionId == 99);
	const auto BeforeReselect = Kernel.ReadObservation();
	Kernel.Complete(3);
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 3, Result) && Result.Evaluation.Selection->Key.OptionId == 99);
	REQUIRE(Kernel.ReadObservation().EnterCount == BeforeReselect.EnterCount + 1
		&& Kernel.ReadObservation().ExitCount == BeforeReselect.ExitCount + 1
		&& Kernel.ReadObservation().LastExit == BeforeReselect.Choice && Kernel.ReadObservation().Choice.Entered == 3);
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 6, Result) && Result.Evaluation.Selection->Key.OptionId == 99);
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 7, Result) && Result.Evaluation.Selection->Key.OptionId == 75);
	REQUIRE(Kernel.ReadObservation().EnterCount == 4 && Kernel.ReadObservation().ExitCount == 3);
	const auto Maximum = (std::numeric_limits<FUtilityTick>::max)();
	Kernel.Complete(Maximum - 2);
	REQUIRE(Kernel.GetCooldowns()[0].Until == Maximum);
	REQUIRE(Evaluate(Kernel, Evaluator, {}, Maximum - 1, Result) && Result.Evaluation.Selection->Key.OptionId == 99);
	REQUIRE(Evaluate(Kernel, Evaluator, {}, Maximum, Result) && Result.Evaluation.Selection->Key.OptionId == 75);
	return true;
}

bool Rollback()
{
	FUtilityProfileFixture Fixture;
	Fixture.Options[0].CooldownTicks = 5;
	FUtilityRuntimeProfileLease Profile;
	REQUIRE(Cook(Fixture, Profile));
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	REQUIRE(!Kernel.Prepare(Profile) && !Kernel.SetFacts(*Profile, Body, true));
	REQUIRE(Evaluate(Kernel, Evaluator, {}, 1, Result));
	Kernel.Complete(2);
	FUtilityAgentKernelTestAccess::Exhaust(Kernel);
	const auto Before = Kernel.ReadObservation();
	const auto Active = Kernel.GetActiveProfile();
	const bool bWoke = Kernel.HasWake(7, {});
	const auto RetainedRows = Evaluator.GetRows();
	const auto RetainedDiagnostics = Evaluator.GetDiagnostics();
	REQUIRE(!RetainedRows.empty() && RetainedRows[0].Key.OptionId == 75 && !RetainedDiagnostics.empty());
	const auto EvaluatorAddress = reinterpret_cast<std::uintptr_t>(&Evaluator);
	const auto RowAddress = reinterpret_cast<std::uintptr_t>(RetainedRows.data());
	REQUIRE(RowAddress >= EvaluatorAddress && RowAddress < EvaluatorAddress + sizeof(Evaluator));
	const auto RowBytes = std::as_bytes(RetainedRows);
	const auto DiagnosticBytes = std::as_bytes(RetainedDiagnostics);
	std::array<std::byte, sizeof(FUtilityRuntimeRow) * FUtilityRuntimeEvaluator::MaxRows> Rows{};
	std::array<std::byte, sizeof(FUtilityCandidateDiagnostic) * FUtilityRuntimeEvaluator::MaxRows> Diagnostics{};
	std::ranges::copy(RowBytes, Rows.begin());
	std::ranges::copy(DiagnosticBytes, Diagnostics.begin());
	Result.Target = {123, 123};
	REQUIRE(Kernel.Evaluate(Evaluator, {}, 7, 7, 2, true, Result, true).Status == EUtilityProfileStatus::CountLimit);
	REQUIRE(Same(Kernel.ReadObservation(), Before) && Kernel.GetActiveProfile().get() == Active.get());
	REQUIRE(Kernel.GetCooldowns().size() == 1 && Kernel.GetCooldowns()[0].Until == 7 && Kernel.HasWake(7, {}) == bWoke);
	REQUIRE(Result.Target == (FUtilityTargetKey{123, 123}));
	REQUIRE(Evaluator.GetRows().size_bytes() == RowBytes.size() && Evaluator.GetDiagnostics().size_bytes() == DiagnosticBytes.size());
	REQUIRE(std::memcmp(RetainedRows.data(), Rows.data(), RowBytes.size()) == 0);
	REQUIRE(std::memcmp(RetainedDiagnostics.data(), Diagnostics.data(), DiagnosticBytes.size()) == 0);
	return true;
}

bool Allocations()
{
	FUtilityProfileFixture Fixture;
	FUtilityRuntimeProfileLease First;
	REQUIRE(Cook(Fixture, First));
	Fixture.Facts[0].Type = EUtilityFactType::Int32;
	Fixture.Facts[0].Unit = EUtilityFactUnit::Unitless;
	Fixture.Facts[0].DefaultValue = 0.0;
	Fixture.Options[0].Clauses[1].Operand = 0.0;
	FUtilityRuntimeProfileLease Second;
	REQUIRE(Cook(Fixture, Second));
	const std::array<FUtilityFactSample, 2> Changed{{{11, EUtilityFactType::Int32, EUtilityFactSource::OwnBody, 0.0}, Body[1]}};
	bProbe = true;
	NewAttempts = 0;
	void* Probe = ::operator new(17);
	void* Aligned = ::operator new(64, std::align_val_t{64});
	::operator delete(Probe);
	::operator delete(Aligned, std::align_val_t{64});
	bProbe = false;
	REQUIRE(NewAttempts == 2);
	FUtilityAgentKernel Kernel;
	FUtilityRuntimeEvaluator Evaluator{};
	FUtilityRuntimeResult Result;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	NewAttempts = 0;
	bProbe = true;
	bool Passed = true;
	{
		const RuntimeSupport::FAllocationFailureScope Failure(0);
		for (std::uint64_t Index = 1; Index <= 100; ++Index)
		{
			Kernel.Reset();
			Passed = Passed && !Kernel.Prepare(First) && !Kernel.SetFacts(*First, Body, true)
				&& Evaluate(Kernel, Evaluator, First, Index * 4, Result)
				&& !Kernel.SetFacts(*Second, Changed, true)
				&& Evaluate(Kernel, Evaluator, Second, Index * 4 + 1, Result)
				&& !Kernel.SetFacts(*First, Body, true)
				&& Evaluate(Kernel, Evaluator, First, Index * 4 + 2, Result);
			Kernel.Wake();
			Kernel.Complete(Index * 4 + 3);
		}
	}
	bProbe = false;
	REQUIRE(Passed && NewAttempts == 0 && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before);
	return true;
}
}

int main(int Argc, char** Argv)
{
	using namespace Nexus::Utility::Tests;
	if (Argc != 2) { return 1; }
	const std::string_view Case = Argv[1];
	const bool Passed = Case == "preparation" ? Preparation() : Case == "revisions" ? Revisions()
		: Case == "targets" ? Targets() : Case == "history" ? History()
		: Case == "cooldowns" ? Cooldowns() : Case == "rollback" ? Rollback()
		: Case == "allocations" ? Allocations() : false;
	return Passed ? 0 : 1;
}
