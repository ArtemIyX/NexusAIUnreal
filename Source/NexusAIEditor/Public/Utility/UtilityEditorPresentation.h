#pragma once

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "UObject/NameTypes.h"
#include "Utility/Profile/UtilityProfileError.h"
#include "Utility/UtilityFixtureOutcome.h"

class UNexusUtilityProfile;
struct FPropertyChangedEvent;

namespace Nexus::Utility
{
struct FUtilityEditorPreview;

enum class EUtilityEditorItemKind : uint8
{
	None,
	Profile,
	Fact,
	Bucket,
	Option,
};

struct FUtilityEditorAuthoringRefresh
{
	EUtilityEditorItemKind ChangedKind = EUtilityEditorItemKind::Profile;
	bool bRefreshFactInputControls = false;
	bool bRebuildForm = false;
};

struct FUtilityEditorDiagnostic
{
	FText Message;
	EUtilityEditorItemKind ItemKind = EUtilityEditorItemKind::None;
	int32 ItemIndex = INDEX_NONE;
	FName Property;
	int32 RuleIndex = INDEX_NONE;
	FName RuleProperty;

	[[nodiscard]] bool MatchesItem(EUtilityEditorItemKind Kind, int32 Index) const
	{
		return ItemKind != EUtilityEditorItemKind::None && ItemKind == Kind && ItemIndex == Index;
	}

	[[nodiscard]] bool MatchesField(FName Name, FName Section = NAME_None, int32 SectionIndex = INDEX_NONE) const
	{
		return Section.IsNone() ? RuleIndex == INDEX_NONE && Property == Name
			: Property == Section && RuleIndex == SectionIndex && RuleProperty == Name;
	}

	[[nodiscard]] NEXUSAIEDITOR_API FText GetFieldLabel() const;
};

struct FUtilityEditorPreviewRow
{
	FText Option;
	FText Bucket;
	FText Reason;
	uint32 OptionId = 0;
	uint32 SubjectId = 0;
	TOptional<double> Score;
	bool bSelected = false;
	bool bQualified = false;
};

struct FUtilityEditorPreviewView
{
	EUtilityFixtureOutcome Outcome = EUtilityFixtureOutcome::InvalidProfile;
	FText Status;
	FUtilityEditorDiagnostic Diagnostic;
	FText Winner;
	FText WinnerReason;
	TOptional<double> WinnerScore;
	TArray<FUtilityEditorPreviewRow> Rows;
};

class NEXUSAIEDITOR_API FUtilityEditorPresentation
{
public:
	[[nodiscard]] static TOptional<FUtilityEditorAuthoringRefresh> ClassifyAuthoringChange(const FPropertyChangedEvent& Event);
	[[nodiscard]] static FUtilityEditorDiagnostic DescribeValidation(
		const UNexusUtilityProfile& Asset, FUtilityProfileError Error);
	[[nodiscard]] static FUtilityEditorPreviewView BuildPreview(
		const UNexusUtilityProfile& Asset, const FUtilityEditorPreview& Preview);
};
}
