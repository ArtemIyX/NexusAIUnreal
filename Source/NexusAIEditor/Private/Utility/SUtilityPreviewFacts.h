#pragma once

#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/SCompoundWidget.h"

class SVerticalBox;
class UNexusUtilityPreviewInput;
class UNexusUtilityProfile;
struct FNexusUtilityFact;
struct FNexusUtilityFixtureFact;

namespace Nexus::Utility
{
class SUtilityPreviewFacts final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUtilityPreviewFacts) {}
		SLATE_ARGUMENT(UNexusUtilityProfile*, Profile)
		SLATE_ARGUMENT(UNexusUtilityPreviewInput*, Draft)
		SLATE_EVENT(FSimpleDelegate, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);
	void Refresh();

private:
	[[nodiscard]] TSharedRef<SWidget> MakeRow(const FNexusUtilityFact& Fact);
	[[nodiscard]] TSharedRef<SWidget> MakeInput(const FNexusUtilityFact& Fact, const FText& Name);
	[[nodiscard]] const FNexusUtilityFact* FindFact(int32 Id) const;
	[[nodiscard]] const FNexusUtilityFixtureFact* FindSample(int32 Id) const;
	[[nodiscard]] FText GetSampleStatus(int32 Id) const;
	[[nodiscard]] ECheckBoxState GetCheckedState(int32 Id) const;
	[[nodiscard]] TOptional<int32> GetIntValue(int32 Id) const;
	[[nodiscard]] TOptional<double> GetFloatValue(int32 Id) const;
	[[nodiscard]] bool HasSample(int32 Id) const;
	[[nodiscard]] FReply ClearSample(int32 Id);
	void SetCheckedState(ECheckBoxState State, int32 Id);
	void CommitInt(int32 Value, ETextCommit::Type CommitType, int32 Id);
	void CommitFloat(double Value, ETextCommit::Type CommitType, int32 Id);
	void SetSample(double Value, int32 Id);

	TWeakObjectPtr<UNexusUtilityProfile> Profile;
	TWeakObjectPtr<UNexusUtilityPreviewInput> Draft;
	TSharedPtr<SVerticalBox> Rows;
	FSimpleDelegate OnChanged;
};
}
