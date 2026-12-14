#include "Spatial/SpatialEditorPreviewSession.h"
#include <algorithm>

namespace Nexus::Spatial::Editor
{
class FSpatialPreviewReason
{
public:
	[[nodiscard]] static const TCHAR* Text(ESpatialQueryDisposition Disposition);
};

const TCHAR* FSpatialPreviewReason::Text(ESpatialQueryDisposition Disposition)
{
	switch (Disposition)
	{
	case ESpatialQueryDisposition::Excluded:
		return TEXT("Excluded");
	case ESpatialQueryDisposition::OutsideRadius:
		return TEXT("Outside search radius");
	case ESpatialQueryDisposition::BelowCoverage:
		return TEXT("Insufficient directional cover");
	case ESpatialQueryDisposition::BelowVisibility:
		return TEXT("Insufficient sample visibility");
	case ESpatialQueryDisposition::MissingPeek:
		return TEXT("No baked firing pose");
	case ESpatialQueryDisposition::ProjectionRejected:
		return TEXT("Navigation projection rejected");
	case ESpatialQueryDisposition::DuplicatePosition:
		return TEXT("Duplicate projected position");
	case ESpatialQueryDisposition::Unreachable:
		return TEXT("Unreachable");
	case ESpatialQueryDisposition::PathLimit:
		return TEXT("Path exceeds limit");
	case ESpatialQueryDisposition::GeometryRejected:
		return TEXT("Invalid pose geometry");
	case ESpatialQueryDisposition::ClearanceBlocked:
		return TEXT("Body clearance blocked");
	case ESpatialQueryDisposition::ShelterFailed:
		return TEXT("Shelter probe failed");
	case ESpatialQueryDisposition::FiringPoseBlocked:
		return TEXT("Firing pose blocked");
	case ESpatialQueryDisposition::BoundPruned:
		return TEXT("Score bound below selection");
	case ESpatialQueryDisposition::Pending:
	case ESpatialQueryDisposition::Ranked:
	case ESpatialQueryDisposition::Selected:
		return nullptr;
	}
	return nullptr;
}

void FSpatialEditorPreviewSession::BuildLabels()
{
	LabelCount = 0;
	constexpr std::size_t MaxScoreLabels = 3;
	for (const FSpatialPreviewDrawRecord& Record : GetDrawRecords())
	{
		if (Record.Kind == ESpatialPreviewDrawKind::Candidate && Record.Disposition == ESpatialQueryDisposition::Selected)
		{
			Labels[LabelCount++] = {Record, bIsPublishedOverwatch
				? FString::Printf(TEXT("Visible %.0f%% | Path cost %.3f"), Record.Score * 100.0, Record.PathCost)
				: FString::Printf(TEXT("Selected | score %.3f"), Record.Score)};
			if (LabelCount == MaxScoreLabels)
			{
				break;
			}
		}
	}
	std::array<ESpatialQueryDisposition, MaxLabels> Seen;
	std::size_t SeenCount = 0;
	for (const FSpatialPreviewDrawRecord& Record : GetDrawRecords())
	{
		if (LabelCount == Labels.size())
		{
			break;
		}
		if (Record.Kind != ESpatialPreviewDrawKind::Candidate)
		{
			continue;
		}
		const TCHAR* Reason = FSpatialPreviewReason::Text(Record.Disposition);
		const std::span<const ESpatialQueryDisposition> Previous = std::span{Seen}.first(SeenCount);
		if (Reason && std::ranges::find(Previous, Record.Disposition) == Previous.end())
		{
			Seen[SeenCount++] = Record.Disposition;
			Labels[LabelCount++] = {Record, Reason};
		}
	}
}
}
