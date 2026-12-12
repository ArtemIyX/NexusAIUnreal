#include "Utility/NexusUtilityAgentComponent.h"

#if WITH_EDITOR
#include "Utility/UtilityDecisionCapture.h"
#include "Engine/World.h"

bool UNexusUtilityAgentComponent::RequestUtilityCapture()
{
	if (!IsInGameThread() || !Session || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		return false;
	}
	std::uint64_t Generation = 0;
	const auto Result = Session->TryArmCapture(Token, Generation);
	RecordSubmission(Result);
	if (Result.Status != Nexus::Utility::EUtilityClientStatus::Queued)
	{
		return false;
	}
	DesiredCaptureGeneration = Generation;
	return true;
}

bool UNexusUtilityAgentComponent::CopyUtilityCapture(Nexus::Utility::FUtilityDecisionCapture& Out) const
{
	if (!IsInGameThread() || !Session)
	{
		return false;
	}
	Nexus::Utility::FUtilityClientCaptureState CaptureState;
	if (DesiredCaptureGeneration == 0
		|| Session->ReadCaptureState(Token, CaptureState).Status != Nexus::Utility::EUtilityClientStatus::Ready
		|| CaptureState.LocalGeneration != DesiredCaptureGeneration || CaptureState.bArming || !CaptureState.bComplete)
	{
		return false;
	}
	Nexus::AIRuntime::FUtilityCaptureArtifact Artifact;
	if (Session->CopyCapture(Token, Artifact).Status != Nexus::Utility::EUtilityClientStatus::Ready)
	{
		return false;
	}
	Out = std::move(Artifact.DecisionInputs);
	return true;
}
#endif
