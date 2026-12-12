#include "UtilityProfileFixture.h"
#include "Utility/UtilityRuntimeEvaluator.h"
#include "Utility/Prepared/UtilityPreparedProfile.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "../../../Source/NexusUtility/Private/Utility/UtilityRuntimeBindings.h"
#include "../../../Source/NexusUtility/Private/Utility/Data/Structs/UtilityPreparedData.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>

void RunPreparationDependencyTests();

namespace
{
using namespace Nexus::Utility;
using namespace Nexus::Utility::Tests;
namespace Support = Nexus::RuntimeSupport;

void Require(bool bPassed, const char* Message)
{
	if (!bPassed)
	{
		std::fprintf(stderr, "Runtime profile preparation failure: %s\n", Message);
		std::exit(EXIT_FAILURE);
	}
}

bool SameEvaluation(const FUtilityRuntimeProfile& First, const FUtilityRuntimeProfile& Second)
{
	const std::array<FUtilityFactSample, 2> Samples{{
		{11, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.25},
		{14, EUtilityFactType::Bool, EUtilityFactSource::OwnBody, 0.0}}};
	FUtilityFactSnapshot Facts;
	if (First.PrepareFacts(Samples, Facts))
	{
		return false;
	}
	FUtilityRuntimeEvaluator A{};
	FUtilityRuntimeEvaluator B{};
	FUtilityRuntimeResult X;
	FUtilityRuntimeResult Y;
	for (FUtilityTick Tick = 0; Tick < 8; ++Tick)
	{
		const FUtilityRuntimeInput Input{.Agent = &Facts, .Tick = Tick, .Seed = Tick};
		if (A.Evaluate(First, Input, X, true) || B.Evaluate(Second, Input, Y, true)
			|| X.Evaluation.Status != Y.Evaluation.Status || X.Target != Y.Target
			|| X.Evaluation.Selection.has_value() != Y.Evaluation.Selection.has_value())
		{
			return false;
		}
		if (X.Evaluation.Selection)
		{
			const auto& Left = *X.Evaluation.Selection;
			const auto& Right = *Y.Evaluation.Selection;
			if (Left.Key != Right.Key || Left.Rank != Right.Rank || Left.AdjustedScore != Right.AdjustedScore
				|| Left.Reason != Right.Reason)
			{
				return false;
			}
		}
		const auto RowsA = A.GetRows();
		const auto RowsB = B.GetRows();
		const auto DiagnosticsA = A.GetDiagnostics();
		const auto DiagnosticsB = B.GetDiagnostics();
		if (RowsA.size() != RowsB.size() || DiagnosticsA.size() != DiagnosticsB.size())
		{
			return false;
		}
		for (std::size_t Index = 0; Index < RowsA.size(); ++Index)
		{
			if (RowsA[Index].Key != RowsB[Index].Key || RowsA[Index].Target != RowsB[Index].Target
				|| RowsA[Index].Rejection != RowsB[Index].Rejection)
			{
				return false;
			}
		}
		for (std::size_t Index = 0; Index < DiagnosticsA.size(); ++Index)
		{
			const auto& Left = DiagnosticsA[Index];
			const auto& Right = DiagnosticsB[Index];
			if (Left.Key != Right.Key || Left.Disposition != Right.Disposition
				|| Left.Scores.has_value() != Right.Scores.has_value()
				|| (Left.Scores && (Left.Scores->Base != Right.Scores->Base
					|| Left.Scores->Adjusted != Right.Scores->Adjusted)))
			{
				return false;
			}
		}
	}
	return true;
}

void CheckStorage(const FUtilityRuntimeProfile& Profile)
{
	const auto& Cooked = Profile.GetCooked();
	const std::size_t CookedBytes = sizeof(FUtilityCookedProfile) + Cooked.GetFacts().size_bytes()
		+ Cooked.GetBuckets().size_bytes() + Cooked.GetOptions().size_bytes() + Cooked.GetBytes().size_bytes();
	Require(Cooked.GetPreparedStorageBytes() == CookedBytes, "cooked retained capacity");
	FUtilityRuntimeBindings Bindings;
	Require(!Bindings.PrepareLayout(Cooked.GetFacts()) && !Bindings.Bind(Cooked), "independent bindings");
	const std::size_t BeforeStatic = Bindings.GetPreparedStorageBytes();
	if (Profile.GetStaticEvaluator())
	{
		Bindings.PrepareStaticEvaluator(Cooked);
		const auto* Static = Bindings.GetStaticEvaluator();
		Require(Static != nullptr, "static preparation");
		const std::size_t ExpectedStatic = sizeof(FUtilityPreparedProfile) + sizeof(FUtilityPreparedData)
			+ Cooked.GetBuckets().size() * sizeof(FUtilityPreparedBucket)
			+ Cooked.GetOptions().size() * (sizeof(FUtilityPreparedCandidate) + sizeof(FUtilityIndex))
			+ sizeof(FUtilityPreparedConsideration)
			+ Cooked.GetOptions()[0].Considerations[0].Samples.size() * sizeof(FUtilityValue);
		Require(Static->GetPreparedStorageBytes() == ExpectedStatic, "static retained capacity");
		Require(Bindings.GetPreparedStorageBytes() - BeforeStatic == ExpectedStatic - sizeof(FUtilityPreparedProfile),
			"inline child counted once");
	}
	const std::size_t Expected = Support::SharedAllocationSize<FUtilityRuntimeProfile>()
		+ Support::SharedAllocationSize<FUtilityCookedProfile>() - sizeof(FUtilityCookedProfile)
		+ CookedBytes + Bindings.GetPreparedStorageBytes();
	Require(Profile.GetRetainedStorageBytes() == Expected, "complete retained ownership");
}

void CheckScalarLoad()
{
	FUtilityProfileFixture Fixture;
	FUtilityRuntimeProfileLease Existing;
	Require(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Existing), "scalar original");
	Fixture.Options[0].Weight = 0.625F;
	FUtilityRuntimeProfileLease Default;
	Require(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Default), "scalar reference");
	FUtilityRuntimeProfileLease Scalar;
	const std::size_t Before = Support::FFallibleAllocation::AllocationAttempts();
	Require(!FUtilityRuntimeProfile::LoadScalar(Default->GetCooked().GetBytes(), Scalar), "scalar preparation");
	const std::size_t Count = Support::FFallibleAllocation::AllocationAttempts() - Before;
	Require(!Scalar->GetStaticEvaluator() && SameEvaluation(*Default, *Scalar), "scalar exact outputs");
	Require(std::ranges::equal(Default->GetCooked().GetBytes(), Scalar->GetCooked().GetBytes())
		&& Default->GetCooked().GetRevision() == Scalar->GetCooked().GetRevision()
		&& Default->GetCooked().GetSchemaFingerprint() == Scalar->GetCooked().GetSchemaFingerprint(),
		"scalar canonical identity");
	CheckStorage(*Scalar);
	Require(Scalar->GetRetainedStorageBytes() < Default->GetRetainedStorageBytes(), "scalar storage saving");
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		FUtilityRuntimeProfileLease Published = Existing;
		FUtilityProfileError Error;
		{
			const Support::FAllocationFailureScope Failure(Index);
			Error = FUtilityRuntimeProfile::LoadScalar(Default->GetCooked().GetBytes(), Published);
		}
		Require(Error.Status == EUtilityProfileStatus::AllocationFailure && Published.get() == Existing.get()
			&& std::ranges::equal(Published->GetCooked().GetBytes(), Existing->GetCooked().GetBytes()),
			"scalar mandatory allocation rollback");
		Require(!FUtilityRuntimeProfile::LoadScalar(Default->GetCooked().GetBytes(), Published)
			&& Published->GetRetainedStorageBytes() == Scalar->GetRetainedStorageBytes()
			&& SameEvaluation(*Scalar, *Published), "scalar allocation recovery");
	}
	FUtilityRuntimeProfileLease Published = Existing;
	Require(FUtilityRuntimeProfile::LoadScalar({}, Published).Status == EUtilityProfileStatus::InvalidHeader
		&& Published.get() == Existing.get(), "invalid scalar bytes preserve output");
	Require(Count > 4, "scalar child allocation coverage");
	std::printf("LoadScalar: %zu mandatory allocation failures recovered\n", Count);
}

void CheckFaults(bool bLoad)
{
	FUtilityProfileFixture Fixture;
	FUtilityRuntimeProfileLease Original;
	Require(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Original), "original cook");
	const auto OriginalBytes = Original->GetCooked().GetBytes();
	Fixture.Options[0].Weight = 0.625F;
	FUtilityRuntimeProfileLease Replacement;
	Require(!FUtilityRuntimeProfile::Cook(Fixture.Definition(), Replacement), "replacement cook");
	FUtilityRuntimeProfileLease Scalar;
	Require(!FUtilityRuntimeProfile::LoadScalar(Replacement->GetCooked().GetBytes(), Scalar), "scalar load");
	const std::size_t ScalarBudget = Scalar->GetRetainedStorageBytes();
	Require(ScalarBudget < Replacement->GetRetainedStorageBytes(), "accelerator exceeds exact scalar budget");
	auto Prepare = [&](FUtilityRuntimeProfileLease& Out)
	{
		return bLoad ? FUtilityRuntimeProfile::Load(Replacement->GetCooked().GetBytes(), Out)
			: FUtilityRuntimeProfile::Cook(Fixture.Definition(), Out);
	};
	FUtilityRuntimeProfileLease Candidate;
	const std::size_t Before = Support::FFallibleAllocation::AllocationAttempts();
	Require(!Prepare(Candidate), "allocation measurement");
	const std::size_t Count = Support::FFallibleAllocation::AllocationAttempts() - Before;
	std::size_t Failed = 0;
	std::size_t Fallbacks = 0;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Candidate = Original;
		FUtilityProfileError Error;
		{
			const Support::FAllocationFailureScope Failure(Index);
			Error = Prepare(Candidate);
		}
		if (Error)
		{
			++Failed;
			Require(Error.Status == EUtilityProfileStatus::AllocationFailure && Candidate.get() == Original.get(),
				"failure preserves prior lease");
			Require(std::ranges::equal(OriginalBytes, Candidate->GetCooked().GetBytes()), "failure preserves bytes");
		}
		else
		{
			++Fallbacks;
			Require(!Candidate->GetStaticEvaluator(), "optional failure uses scalar");
			const std::size_t OriginalBudget = Candidate->GetRetainedStorageBytes();
			Require(ScalarBudget <= OriginalBudget, "scalar reload fits exact original fallback budget");
			Require(Replacement->GetRetainedStorageBytes() > OriginalBudget,
				"default reload cannot fit original fallback budget");
			Require(std::ranges::equal(Replacement->GetCooked().GetBytes(), Candidate->GetCooked().GetBytes()),
				"fallback canonical bytes");
			Require(SameEvaluation(*Replacement, *Candidate), "fallback exact scores and decisions");
			CheckStorage(*Candidate);
		}
		Require(!Prepare(Candidate) && SameEvaluation(*Replacement, *Candidate), "fault recovery");
		Require(ScalarBudget <= Candidate->GetRetainedStorageBytes(), "scalar retained lower bound");
	}
	Require(Failed > 4 && Fallbacks > 0, "mandatory child and optional failures covered");
	CheckStorage(*Replacement);
	// The lease and its sealed children contain no engine objects or thread-affine destructors.
	std::thread Releaser([Owned = std::move(Replacement)]() mutable { Owned.reset(); });
	Releaser.join();
	std::printf("%s: %zu allocations, %zu rollback failures, %zu scalar fallbacks\n",
		bLoad ? "Load" : "Cook", Count, Failed, Fallbacks);
}
}

int main()
{
	static_assert(noexcept(FUtilityRuntimeProfile::Cook({}, std::declval<FUtilityRuntimeProfileLease&>())));
	static_assert(noexcept(FUtilityRuntimeProfile::Load({}, std::declval<FUtilityRuntimeProfileLease&>())));
	static_assert(noexcept(FUtilityRuntimeProfile::LoadScalar({}, std::declval<FUtilityRuntimeProfileLease&>())));
	RunPreparationDependencyTests();
	CheckScalarLoad();
	CheckFaults(false);
	CheckFaults(true);
	return 0;
}
