#include "SUtilityEditorFade.h"

namespace Nexus::Utility
{
namespace
{
constexpr float FeedbackSeconds = 0.12F;
constexpr float FeedbackOpacity = 0.86F;
constexpr float MinimumInteractiveOpacity = 0.75F;
constexpr float FeedbackEaseExponent = 2.0F;
}

void SUtilityEditorFade::Construct(const FArguments& Arguments)
{
	MotionEnabled = Arguments._MotionEnabled;
	ChildSlot
	[
		Arguments._Content.Widget
	];
}

void SUtilityEditorFade::PlayFeedback()
{
	if (bExpanded && !FadeStart.IsSet() && MotionEnabled.Get())
	{
		// Keep text readable and coalesce repeated actions into the running feedback.
		StartFade(FeedbackOpacity);
	}
}

void SUtilityEditorFade::SetContentExpanded(bool bInExpanded, bool bAnimate)
{
	if (bExpanded == bInExpanded)
	{
		return;
	}

	const bool bWasCollapsed = GetVisibility() == EVisibility::Collapsed;
	bExpanded = bInExpanded;
	if (!bAnimate || !MotionEnabled.Get())
	{
		FinishMotion();
		return;
	}

	// Reverse from the currently painted opacity when the header is clicked again mid-fade.
	StartFade(bWasCollapsed ? FeedbackOpacity : GetRenderOpacity());
}

void SUtilityEditorFade::FinishMotion()
{
	FadeStart.Reset();
	ApplyOpacity(bExpanded ? 1.0F : 0.0F);
}

void SUtilityEditorFade::StartFade(float InitialOpacity)
{
	FadeStart = InitialOpacity;
	Elapsed = 0.0F;
	ApplyOpacity(InitialOpacity);
	if (!bTimerRegistered)
	{
		bTimerRegistered = true;
		RegisterActiveTimer(0.0F, FWidgetActiveTimerDelegate::CreateSP(this, &SUtilityEditorFade::TickFeedback));
	}
}

void SUtilityEditorFade::ApplyOpacity(float Opacity)
{
	const bool bInteractive = bExpanded && Opacity >= MinimumInteractiveOpacity;
	const EVisibility NextVisibility = bInteractive ? EVisibility::Visible
		: !bExpanded && Opacity == 0.0F ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
	if (GetVisibility() != NextVisibility)
	{
		SetVisibility(NextVisibility);
	}
	if (IsEnabled() != bInteractive)
	{
		SetEnabled(bInteractive);
	}
	SetRenderOpacity(Opacity);
}

EActiveTimerReturnType SUtilityEditorFade::TickFeedback(double, float DeltaTime)
{
	Elapsed += DeltaTime;
	if (!FadeStart.IsSet() || !MotionEnabled.Get() || Elapsed >= FeedbackSeconds)
	{
		FinishMotion();
		bTimerRegistered = false;
		return EActiveTimerReturnType::Stop;
	}

	const float Progress = Elapsed / FeedbackSeconds;
	const float Opacity = bExpanded
		? FMath::InterpEaseOut(FadeStart.GetValue(), 1.0F, Progress, FeedbackEaseExponent)
		: FMath::InterpEaseIn(FadeStart.GetValue(), 0.0F, Progress, FeedbackEaseExponent);
	ApplyOpacity(Opacity);
	return EActiveTimerReturnType::Continue;
}
}
