#include "UtilityAssetToolkit.h"
#include "NexusUtilityPreviewInput.h"
#include "Utility/NexusUtilityAgentComponent.h"
#include "Utility/NexusUtilityProfile.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "IDetailsView.h"

namespace Nexus::Utility
{
UNexusUtilityAgentComponent* FUtilityAssetToolkit::FindSelectedAgent() const
{
	if (!GEditor || !Profile.IsValid() || !GEditor->GetSelectedActors())
	{
		return nullptr;
	}
	UNexusUtilityAgentComponent* Found = nullptr;
	for (FSelectionIterator Iterator = GEditor->GetSelectedActorIterator(); Iterator; ++Iterator)
	{
		AActor* Actor = Cast<AActor>(*Iterator);
		if (!IsValid(Actor) || !Actor->GetWorld())
		{
			continue;
		}
		if (!Actor->GetWorld()->IsGameWorld() && GEditor->PlayWorld)
		{
			Actor = EditorUtilities::GetSimWorldCounterpartActor(Actor);
		}
		if (!IsValid(Actor) || !Actor->GetWorld() || !Actor->GetWorld()->IsGameWorld())
		{
			continue;
		}
		TInlineComponentArray<UNexusUtilityAgentComponent*> Agents(Actor);
		for (UNexusUtilityAgentComponent* Agent : Agents)
		{
			if (IsValid(Agent) && Agent->Profile.Get() == Profile.Get())
			{
				if (Found && Found != Agent)
				{
					return nullptr;
				}
				Found = Agent;
			}
		}
	}
	return Found;
}

FReply FUtilityAssetToolkit::RecordLive()
{
	UNexusUtilityAgentComponent* Agent = FindSelectedAgent();
	if (Agent && Agent->RequestUtilityCapture())
	{
		Recording = Agent;
		Status = NSLOCTEXT("NexusUtility", "CaptureQueued", "Recording requested for the selected agent's next admitted decision.");
	}
	else
	{
		Status = NSLOCTEXT("NexusUtility", "CaptureUnavailable", "Select one active Game or PIE Utility agent using this profile.");
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::FreezeLive()
{
	const UNexusUtilityAgentComponent* Agent = Recording.Get();
	if (Agent && Session.Freeze(*Agent))
	{
		ShowPreview(Session.Replay());
		const FUtilityDecisionCapture& Capture = Session.GetFrozen();
		Status = FText::FromString(FString::Printf(TEXT("Frozen tick %llu · seed %llu · cooked revision %llu"),
			Capture.Tick, Capture.Seed, Capture.Profile->GetCooked().GetRevision()));
	}
	else
	{
		Status = Agent
			? NSLOCTEXT("NexusUtility", "CapturePending", "The selected agent has not completed an admitted decision yet.")
			: NSLOCTEXT("NexusUtility", "CaptureNoAgent", "Record from an active agent first.");
	}
	return FReply::Handled();
}

bool FUtilityAssetToolkit::HasFrozen() const
{
	return static_cast<bool>(Session.GetFrozen().Profile);
}

FReply FUtilityAssetToolkit::TweakFrozen()
{
	if (Draft.IsValid() && Session.CopyFrozenInputs(Draft->Input))
	{
		if (DraftDetails)
		{
			DraftDetails->ForceRefresh();
		}
		return PreviewDraft();
	}
	Status = NSLOCTEXT("NexusUtility", "CaptureCannotEdit", "These recorded inputs cannot be represented in a fixture. Replay the frozen capture.");
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::ReplayFrozen()
{
	if (HasFrozen())
	{
		ShowPreview(Session.Replay());
		Status = NSLOCTEXT("NexusUtility", "ReplayComplete", "Replayed the frozen inputs with their original profile revision.");
	}
	return FReply::Handled();
}
}
