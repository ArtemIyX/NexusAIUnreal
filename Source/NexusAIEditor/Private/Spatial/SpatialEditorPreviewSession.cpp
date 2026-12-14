#include "Spatial/SpatialEditorPreviewSession.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "Templates/UnrealTemplate.h"

namespace Nexus::Spatial::Editor
{
namespace
{
ESpatialStatus PreviewSessionClientStatus(const AIRuntime::FSpatialClientResult& Result)
{
	using EClient = AIRuntime::ESpatialClientStatus;
	switch (Result.Status)
	{
	case EClient::Ready: return ESpatialStatus::Ready;
	case EClient::Queued:
	case EClient::Pending:
	case EClient::Busy: return ESpatialStatus::Pending;
	case EClient::Full: return ESpatialStatus::Capacity;
	case EClient::AllocationFailure: return ESpatialStatus::AllocationFailure;
	case EClient::Closed: return ESpatialStatus::Cancelled;
	case EClient::StaleToken: return ESpatialStatus::StaleRevision;
	case EClient::RequestFailed:
		return Result.Server.Spatial != ESpatialStatus::Ready ? Result.Server.Spatial : ESpatialStatus::Failed;
	default: return ESpatialStatus::InvalidInput;
	}
}
FVector PreviewSessionCentimeters(const FSpatialPoint& Point)
{
	return FVector(Point.X, Point.Y, Point.Z) * FSpatialUnrealCoordinates::CentimetersPerMetre;
}
}
FSpatialEditorPreviewSession::~FSpatialEditorPreviewSession()
{
	Abandon();
}
ESpatialStatus FSpatialEditorPreviewSession::Begin(RuntimeSupport::TShared<AIRuntime::FSpatialClientSession> InClient,
	AIRuntime::FSpatialClientTileToken Tile, const AIRuntime::FSpatialRuntimeQueryRequest& Input)
{
	if (!IsInGameThread() || !InClient) { return ESpatialStatus::InvalidInput; }
	if (IsPending()) { return ESpatialStatus::Capacity; }
	if (Input.Overwatch && Input.Overwatch->Samples.size() > PendingAims.size()) { return ESpatialStatus::InvalidInput; }
	auto Request = Input;
	Request.bCollectDiagnostics = true;
	AIRuntime::FSpatialClientQueryToken Candidate;
	const auto Submitted = InClient->TrySubmitQuery(Tile, Request, Candidate);
	if (Submitted.Status != AIRuntime::ESpatialClientStatus::Queued) { return PreviewSessionClientStatus(Submitted); }
	Client = MoveTemp(InClient);
	Active = Candidate;
	PendingOrigin = Request.Origin.Position;
	PendingTarget = Request.Target;
	PendingAimCount = 0;
	if (Request.Overwatch)
	{
		for (const auto& Sample : Request.Overwatch->Samples) { PendingAims[PendingAimCount++] = Sample.Aim; }
	}
	Status = ESpatialStatus::Pending;
	return Status;
}
ESpatialStatus FSpatialEditorPreviewSession::Advance()
{
	if (!IsInGameThread()) { return ESpatialStatus::InvalidInput; }
	if (!IsPending()) { return Status; }
	AIRuntime::FSpatialClientProgress Progress;
	const auto Pumped = Client->Pump({}, Progress);
	if (Pumped.Status != AIRuntime::ESpatialClientStatus::Ready && Pumped.Status != AIRuntime::ESpatialClientStatus::Busy)
	{
		Status = PreviewSessionClientStatus(Pumped);
		Abandon();
		return Status;
	}
	(void)Client->TryReadQuery(Active);
	AIRuntime::FSpatialClientQueryMirror Mirror;
	const auto Read = Client->ReadQueryMirror(Active, Mirror);
	if (Read.Status != AIRuntime::ESpatialClientStatus::Ready) { return PreviewSessionClientStatus(Read); }
	if (Mirror.LastResult.Status == AIRuntime::ESpatialClientStatus::RequestFailed
		|| Mirror.LastResult.Status == AIRuntime::ESpatialClientStatus::ProtocolFailure)
	{
		Status = PreviewSessionClientStatus(Mirror.LastResult);
		Abandon();
		return Status;
	}
	if (!Mirror.bSubmitted) { return ESpatialStatus::Pending; }
	const auto Current = Mirror.Observation.Status;
	if (Current == ESpatialStatus::Pending) { return Current; }
	if (Current == ESpatialStatus::Ready || Current == ESpatialStatus::Empty)
	{
		AIRuntime::FSpatialClientArtifactLease Candidate;
		const auto Acquired = Client->AcquireOwnedResult(Active, Candidate);
		if (Acquired.Status == AIRuntime::ESpatialClientStatus::Pending || Acquired.Status == AIRuntime::ESpatialClientStatus::Busy)
		{ return ESpatialStatus::Pending; }
		if (Acquired.Status != AIRuntime::ESpatialClientStatus::Ready) { return PreviewSessionClientStatus(Acquired); }
		AIRuntime::FSpatialQueryArtifactView View;
		if (!Candidate || !Candidate->GetQueryView(View)) { return ESpatialStatus::Failed; }
		FSpatialEditorPreviewSession Publication;
		Publication.Published = MoveTemp(Candidate);
		Publication.Origin = PendingOrigin;
		Publication.Target = PendingTarget;
		Publication.ObservationAims = PendingAims;
		Publication.ObservationAimCount = PendingAimCount;
		Publication.bIsPublishedOverwatch = View.DefinitionKind == AIRuntime::ESpatialQueryDefinitionKind::Overwatch;
		Publication.PublishedRevision = View.DefinitionRevision;
		Publication.BuildDrawRecords();
		Publication.BuildLabels();
		Published = MoveTemp(Publication.Published);
		Origin = Publication.Origin; Target = Publication.Target;
		ObservationAims = Publication.ObservationAims; ObservationAimCount = Publication.ObservationAimCount;
		bIsPublishedOverwatch = Publication.bIsPublishedOverwatch; PublishedRevision = Publication.PublishedRevision;
		DrawRecords = Publication.DrawRecords; Labels = MoveTemp(Publication.Labels);
		DrawCount = Publication.DrawCount; LabelCount = Publication.LabelCount;
	}
	Status = Current;
	(void)Client->RequestReleaseQuery(Active);
	Active = {};
	Client.reset();
	return Status;
}
ESpatialStatus FSpatialEditorPreviewSession::Cancel()
{
	if (!IsInGameThread() || !IsPending()) { return ESpatialStatus::InvalidInput; }
	const auto Cancelled = Client->TryCancelQuery(Active);
	return Cancelled.Status == AIRuntime::ESpatialClientStatus::Queued ? ESpatialStatus::Ready : PreviewSessionClientStatus(Cancelled);
}
void FSpatialEditorPreviewSession::Abandon()
{
	if (Client && Active.Generation != 0) { (void)Client->RequestReleaseQuery(Active); }
	Active = {};
	Client.reset();
	if (Status == ESpatialStatus::Pending) { Status = ESpatialStatus::Cancelled; }
}

void FSpatialEditorPreviewSession::BuildDrawRecords()
{
	DrawCount = 0;
	AIRuntime::FSpatialQueryArtifactView View;
	if (!Published || !Published->GetQueryView(View)) { return; }
	DrawRecords[DrawCount++] = {PreviewSessionCentimeters(Origin), FVector::ZeroVector, ESpatialPreviewDrawKind::Origin};
	if (bIsPublishedOverwatch)
	{
		for (const FSpatialPoint& Aim : std::span{ObservationAims}.first(ObservationAimCount))
		{
			DrawRecords[DrawCount++] = {PreviewSessionCentimeters(Aim), FVector::ZeroVector, ESpatialPreviewDrawKind::Target};
		}
	}
	else
	{
		DrawRecords[DrawCount++] = {PreviewSessionCentimeters(Target), FVector::ZeroVector, ESpatialPreviewDrawKind::Target};
	}
	if (!View.Candidates.empty() || !View.Rays.empty())
	{
		for (const FSpatialQueryCandidateDiagnostic& Candidate : View.Candidates)
		{
			if (!FSpatialUnrealCoordinates::Fits(Candidate.Location.Position))
			{
				continue;
			}
			DrawRecords[DrawCount++] = {PreviewSessionCentimeters(Candidate.Location.Position), FVector::ZeroVector,
				ESpatialPreviewDrawKind::Candidate, Candidate.Disposition, Candidate.Key,
				bIsPublishedOverwatch ? Candidate.VisibleFraction : Candidate.Score, Candidate.PathCost};
		}
		for (const FSpatialQueryRayDiagnostic& Ray : View.Rays)
		{
			const bool bIsBlocked = Ray.Hit.bIsBlocking;
			const FSpatialPoint& End = bIsBlocked ? Ray.Hit.Position : Ray.Ray.End;
			if (!FSpatialUnrealCoordinates::Fits(Ray.Ray.Start) || !FSpatialUnrealCoordinates::Fits(End))
			{
				continue;
			}
			DrawRecords[DrawCount++] = {PreviewSessionCentimeters(Ray.Ray.Start), PreviewSessionCentimeters(End),
				bIsBlocked ? ESpatialPreviewDrawKind::BlockedRay : ESpatialPreviewDrawKind::ClearRay,
				ESpatialQueryDisposition::Pending, Ray.Key};
		}
	}
	for (const FSpatialQueryRow& Row : View.Rows)
	{
		if (!FSpatialUnrealCoordinates::Fits(Row.Location.Position) || !FSpatialUnrealCoordinates::Fits(Row.Eye))
		{
			continue;
		}
		DrawRecords[DrawCount++] = {PreviewSessionCentimeters(Row.Location.Position), PreviewSessionCentimeters(Row.Eye),
			ESpatialPreviewDrawKind::Pose, ESpatialQueryDisposition::Selected, Row.Key, Row.Score};
	}
}
}
