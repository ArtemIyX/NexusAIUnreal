#pragma once

#include "Htn/Data/Structs/HtnDomainDefinition.h"
#include "Htn/Data/Structs/HtnRequest.h"
#include "Htn/Data/Structs/HtnResult.h"

#include <vector>

namespace Nexus::HTN::Tests
{
class FHtnBenchmarkWorkload
{
public:
	static FHtnBenchmarkWorkload MakeImmediate();
	static FHtnBenchmarkWorkload MakeSearchArea();
	static FHtnBenchmarkWorkload MakeDeep();
	static FHtnBenchmarkWorkload MakeRejectedGuards();
	static FHtnBenchmarkWorkload MakeBacktracking();
	static FHtnBenchmarkWorkload MakeBudget();
	static FHtnBenchmarkWorkload MakeWide(const char* Label, FHtnIndex Width, FHtnIndex FirstMatch, bool bHasRollback);
	[[nodiscard]] FHtnDomainDefinition Definition() const;
	[[nodiscard]] bool ValidateResult(const FHtnResult& Result) const;

	const char* Label;
	FHtnRequest Request{{EHtnTaskKind::Compound, 0}, 0, {}};
	std::vector<FHtnPrimitive> Primitives;
	std::vector<FHtnCompound> Compounds;
	std::vector<FHtnMethod> Methods;
	std::vector<FHtnTaskRef> Subtasks;

private:
	explicit FHtnBenchmarkWorkload(const char* InLabel);
	static FHtnTaskRef Primitive(FHtnTaskId Index);
	static FHtnTaskRef Compound(FHtnTaskId Index);

	FHtnFactMask AllowedFacts = 0;
	EHtnStatus ExpectedStatus = EHtnStatus::Found;
	FHtnFactMask ExpectedFacts = 0;
	std::size_t ExpectedSteps = 0;
};
}
