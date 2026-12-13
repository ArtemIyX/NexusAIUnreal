#include "RuntimeReplayCandidate.h"
namespace Nexus::AIRuntime
{
void CommitRuntimeReplayCandidate(FInstanceState& State, FRuntimeReplayCandidate&& Candidate) noexcept
{
	State.Planning.reset(); State.Actions.reset(); State.Blackboard.reset(); State.Cognition.reset(); State.Vision.reset();
	State.Hearing.reset(); State.Stimulus.reset(); State.Spatial.reset(); State.Utility.reset();
	State.Foliage = std::move(Candidate.Foliage); State.BeliefNavigation = std::move(Candidate.Navigation); State.ConditionBundles = std::move(Candidate.Conditions);
	State.HfsmPrograms = std::move(Candidate.HfsmPrograms); State.PlanningPrograms = std::move(Candidate.PlanningPrograms);
	State.Utility = std::move(Candidate.Utility); State.Spatial = std::move(Candidate.Spatial); State.Stimulus = std::move(Candidate.Stimulus); State.Hearing = std::move(Candidate.Hearing);
	State.Vision = std::move(Candidate.Vision); State.Cognition = std::move(Candidate.Cognition); State.Blackboard = std::move(Candidate.Blackboard);
	State.Actions = std::move(Candidate.Actions); State.Planning = std::move(Candidate.Planning);
	State.FoliageVisibility = std::move(Candidate.SceneVisibility); State.FoliageVisiblePrefix = 0; State.FoliageVisibilityCursor = 0; State.bFoliageVisibilityFailure = false;
	State.NavigationVisibility = std::move(Candidate.NavigationVisibility); State.NavigationVisiblePrefix = 0; State.NavigationVisibilityCursor = 0; State.bNavigationVisibilityFailure = false;
	State.ConditionBundleVisibility = std::move(Candidate.ConditionVisibility); State.ConditionBundleVisiblePrefix = 0; State.ConditionBundleVisibilityCursor = 0; State.bConditionBundleVisibilityFailure = false;
	State.HfsmProgramVisibility = std::move(Candidate.HfsmVisibility); State.HfsmProgramVisiblePrefix = 0; State.HfsmProgramVisibilityCursor = 0; State.bHfsmProgramVisibilityFailure = false;
	State.PlanningProgramVisibility = std::move(Candidate.PlanningVisibility); State.PlanningProgramVisiblePrefix = 0; State.PlanningProgramVisibilityCursor = 0; State.bPlanningProgramVisibilityFailure = false;
	const auto& S = Candidate.Setup.Seeds;
	State.NextAgentOrdinal = S.NextAgentOrdinal; State.PerceptionInitialNextAgentOrdinal = S.NextAgentOrdinal;
	State.NextSpatialTileIncarnation = S.NextSpatialTileIncarnation; State.NextSpatialProviderIncarnation = S.NextSpatialProviderIncarnation;
	State.NextSpatialPinOrdinal = S.NextSpatialPinOrdinal; State.NextSpatialQueryIncarnation = S.NextSpatialQueryIncarnation;
	State.StimulusSeeds = S.Stimulus; State.HearingSeeds = S.Hearing; State.VisionSeeds = S.Vision; State.CognitionSeeds = S.Cognition;
	State.BlackboardSeeds = S.Blackboard; State.ActionsSeeds = S.Actions; State.PlanningSeeds = S.Planning;
	State.VisionInitialProviders = Candidate.Setup.Topology.VisionProviders; State.VisionInitialProviderCount = Candidate.Setup.Topology.VisionProviderCount;
	State.PerceptionInitialBudget = Candidate.Setup.Config.StageBudget; State.Config.StageBudget = Candidate.Setup.Config.StageBudget; State.Capacity = Candidate.Capacity;
}
}
