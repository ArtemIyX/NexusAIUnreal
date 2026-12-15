#include "UtilityAssetToolkit.h"
#include "NexusUtilityPreviewInput.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SUtilityCookedCurve.h"
#include "UtilityEditorStyle.h"
#include "Utility/NexusUtilityProfile.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexusUtilityCurve"

namespace Nexus::Utility
{
void FUtilityAssetToolkit::RefreshCurve()
{
	if (!Curves)
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(NexusUtilityEditor_RefreshCurves);
	const TSharedRef<SVerticalBox> Replacement = SNew(SVerticalBox);
	const auto Publish = [&]
	{
		Curves->ClearChildren();
		Curves->AddSlot().AutoHeight()[Replacement];
	};
	if (!Navigation || !Navigation->bIsOption || Navigation->Id <= 0)
	{
		Publish();
		return;
	}

	const FUtilityRuntimeProfileLease& DisplayProfile = bCurveUsesFrozenCapture ? Session.GetFrozen().Profile : Cooked;
	const FUtilityProfileOption* Option = DisplayProfile
		? DisplayProfile->GetCooked().FindOption(static_cast<FUtilityOptionId>(Navigation->Id)) : nullptr;
	if (!Option || Option->ConsiderationCount == 0)
	{
		const FText Message = Option
			? LOCTEXT("NoConsiderations", "This option has no response curves. Add a consideration in Details to map a fact to a score.")
			: LOCTEXT("ValidateForCurves", "Validate the profile to see compiled response curves for this option.");
		Replacement->AddSlot().AutoHeight()[SNew(STextBlock).Text(Message).AutoWrapText(true)];
		Publish();
		return;
	}

	if (bCurveUsesFrozenCapture)
	{
		Replacement->AddSlot().AutoHeight().Padding(2.0F, 2.0F, 2.0F, 6.0F)
		[
			SNew(STextBlock).Text(LOCTEXT("FrozenCurves", "Frozen Capture"))
			.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Accent")))
		];
	}
	const UNexusUtilityProfile* Asset = Profile.Get();
	const FUtilityTargetKey Target = CurveTargetOption == Option->Id ? CurveTarget : FUtilityTargetKey{};
	const FNexusUtilityDecisionFixture* Inputs = CurveInputs.IsSet() ? &CurveInputs.GetValue()
		: bUseFixtureInput && HasFixture() ? GetFixture() : Draft.IsValid() ? &Draft->Input : nullptr;

	for (const FUtilityProfileConsideration& Spec : std::span{Option->Considerations}.first(Option->ConsiderationCount))
	{
		const FUtilityProfileFact* Fact = DisplayProfile->GetCooked().FindFact(Spec.FactId);
		if (!Fact)
		{
			continue;
		}
		const FNexusUtilityFact* Authored = Asset && Spec.FactId <= MAX_int32
			? Asset->Facts.FindByPredicate([&Spec](const FNexusUtilityFact& Entry) { return Entry.Id == static_cast<int32>(Spec.FactId); })
			: nullptr;
		const FText Name = Authored && !Authored->Name.IsNone() ? FText::FromName(Authored->Name)
			: FText::Format(LOCTEXT("UnnamedFact", "Fact {0}"), FText::AsNumber(Spec.FactId));
		TOptional<double> Sample;
		if (bCurveUsesFrozenCapture)
		{
			Sample = FUtilityCurvePreview::ReadSample(*Fact, Session.GetFrozen(), Target);
		}
		else if (Inputs)
		{
			Sample = FUtilityCurvePreview::ReadSample(*Fact, *Inputs, Target);
		}
		Replacement->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 7.0F)
		[
			SNew(SUtilityCookedCurve, Spec).FactName(Name).SampleValue(Sample)
		];
	}
	Publish();
}
}
#undef LOCTEXT_NAMESPACE