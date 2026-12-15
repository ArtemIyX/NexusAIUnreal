#include "UtilityAssetToolkit.h"
#include "NexusUtilityPreviewInput.h"
#include "UtilityEditorStyle.h"
#include "Utility/NexusUtilityProfile.h"
#include "Editor.h"
#include "Misc/TransactionObjectEvent.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "Subsystems/AssetEditorSubsystem.h"

namespace Nexus::Utility
{
const FName FUtilityAssetToolkit::AuthoringTab(TEXT("NexusUtility.Authoring"));
const FName FUtilityAssetToolkit::FixtureTab(TEXT("NexusUtility.Fixtures"));

bool FUtilityEditorSession::CanOpenToolkit()
{
	return IsInGameThread() && !IsRunningCommandlet() && FApp::CanEverRender() && GEditor
		&& FSlateApplication::IsInitialized();
}

bool FUtilityEditorSession::Open(UNexusUtilityProfile& Profile, UNexusUtilityFixtureSet* FixtureSet)
{
	if (!CanOpenToolkit() || !IsValid(&Profile))
	{
		return false;
	}
	UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!Editors)
	{
		return false;
	}
	UObject* Primary = IsValid(FixtureSet) ? static_cast<UObject*>(FixtureSet) : static_cast<UObject*>(&Profile);
	if (IAssetEditorInstance* Existing = Editors->FindEditorForAsset(Primary, false))
	{
		Existing->FocusWindow(Primary);
		return true;
	}
	const TSharedRef<FUtilityAssetToolkit> Toolkit = MakeShared<FUtilityAssetToolkit>();
	return Toolkit->Initialize(Profile, FixtureSet);
}

FUtilityAssetToolkit::~FUtilityAssetToolkit()
{
	if (bRegisteredForUndo && GEditor)
	{
		GEditor->UnregisterForUndo(this);
	}
}

bool FUtilityAssetToolkit::Initialize(UNexusUtilityProfile& InProfile, UNexusUtilityFixtureSet* InSet)
{
	Profile = &InProfile;
	FixtureSet = InSet;
	Draft.Reset(NewObject<UNexusUtilityPreviewInput>());
	if (!Draft.IsValid())
	{
		return false;
	}
	Draft->Input.Id = 1;
	TArray<UObject*> Editable{&InProfile};
	if (IsValid(InSet))
	{
		Editable.Add(InSet);
	}
	RebuildNavigation();
	RebuildFixtures();
	Cooked = InProfile.AcquireRevision();
	SetStatus(NSLOCTEXT("NexusUtility", "InitialCookStatus", "Choose an item to edit, or run a preview with sample inputs."));
	bUseFixtureInput = HasFixture();
	const TSharedRef<FTabManager::FLayout> Layout = FTabManager::NewLayout(TEXT("NexusUtilityEditor_v4"))
		->AddArea(FTabManager::NewPrimaryArea()
			->Split(FTabManager::NewStack()->AddTab(AuthoringTab, ETabState::OpenedTab)
				->AddTab(FixtureTab, ETabState::OpenedTab)->SetForegroundTab(AuthoringTab)));
	InitAssetEditor(EToolkitMode::Standalone, {}, GetToolkitFName(), Layout, true, true, Editable);
	if (GEditor)
	{
		GEditor->RegisterForUndo(this);
		bRegisteredForUndo = true;
	}
	return true;
}

FName FUtilityAssetToolkit::GetToolkitFName() const
{
	static const FName Name(TEXT("NexusUtilityEditor"));
	return Name;
}

FText FUtilityAssetToolkit::GetBaseToolkitName() const
{
	return NSLOCTEXT("NexusUtility", "ToolkitName", "Utility Editor");
}

FText FUtilityAssetToolkit::GetToolkitName() const
{
	const UNexusUtilityProfile* Asset = Profile.Get();
	return Asset ? FText::Format(NSLOCTEXT("NexusUtility", "ToolkitTitle", "{0} · Utility"), FText::FromString(Asset->GetName()))
		: GetBaseToolkitName();
}

FText FUtilityAssetToolkit::GetToolkitToolTipText() const
{
	const UNexusUtilityProfile* Asset = Profile.Get();
	return Asset ? FText::FromString(Asset->GetPathName()) : GetBaseToolkitName();
}

FString FUtilityAssetToolkit::GetWorldCentricTabPrefix() const
{
	return TEXT("Utility");
}

FLinearColor FUtilityAssetToolkit::GetWorldCentricTabColorScale() const
{
	return FUtilityEditorStyle::Color(TEXT("Accent"));
}

void FUtilityAssetToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& Manager)
{
	FAssetEditorToolkit::RegisterTabSpawners(Manager);
	Manager->RegisterTabSpawner(AuthoringTab, FOnSpawnTab::CreateSP(this, &FUtilityAssetToolkit::SpawnAuthoring))
		.SetDisplayName(NSLOCTEXT("NexusUtility", "ProfileWorkspace", "Utility Profile"));
	Manager->RegisterTabSpawner(FixtureTab, FOnSpawnTab::CreateSP(this, &FUtilityAssetToolkit::SpawnFixtures))
		.SetDisplayName(NSLOCTEXT("NexusUtility", "FixtureTab", "Fixture Set"));
}

void FUtilityAssetToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& Manager)
{
	Manager->UnregisterTabSpawner(AuthoringTab);
	Manager->UnregisterTabSpawner(FixtureTab);
	FAssetEditorToolkit::UnregisterTabSpawners(Manager);
}

bool FUtilityAssetToolkit::MatchesContext(const FTransactionContext&,
	const TArray<TPair<UObject*, FTransactionObjectEvent>>& Objects) const
{
	return Objects.ContainsByPredicate([this](const TPair<UObject*, FTransactionObjectEvent>& Entry)
	{
		return Entry.Key && (Entry.Key == Profile.Get() || Entry.Key == FixtureSet.Get() || Entry.Key == Draft.Get());
	});
}

void FUtilityAssetToolkit::PostUndo(bool bSuccess)
{
	if (bSuccess)
	{
		RebuildFixtures();
		InvalidateAuthoring();
		RequestAuthoringForm();
	}
}

void FUtilityAssetToolkit::PostRedo(bool bSuccess)
{
	PostUndo(bSuccess);
}

void FUtilityAssetToolkit::OnAssetsSaved(const TArray<UObject*>& SavedObjects)
{
	if (SavedObjects.Contains(Profile.Get()))
	{
		static_cast<void>(ValidateCook());
	}
}
}
