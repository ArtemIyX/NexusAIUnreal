#pragma once

#include "Beliefs/BeliefNavigationSnapshot.h"
#include "Perception/Beliefs/BeliefRecastStatus.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Delegates/Delegate.h"
#include "Math/Vector.h"

class ARecastNavMesh;
class ANavigationData;
class ULevel;
class UWorld;

namespace Nexus::Perception
{
struct FBeliefRecastRequest;
// This owner and all native validity checks stay on the game thread. Snapshot owns only copied portable data.
class FBeliefRecastStorage final
{
public:
	FBeliefRecastStorage() noexcept = default;
	~FBeliefRecastStorage();
	[[nodiscard]] EBeliefRecastStatus Build(const FBeliefRecastRequest&, std::size_t Width, std::size_t Height) noexcept;
	[[nodiscard]] static EBeliefRecastStatus Measure(const FBeliefRecastRequest&, std::size_t& Width, std::size_t& Height, std::size_t& OutBytes) noexcept;
	[[nodiscard]] static ANavigationData* FindData(UWorld& World) noexcept;
	[[nodiscard]] bool CanAcquire(UWorld& World, std::uint64_t ExpectedRevision) const noexcept;
	Beliefs::FBeliefNavigationLease Snapshot;
private:
	RuntimeSupport::FBuffer<Beliefs::FBeliefNavigationCell> Cells;
	RuntimeSupport::FBuffer<std::uint64_t> NativeRefs;
	TWeakObjectPtr<UWorld> BoundWorld;
	TWeakObjectPtr<ANavigationData> BoundData;
#if WITH_RECAST
	void Invalidate() noexcept;
	void OnLevelChanged(ULevel* Level, UWorld* World) noexcept;
	[[nodiscard]] bool HasCompleteEdges(const ARecastNavMesh&, std::size_t Index) const noexcept;
	[[nodiscard]] static bool IsCompleteSegment(const ARecastNavMesh&, const FVector& Start, const FVector& End) noexcept;
	[[nodiscard]] static FVector ToCentimetres(const Beliefs::FBeliefVector&) noexcept;
	[[nodiscard]] std::size_t Project(const FBeliefRecastRequest&, const ARecastNavMesh&, std::size_t Width) noexcept;
	void Connect(const ARecastNavMesh&, std::size_t Width) noexcept;
	void ConnectPair(const ARecastNavMesh&, std::size_t A, std::size_t B) noexcept;
	FDelegateHandle NavRebuilt;
	FDelegateHandle LevelAdded;
	FDelegateHandle LevelRemoved;
	bool bIsInvalidated = false;
#endif
};
}
