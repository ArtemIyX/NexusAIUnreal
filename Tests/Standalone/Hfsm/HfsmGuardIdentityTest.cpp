#include "HfsmFixture.h"
using namespace Nexus::HFSM;
using namespace Nexus::HFSM::Tests;
int main()
{
	FFixture Fixture;
	FHfsmProgram Program;
	FHfsmInstance Instance;
	FHost Host;
	Require(Program.Prepare(Fixture.Definition()).Error == EHfsmValidationError::None
		&& Instance.Prepare(2) == EHfsmStatus::Ready, "guard program preparation");
	Require(FHfsmRuntime::Start(Program, Instance, &Host).ActiveLeaf == 1, "initial guarded source");
	const auto Result = FHfsmRuntime::Step(Instance, 1);
	Require(Result.Transition == 1 && Result.ActiveLeaf == 2 && Host.GuardCalls == 2
		&& Host.Guards[0] == 0 && Host.Guards[1] == 1, "identical source and target transitions supply actual distinct guard identities");
	Require(FHfsmRuntime::Stop(Instance).Status == EHfsmStatus::Idle && Host.Enters == Host.Exits, "guard trace stops all entered tasks");
	const FHfsmGuardArgs Legacy{1, 2, FHfsmLimits::InvalidId, 3};
	Require(Legacy.Guard == FHfsmLimits::InvalidId, "legacy four-field guard construction remains compatible");
	return 0;
}
