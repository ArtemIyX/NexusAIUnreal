#pragma once

#include "GoapReferenceNode.h"

#include "Goap/Data/Structs/GoapRequest.h"
#include "Goap/Data/Structs/GoapResult.h"

#include <map>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::GOAP::Tests
{
class FGoapReferenceSearch
{
public:
	// Reference for valid requests with sufficient workspace.
	[[nodiscard]] static FGoapResult Plan(const FGoapRequest& Request, std::span<FGoapActionId> Output);

private:
	using FKey = std::pair<FGoapFactMask, std::size_t>;
	using FPriority = std::tuple<FGoapPlanCost, std::size_t, std::size_t>;

	FGoapReferenceSearch(const FGoapRequest& InRequest, std::span<FGoapActionId> InOutput);
	void Admit(const FGoapReferenceNode& Node);
	[[nodiscard]] FGoapResult Run();
	[[nodiscard]] bool Expand(std::size_t Index);
	[[nodiscard]] bool TryAdmit(const FGoapReferenceNode& Node);
	void Publish(std::size_t Index);

	const FGoapRequest& Request;
	std::span<FGoapActionId> Output;
	std::vector<FGoapReferenceNode> Nodes;
	std::map<FKey, std::size_t> Best;
	std::set<FPriority> Open;
	FGoapResult Result;
};
}

#endif
