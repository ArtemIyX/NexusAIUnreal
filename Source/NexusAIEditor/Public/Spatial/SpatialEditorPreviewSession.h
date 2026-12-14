#pragma once

#include "AIRuntime/SpatialClientSession.h"
#include "Spatial/SpatialPreviewLabel.h"
#include <array>

namespace Nexus::Spatial::Editor
{
namespace Tests { struct FSpatialEditorPreviewTestAccess; }
class NEXUSAIEDITOR_API FSpatialEditorPreviewSession
{
public:
	~FSpatialEditorPreviewSession();
	FSpatialEditorPreviewSession() noexcept = default;
	FSpatialEditorPreviewSession(const FSpatialEditorPreviewSession&) = delete;
	FSpatialEditorPreviewSession& operator=(const FSpatialEditorPreviewSession&) = delete;

	[[nodiscard]] ESpatialStatus Begin(RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> Client,
		AIRuntime::FSpatialClientTileToken Tile, const AIRuntime::FSpatialRuntimeQueryRequest& Request);
	[[nodiscard]] ESpatialStatus Advance();
	[[nodiscard]] ESpatialStatus Cancel();
	void Abandon();
	[[nodiscard]] bool IsPending() const { return Active.Generation != 0; }
	[[nodiscard]] bool IsPublishedOverwatch() const { return bIsPublishedOverwatch; }
	[[nodiscard]] std::uint64_t GetDefinitionRevision() const { return PublishedRevision; }
	[[nodiscard]] AIRuntime::FSpatialClientArtifactLease GetResult() const { return Published; }
	[[nodiscard]] std::span<const FSpatialPreviewDrawRecord> GetDrawRecords() const { return std::span{DrawRecords}.first(DrawCount); }
	[[nodiscard]] std::span<const FSpatialPreviewLabel> GetLabels() const { return std::span{Labels}.first(LabelCount); }

private:
	friend struct Tests::FSpatialEditorPreviewTestAccess;
	void BuildDrawRecords();
	void BuildLabels();
	static constexpr std::size_t MaxDrawRecords = 281;
	static constexpr std::size_t MaxLabels = 8;
	RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> Client;
	AIRuntime::FSpatialClientQueryToken Active;
	AIRuntime::FSpatialClientArtifactLease Published;
	FSpatialPoint PendingOrigin{}, PendingTarget{}, Origin{}, Target{};
	std::array<FSpatialPoint, FSpatialOverwatchDefinition::MaxSamples> PendingAims{}, ObservationAims{};
	std::size_t PendingAimCount = 0, ObservationAimCount = 0;
	std::array<FSpatialPreviewDrawRecord, MaxDrawRecords> DrawRecords{};
	std::array<FSpatialPreviewLabel, MaxLabels> Labels{};
	std::size_t DrawCount = 0, LabelCount = 0;
	std::uint64_t PublishedRevision = 0;
	ESpatialStatus Status = ESpatialStatus::Unavailable;
	bool bIsPublishedOverwatch = false;
};
}
