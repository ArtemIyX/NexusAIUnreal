#pragma once

#include "BeliefRecastGraph.h"
#include "Perception/Beliefs/BeliefRecastStatus.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Delegates/Delegate.h"
#include "Math/Vector.h"

class ARecastNavMesh;
class ANavigationData;
class ULevel;
class UWorld;

namespace Nexus::Perception
{
class FBeliefRecastStorage final
{
public:
	FBeliefRecastStorage() noexcept = default;
	~FBeliefRecastStorage();

	[[nodiscard]] EBeliefRecastStatus Build(
		const FBeliefRecastRequest& Request, std::size_t Width, std::size_t Height) noexcept;
	[[nodiscard]] static EBeliefRecastStatus Measure(
		const FBeliefRecastRequest& Request, std::size_t& Width, std::size_t& Height, std::size_t& OutBytes) noexcept;
	[[nodiscard]] static ANavigationData* FindData(UWorld& World) noexcept;
	[[nodiscard]] bool CanAcquire(UWorld& World, std::uint64_t ExpectedRevision) const noexcept;

	TWeakObjectPtr<UWorld> BoundWorld;
	TWeakObjectPtr<ANavigationData> BoundData;
	RuntimeSupport::TShared<const FBeliefRecastGraph> Graph;

private:
#if WITH_RECAST
	void Invalidate() noexcept;
	void OnLevelChanged(ULevel* Level, UWorld* World) noexcept;
	[[nodiscard]] static bool HasCompleteEdges(
		const ARecastNavMesh& Mesh, const FBeliefRecastGraph& Graph, std::size_t Index) noexcept;
	[[nodiscard]] static bool IsCompleteSegment(
		const ARecastNavMesh& Mesh, const FVector& Start, const FVector& End) noexcept;
	[[nodiscard]] static FVector ToCentimetres(const Beliefs::FBeliefVector& PositionM) noexcept;

	FDelegateHandle NavRebuilt;
	FDelegateHandle LevelAdded;
	FDelegateHandle LevelRemoved;
	bool bIsInvalidated = false;
	[[nodiscard]] static std::size_t Project(const FBeliefRecastRequest& Request, const ARecastNavMesh& Mesh,
		FBeliefRecastGraph& Candidate, std::size_t Width) noexcept;
	static void Connect(const ARecastNavMesh& Mesh, FBeliefRecastGraph& Candidate, std::size_t Width) noexcept;
	static void ConnectPair(
		const ARecastNavMesh& Mesh, FBeliefRecastGraph& Candidate, std::size_t A, std::size_t B) noexcept;
#endif
};
}
