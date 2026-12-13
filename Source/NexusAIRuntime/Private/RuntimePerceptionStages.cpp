#include "RuntimePerceptionStages.h"
#include "RuntimeInstanceState.h"

namespace Nexus::AIRuntime
{
ERuntimeStatus FStimulusAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Stimulus->Execute(Context);
}
ERuntimeStatus FVisionAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Vision->Execute(Context);
}
ERuntimeStatus FHearingAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Hearing->Execute(Context);
}
}
