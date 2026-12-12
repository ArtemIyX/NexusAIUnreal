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
	if (!IsInGameThread() || !Definition || Context.Overwatch)
	{
		return ESpatialStatus::InvalidInput;
	}
	FSpatialWorldQueryRequest Request = Context;
	Request.Definition = Definition->GetDefinition();
	return Submit(Host, Request, Definition);
}

ESpatialStatus FSpatialEditorPreviewSession::BeginOverwatch(UNexusSpatialWorldSubsystem& Host,
	const FSpatialWorldQueryRequest& Context)
{
	if (!IsInGameThread() || !Context.Overwatch || Context.Overwatch->Samples.empty()
		|| Context.Overwatch->Samples.size() > ObservationAims.size())
	{
		return ESpatialStatus::InvalidInput;
	}
	return Submit(Host, Context, {});
}

ESpatialStatus FSpatialEditorPreviewSession::Submit(UNexusSpatialWorldSubsystem& Host,
	const FSpatialWorldQueryRequest& Context, FSpatialCookedQueryLease Definition)
{
	if (!IsInGameThread() || !IsValid(&Host))
	{
		return ESpatialStatus::InvalidInput;
	}
	if (IsPending() || bIsSubmitting)
	{
		return ESpatialStatus::Capacity;
	}
	const TGuardValue<bool> Submitting(bIsSubmitting, true);
	bWasAbandoned = false;
	FSpatialWorldQueryRequest Request = Context;
	Request.bCollectDiagnostics = true;
	std::array<FSpatialPoint, FSpatialOverwatchDefinition::MaxSamples> CandidateAims;
	std::size_t CandidateAimCount = 0;
	if (Request.Overwatch)
	{
		for (const FSpatialObservationSample& Sample : Request.Overwatch->Samples)
		{
			CandidateAims[CandidateAimCount++] = Sample.Aim;
		}
	}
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
		ActiveDefinition = MoveTemp(Definition);
		Origin = Request.Origin;
		Target = Request.Target;
		ObservationAims = CandidateAims;
		ObservationAimCount = CandidateAimCount;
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
			bIsPublishedOverwatch = ObservationAimCount != 0;
			PublishedRevision = ActiveDefinition ? ActiveDefinition->GetRevision() : 0;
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
	if (bIsPublishedOverwatch)
	{
		for (const FSpatialPoint& Aim : std::span{ObservationAims}.first(ObservationAimCount))
		{
			DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Aim), FVector::ZeroVector, ESpatialPreviewDrawKind::Target};
		}
	}
	else
	{
		DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Target), FVector::ZeroVector, ESpatialPreviewDrawKind::Target};
	}
	if (Published.Diagnostics)
	{
		for (const FSpatialQueryCandidateDiagnostic& Candidate : Published.Diagnostics->GetCandidates())
		{
			if (!FSpatialUnrealCoordinates::Fits(Candidate.Location.Position))
			{
				continue;
			}
			DrawRecords[DrawCount++] = {FCoordinates::ToCentimeters(Candidate.Location.Position), FVector::ZeroVector,
				ESpatialPreviewDrawKind::Candidate, Candidate.Disposition, Candidate.Key,
				bIsPublishedOverwatch ? Candidate.VisibleFraction : Candidate.Score, Candidate.PathCost};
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
