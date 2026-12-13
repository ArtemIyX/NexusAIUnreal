#include "RuntimePerceptionStages.h"
#include "RuntimeInstanceState.h"

namespace Nexus::AIRuntime
{
ERuntimeStatus FPlanningAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Planning->Execute(Context);
}
ERuntimeStatus FActionsAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Actions->Execute(Context);
}
ERuntimeStatus FBlackboardAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Blackboard->Execute(Context);
}
ERuntimeStatus FStimulusAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Stimulus->Execute(Context);
}
ERuntimeStatus FVisionAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Vision->Execute(Context);
}
ERuntimeStatus FAttentionAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Cognition->ExecuteAttention(Context);
}
ERuntimeStatus FBeliefsAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Cognition->ExecuteBeliefs(Context);
}
ERuntimeStatus FHearingAdapterStage::Execute(FStageContext& Context) noexcept
{
	return Context.State.Hearing->Execute(Context);
}
}
