#pragma once

#include "Spatial/SpatialCookedQuery.h"
#include "Spatial/SpatialPreviewLabel.h"
#include "Spatial/SpatialQueryResult.h"
#include "Spatial/SpatialWorldQueryRequest.h"
#include "Spatial/SpatialWorldQueryTicket.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include <array>

class UNexusSpatialWorldSubsystem;

namespace Nexus::Spatial::Editor
{
class NEXUSAIEDITOR_API FSpatialEditorPreviewSession
{
public:
	~FSpatialEditorPreviewSession();

	FSpatialEditorPreviewSession() = default;
	FSpatialEditorPreviewSession(const FSpatialEditorPreviewSession&) = delete;
	FSpatialEditorPreviewSession& operator=(const FSpatialEditorPreviewSession&) = delete;

	[[nodiscard]] ESpatialStatus Begin(UNexusSpatialWorldSubsystem& Host,
		const FSpatialCookedQueryLease& Definition, const FSpatialWorldQueryRequest& Context);
	[[nodiscard]] ESpatialStatus BeginOverwatch(UNexusSpatialWorldSubsystem& Host, const FSpatialWorldQueryRequest& Context);
	[[nodiscard]] ESpatialStatus Advance();
	[[nodiscard]] ESpatialStatus Cancel();
	void Abandon();

	[[nodiscard]] bool IsPending() const { return Active.Ticket.IsValid(); }
	[[nodiscard]] bool IsPublishedOverwatch() const { return bIsPublishedOverwatch; }
	[[nodiscard]] std::uint64_t GetDefinitionRevision() const { return PublishedRevision; }
	[[nodiscard]] const FSpatialQueryResult& GetResult() const { return Published; }
	[[nodiscard]] std::span<const FSpatialPreviewDrawRecord> GetDrawRecords() const { return std::span{DrawRecords}.first(DrawCount); }
	[[nodiscard]] std::span<const FSpatialPreviewLabel> GetLabels() const { return std::span{Labels}.first(LabelCount); }

private:
	[[nodiscard]] ESpatialStatus Submit(UNexusSpatialWorldSubsystem& Host, const FSpatialWorldQueryRequest& Context,
		FSpatialCookedQueryLease Definition);
	void BuildDrawRecords();
	void BuildLabels();

	static constexpr std::size_t MaxDrawRecords = 1 + FSpatialOverwatchDefinition::MaxSamples + FSpatialQueryLimits::MaxCandidates
		+ FSpatialQueryDiagnostics::MaxRecordedRays + FSpatialQueryLimits::MaxResults;
	TWeakObjectPtr<UNexusSpatialWorldSubsystem> Owner;
	FSpatialCookedQueryLease ActiveDefinition;
	FSpatialWorldQueryTicket Active;
	FSpatialQueryResult Published;
	FSpatialPoint Origin;
	FSpatialPoint Target;
	std::array<FSpatialPoint, FSpatialOverwatchDefinition::MaxSamples> ObservationAims;
	std::size_t ObservationAimCount = 0;
	std::array<FSpatialPreviewDrawRecord, MaxDrawRecords> DrawRecords;
	static constexpr std::size_t MaxLabels = 8;
	std::array<FSpatialPreviewLabel, MaxLabels> Labels;
	std::size_t DrawCount = 0;
	std::size_t LabelCount = 0;
	std::uint64_t PublishedRevision = 0;
	ESpatialStatus Status = ESpatialStatus::Unavailable;
	bool bIsPublishedOverwatch = false;
	bool bIsSubmitting = false;
	bool bWasAbandoned = false;
};
}
