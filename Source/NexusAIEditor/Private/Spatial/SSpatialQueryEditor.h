#pragma once

#include "Spatial/NexusSpatialQuery.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;
class SVerticalBox;

namespace Nexus::Spatial::Editor
{
class SSpatialQueryEditor final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSpatialQueryEditor) {}
		SLATE_ARGUMENT(UNexusSpatialQuery*, Asset)
		SLATE_EVENT(FSimpleDelegate, OnSave)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);
	void Refresh();

private:
	struct FIssue
	{
		FName Field;
		FText Message;
	};

	TSharedRef<SWidget> MakeToolbar();
	TSharedRef<SWidget> MakeAssetHeader();
	TSharedRef<SWidget> MakeNavigation();
	TSharedRef<SWidget> MakeAuthoring();
	TSharedRef<SWidget> MakeOverview();
	TSharedRef<SWidget> MakeQueryKinds();
	TSharedRef<SWidget> MakeSearchSettings();
	TSharedRef<SWidget> MakeWeights();
	TSharedRef<SWidget> MakeBudgets();
	template<typename NumberType>
	TSharedRef<SWidget> MakeNumberRow(FName Property, FText Caption, FText Description, NumberType UNexusSpatialQuery::*Member);
	TSharedRef<SWidget> MakeWeight(FName Property, FText Caption, FText Description, double UNexusSpatialQuery::*Member, bool bFiringOnly = false);
	template<typename ValueType>
	void SetValue(FName Property, ValueType UNexusSpatialQuery::*Member, ValueType Value);
	void UpdateValidation(bool bExplicit);
	void RefreshIssues();
	FReply Reveal(FName Property);
	FReply ResetDefaults();
	FReply Save();
	FReply Validate();
	bool IsFiring() const;
	FText KindText() const;
	FText StatusText() const;
	FSlateColor StatusColor() const;
	double WeightValue(FName Property, double UNexusSpatialQuery::*Member) const;

	TWeakObjectPtr<UNexusSpatialQuery> Asset;
	FSimpleDelegate OnSave;
	TSharedPtr<SScrollBox> AuthoringScroll;
	TSharedPtr<SVerticalBox> IssueList;
	TMap<FName, TWeakPtr<SWidget>> Fields;
	TMap<FName, TWeakPtr<SWidget>> Sections;
	TArray<FIssue> Issues;
	FName ActiveSection = TEXT("Query");
	FName DraggedWeight;
	double DraggedValue = 0.0;
	bool bValidated = false;
};
}
