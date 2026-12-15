#pragma once

#include "Widgets/SCompoundWidget.h"

namespace Nexus::Utility
{
class SUtilityEditorFade final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUtilityEditorFade)
		: _MotionEnabled(true)
	{
	}
		SLATE_ATTRIBUTE(bool, MotionEnabled)
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);
	void PlayFeedback();
	void SetContentExpanded(bool bExpanded, bool bAnimate);
	void FinishMotion();

private:
	void StartFade(float InitialOpacity);
	void ApplyOpacity(float Opacity);
	EActiveTimerReturnType TickFeedback(double CurrentTime, float DeltaTime);

	TAttribute<bool> MotionEnabled;
	TOptional<float> FadeStart;
	float Elapsed = 0.0F;
	bool bExpanded = true;
	bool bTimerRegistered = false;
};
}
