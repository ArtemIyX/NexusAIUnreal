#include "Spatial/SpatialEditorPreviewSession.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "Templates/UnrealTemplate.h"

namespace Nexus::Spatial::Editor
{
class FSpatialPreviewCoordinates
{
public:
	[[nodiscard]] static FVector ToCentimeters(const FSpatialPoint& Point)
	{
		return FVector(Point.X, Point.Y, Point.Z) * FSpatialUnrealCoordinates::CentimetersPerMetre;
	}
};

FSpatialEditorPreviewSession::~FSpatialEditorPreviewSession()
{
	Abandon();
}

ESpatialStatus FSpatialEditorPreviewSession::Begin(UNexusSpatialWorldSubsystem& Host,
	const FSpatialCookedQueryLease& Definition, const FSpatialWorldQueryRequest& Context)
{
	if (!IsInGameThread() || !IsValid(&Host) || !Definition)
	{
		return ESpatialStatus::InvalidInput;
	}
	if (IsPending() || bIsSubmitting)
	{
		return ESpatialStatus::Capacity;
	}
	const TGuardValue<bool> Submitting(bIsSubmitting, true);
	bWasAbandoned = false;
	FSpatialCookedQueryLease PinnedDefinition = Definition;
	FSpatialWorldQueryRequest Request = Context;
	Request.Definition = PinnedDefinition->GetDefinition();
	Request.bCollectDiagnostics = true;
	const TWeakObjectPtr<UNexusSpatialWorldSubsystem> CandidateOwner(&Host);
	FSpatialWorldQueryTicket Candidate;
	const ESpatialStatus Submitted = Host.SubmitQuery(Request, Candidate);
	UNexusSpatialWorldSubsystem* CurrentHost = CandidateOwner.Get();
	if (bWasAbandoned || !CurrentHost)
	{
		if (CurrentHost && Submitted == ESpatialStatus::Pending)
		{
			const ESpatialStatus Discarded = CurrentHost->DiscardEditorQuery(Candidate);
			return Discarded == ESpatialStatus::Ready ? Status : Discarded;
		}
		return CurrentHost ? Status : ESpatialStatus::StaleRevision;
	}
	Status = Submitted;
	if (Status == ESpatialStatus::Pending)
	{
		Active = Candidate;
		Owner = CandidateOwner;
		ActiveDefinition = MoveTemp(PinnedDefinition);
		Origin = Request.Origin;
		Target = Request.Target;
	}
	return Status;
}

ESpatialStatus FSpatialEditorPreviewSession::Advance()
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!IsPending())
	{
		return Status;
	}
	UNexusSpatialWorldSubsystem* Host = Owner.Get();
	FSpatialQueryResult Candidate;
	Status = Host ? Host->PollQuery(Active, Candidate) : ESpatialStatus::StaleRevision;
	if (Status != ESpatialStatus::Pending)
	{
		if (Status == ESpatialStatus::Ready || Status == ESpatialStatus::Empty)
		{
			Published = MoveTemp(Candidate);
			PublishedRevision = ActiveDefinition->GetRevision();
			BuildDrawRecords();
			BuildLabels();
		}
		Active = {};
		ActiveDefinition.reset();
		Owner.Reset();
	}
	return Status;
}

ESpatialStatus FSpatialEditorPreviewSession::Cancel()
{
	if (!IsInGameThread())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (bIsSubmitting)
	{
		Abandon();
		return ESpatialStatus::Ready;
	}
	UNexusSpatialWorldSubsystem* Host = Owner.Get();
	return Host && IsPending() ? Host->CancelQuery(Active) : ESpatialStatus::InvalidInput;
}

void FSpatialEditorPreviewSession::Abandon()
{
	if (!IsInGameThread())
	{
		return;
	}
	if (bIsSubmitting)
	{
		bWasAbandoned = true;
		Status = ESpatialStatus::Cancelled;
		return;
	}
	if (!IsPending())
	{
		return;
	}
	if (UNexusSpatialWorldSubsystem* Host = Owner.Get())
	{
		const ESpatialStatus Discarded = Host->DiscardEditorQuery(Active);
		Status = Discarded == ESpatialStatus::Ready ? ESpatialStatus::Cancelled : Discarded;
	}
	else
	{
		Status = ESpatialStatus::StaleRevision;
	}
	Active = {};
	ActiveDefinition.reset();
	Owner.Reset();
}

void FSpatialEditorPreviewSession::BuildDrawRecords()
{
	using FCoordinates = FSpatialPreviewCoordinates;
	DrawCount = 0;
	DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Origin), FVector::ZeroVector, ESpatialPreviewDrawKind::Origin};
	DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Target), FVector::ZeroVector, ESpatialPreviewDrawKind::Target};
	if (Published.Diagnostics)
	{
		for (const FSpatialQueryCandidateDiagnostic& Candidate : Published.Diagnostics->GetCandidates())
		{
			if (!FSpatialUnrealCoordinates::Fits(Candidate.Location.Position))
			{
				continue;
			}
			DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Candidate.Location.Position), FVector::ZeroVector,
				ESpatialPreviewDrawKind::Candidate, Candidate.Disposition, Candidate.Key, Candidate.Score};
		}
		for (const FSpatialQueryRayDiagnostic& Ray : Published.Diagnostics->GetRays())
		{
			const bool bIsBlocked = Ray.Hit.bIsBlocking;
			const FSpatialPoint& End = bIsBlocked ? Ray.Hit.Position : Ray.Ray.End;
			if (!FSpatialUnrealCoordinates::Fits(Ray.Ray.Start) || !FSpatialUnrealCoordinates::Fits(End))
			{
				continue;
			}
			DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Ray.Ray.Start), FCoordinates::ToCentimeters(End),
				bIsBlocked ? ESpatialPreviewDrawKind::BlockedRay : ESpatialPreviewDrawKind::ClearRay,
				ESpatialQueryDisposition::Pending, Ray.Key};
		}
	}
	for (const FSpatialQueryRow& Row : Published.GetRows())
	{
		if (!FSpatialUnrealCoordinates::Fits(Row.Location.Position) || !FSpatialUnrealCoordinates::Fits(Row.Eye))
		{
			continue;
		}
		DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Row.Location.Position), FCoordinates::ToCentimeters(Row.Eye),
			ESpatialPreviewDrawKind::Pose, ESpatialQueryDisposition::Selected, Row.Key, Row.Score};
	}
}
}
