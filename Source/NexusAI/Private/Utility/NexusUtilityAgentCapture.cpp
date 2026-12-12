#include "Utility/NexusUtilityAgentComponent.h"

#if WITH_EDITOR
#include "UtilityAgentState.h"
#include "Utility/UtilityDecisionCapture.h"
#include "Engine/World.h"

bool UNexusUtilityAgentComponent::RequestUtilityCapture()
{
	using namespace Nexus::Utility;
	// Never queue capture against the editor world, including a placed actor during PIE.
	if (!IsInGameThread() || !State || !State->Active || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		return false;
	}
	Nexus::RuntimeSupport::TUnique<FUtilityDecisionCapture> Candidate =
		Nexus::RuntimeSupport::TryMakeUnique<FUtilityDecisionCapture>();
	if (!Candidate)
	{
		return false;
	}
	State->Capture = MoveTemp(Candidate);
	return true;
}

bool UNexusUtilityAgentComponent::CopyUtilityCapture(Nexus::Utility::FUtilityDecisionCapture& Out) const
{
	if (!IsInGameThread() || !State || !State->Capture || !State->Capture->Profile)
	{
		return false;
	}
	Out = *State->Capture;
	return true;
}
#endif
