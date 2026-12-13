#include "RuntimePlanningProgramCatalogState.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <thread>

using namespace Nexus::AIRuntime;
namespace Support = Nexus::RuntimeSupport;
namespace Goap = Nexus::GOAP;
namespace Htn = Nexus::HTN;
namespace Conditions = Nexus::ConditionVM;
namespace Boards = Nexus::Blackboard;

#define REQUIRE(...)                                                                                                                       \
	do                                                                                                                                     \
	{                                                                                                                                      \
		if (!(__VA_ARGS__))                                                                                                                \
		{                                                                                                                                  \
			std::fprintf(stderr, "FAILED %d: %s\n", __LINE__, #__VA_ARGS__);                                                               \
			return false;                                                                                                                  \
		}                                                                                                                                  \
	} while (false)

namespace
{
constexpr auto Ready = EPlanningProgramPublicationStatus::Ready;
bool MakeGoap(FRuntimePlanningProgramKey Key, FRuntimePlanningProgramLease& Out, std::uint32_t Cost = 1, bool bBoards = false)
{
	std::array<Goap::FGoapAction, 1> Actions{{{7, {}, {1, 0}, Cost}}};
	FRuntimePlanningProgramInput Input;
	Input.Key = Key;
	Input.AllowedFacts = 1;
	Input.GoapActions = Actions;
	std::array<FRuntimePlanningFactBinding, 1> Bindings;
	if (bBoards)
	{
		std::array<Boards::FBlackboardKeyDefinition, 1> Fields{{{"Enabled", Boards::EBlackboardValueType::Bool, true, 1}}};
		REQUIRE(Conditions::FConditionBundle::Prepare({{91, 1}, Fields, {}, {}}, {}, Input.Conditions).Status ==
				Conditions::EConditionBundleStatus::Ready);
		Bindings[0] = {EPlanningBoardRole::Agent, 0, PlanningNoValidityField, 0, Input.Conditions->GetAgentLayout().GetHash()};
		Input.FactBindings = Bindings;
	}
	return FRuntimePlanningProgram::Prepare(Input, {}, Out).Status == EPlanningProgramStatus::Ready;
}
bool MakeHtn(FRuntimePlanningProgramLease& Out, bool bFailOptional)
{
	std::array<Htn::FHtnPrimitive, 1> Primitives{{{{}, {}, 7, 0}}};
	std::array<Htn::FHtnCompound, 1> Compounds{{{0, 4}}};
	std::array<Htn::FHtnMethod, 4> Methods{{{{}, 4, 0, 1}, {{}, 3, 0, 1}, {{}, 2, 0, 1}, {{}, 1, 0, 1}}};
	std::array<Htn::FHtnTaskRef, 1> Subtasks{{{Htn::EHtnTaskKind::Primitive, 0}}};
	FRuntimePlanningProgramInput Input;
	Input.Key = {8, 1};
	Input.Kind = EPlanningProgramKind::Htn;
	Input.Htn = {0, Primitives, Compounds, Methods, Subtasks};
	FRuntimePlanningProgramCapacity Capacity;
	REQUIRE(FRuntimePlanningProgram::Measure(Input, {}, Capacity).Status == EPlanningProgramStatus::Ready && Capacity.AllocationCount >= 3);
	if (bFailOptional)
	{
		Support::FAllocationFailureScope Fail(Capacity.AllocationCount - 3);
		REQUIRE(FRuntimePlanningProgram::Prepare(Input, {}, Out).Status == EPlanningProgramStatus::Ready);
	}
	else
	{
		REQUIRE(FRuntimePlanningProgram::Prepare(Input, {}, Out).Status == EPlanningProgramStatus::Ready);
	}
	return true;
}
bool Publication()
{
	FRuntimePlanningProgramLease First, Duplicate, Conflict, Second;
	REQUIRE(MakeGoap({1, 1}, First) && MakeGoap({1, 1}, Conflict, 2) && MakeGoap({2, 1}, Second));
	REQUIRE(FRuntimePlanningProgram::Decode(First->GetCanonicalBytes(), {}, Duplicate).Status == EPlanningProgramStatus::Ready &&
			Duplicate.get() != First.get());
	FRuntimePlanningProgramCatalogConfig Config;
	Config.bEnabled = true;
	Config.MaxRevisions = 1;
	FRuntimePlanningProgramCatalogCapacity Capacity;
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(FRuntimePlanningProgramCatalogState::Measure(Config, Capacity) == Ready && Capacity.AllocationCount == 2 &&
			Support::FFallibleAllocation::AllocationAttempts() == Attempts);
	Support::TShared<FRuntimePlanningProgramCatalogState> State;
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == Ready);
	auto Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	FRuntimePlanningProgramKey Key{99, 99};
	REQUIRE(Publisher.TryPublish(First, Key) == Ready && Key == First->GetKey() && State->PublishedCount() == 1);
	FRuntimePlanningProgramCapacity Envelope;
	REQUIRE(FRuntimePlanningProgram::MeasureCanonical(First->GetCanonicalBytes(), Config.ProgramLimits, Envelope).Status ==
				EPlanningProgramStatus::Ready &&
			State->RetainedBytes() == Envelope.ReservedBytes);
	const auto HotAttempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Publisher.TryPublish(Duplicate, Key) == Ready && State->PublishedCount() == 1);
	Key = {99, 99};
	REQUIRE(Publisher.TryPublish(Conflict, Key) == EPlanningProgramPublicationStatus::IdentityConflict &&
			Key == FRuntimePlanningProgramKey{99, 99} && State->PublishedCount() == 1);
	REQUIRE(Publisher.TryPublish(Second, Key) == EPlanningProgramPublicationStatus::Full && Key == FRuntimePlanningProgramKey{99, 99});
	auto Found = Second;
	REQUIRE(State->Find(First->GetKey(), 0, Found) == EPlanningProgramPublicationStatus::UnknownRevision && Found.get() == Second.get());
	REQUIRE(State->Find(First->GetKey(), 1, Found) == Ready && Found.get() == First.get());
	FRuntimePlanningProgramCatalogEntryView Entry;
	REQUIRE(State->ReadEntry(0, 1, Entry) == Ready && Entry.Key == First->GetKey() && Entry.RetainedBytes == Envelope.ReservedBytes &&
			Entry.Lease.get() == First.get());
	REQUIRE(State->ReadEntry(0, 2, Entry) == EPlanningProgramPublicationStatus::InvalidConfiguration && Entry.Lease.get() == First.get());
	REQUIRE(State->Find(First->GetKey(), 2, Found) == EPlanningProgramPublicationStatus::InvalidConfiguration &&
			Found.get() == First.get());
	REQUIRE(Support::FFallibleAllocation::AllocationAttempts() == HotAttempts);
	return true;
}
bool Limits()
{
	FRuntimePlanningProgramLease Program, BoardProgram, Packed, Scalar;
	REQUIRE(MakeGoap({1, 1}, Program) && MakeGoap({2, 1}, BoardProgram, 1, true) && MakeHtn(Packed, false) && MakeHtn(Scalar, true));
	FRuntimePlanningProgramCapacity Envelope;
	REQUIRE(FRuntimePlanningProgram::MeasureCanonical(Program->GetCanonicalBytes(), {}, Envelope).Status == EPlanningProgramStatus::Ready);
	FRuntimePlanningProgramCatalogConfig Config;
	Config.bEnabled = true;
	Config.MaxRetainedBytes = Envelope.ReservedBytes;
	Support::TShared<FRuntimePlanningProgramCatalogState> State;
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == Ready);
	auto Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	FRuntimePlanningProgramKey Key{99, 99};
	REQUIRE(Publisher.TryPublish(Program, Key) == Ready && State->RetainedBytes() == Config.MaxRetainedBytes);
	REQUIRE(Publisher.TryPublish(BoardProgram, Key) == EPlanningProgramPublicationStatus::InvalidProgram && State->PublishedCount() == 1);
	Publisher = {};
	Config.MaxRetainedBytes = 2 * 1024 * 1024;
	Config.ProgramLimits.MaxColdPeakBytes = Envelope.ColdPeakBytes - 1;
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, true, true, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	Key = {99, 99};
	const auto Attempts = Support::FFallibleAllocation::AllocationAttempts();
	REQUIRE(Publisher.TryPublish(Program, Key) == EPlanningProgramPublicationStatus::ByteCapacity &&
			Key == FRuntimePlanningProgramKey{99, 99} && State->PublishedCount() == 0 &&
			Support::FFallibleAllocation::AllocationAttempts() == Attempts);
	Publisher = {};
	Config.ProgramLimits = {};
	Config.ProgramLimits.MaxCanonicalBytes = Program->GetCanonicalBytes().size() - 1;
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, true, true, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(Program, Key) == EPlanningProgramPublicationStatus::ByteCapacity && State->PublishedCount() == 0);
	Publisher = {};
	Config.ProgramLimits = {};
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, true, false, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(BoardProgram, Key) == EPlanningProgramPublicationStatus::InvalidProgram);
	Publisher = {};
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, true, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(BoardProgram, Key) == EPlanningProgramPublicationStatus::InvalidProgram);
	Publisher = {};
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, true, true, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(BoardProgram, Key) == Ready);
	Publisher = {};
	REQUIRE(Scalar->GetRetainedBytes() < Packed->GetRetainedBytes() &&
			std::ranges::equal(Scalar->GetCanonicalBytes(), Packed->GetCanonicalBytes()));
	REQUIRE(FRuntimePlanningProgram::MeasureCanonical(Scalar->GetCanonicalBytes(), {}, Envelope).Status == EPlanningProgramStatus::Ready &&
			Envelope.ReservedBytes > Scalar->GetRetainedBytes());
	Config.MaxRetainedBytes = Envelope.ReservedBytes - 1;
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	Key = {99, 99};
	REQUIRE(Publisher.TryPublish(Scalar, Key) == EPlanningProgramPublicationStatus::ByteCapacity && State->PublishedCount() == 0 &&
			Key == FRuntimePlanningProgramKey{99, 99});
	Publisher = {};
	Config.MaxRetainedBytes = Envelope.ReservedBytes;
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(Scalar, Key) == Ready && State->RetainedBytes() == Envelope.ReservedBytes);
	Publisher = {};
	Config.MaxRetainedBytes = 2 * 1024 * 1024;
	Config.ProgramLimits.MaxPreparedBytes = Scalar->GetRetainedBytes();
	REQUIRE(FRuntimePlanningProgram::MeasureCanonical(Scalar->GetCanonicalBytes(), Config.ProgramLimits, Envelope).Status ==
				EPlanningProgramStatus::Ready &&
			Envelope.ReservedBytes < Packed->GetRetainedBytes());
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	Key = {99, 99};
	REQUIRE(Publisher.TryPublish(Packed, Key) == EPlanningProgramPublicationStatus::ByteCapacity && State->PublishedCount() == 0 &&
			Key == FRuntimePlanningProgramKey{99, 99});
	REQUIRE(Publisher.TryPublish(Scalar, Key) == Ready && State->RetainedBytes() == Envelope.ReservedBytes);
	FRuntimePlanningProgramCatalogCapacity Unchanged{77, 88};
	Config.MaxRevisions = 0;
	REQUIRE(FRuntimePlanningProgramCatalogState::Measure(Config, Unchanged) == EPlanningProgramPublicationStatus::InvalidConfiguration &&
			Unchanged.ReservedBytes == 77 && Unchanged.AllocationCount == 88);
	return true;
}
bool Lifetime()
{
	FRuntimePlanningProgramLease Program;
	REQUIRE(MakeGoap({1, 1}, Program));
	FRuntimePlanningProgramCatalogConfig Config;
	Config.bEnabled = true;
	Support::TShared<FRuntimePlanningProgramCatalogState> State;
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == Ready);
	const auto* Previous = State.get();
	{
		Support::FAllocationFailureScope Fail(0);
		REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) ==
					EPlanningProgramPublicationStatus::AllocationFailure &&
				State.get() == Previous);
	}
	auto Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == EPlanningProgramPublicationStatus::Busy &&
			State.get() == Previous);
	FRuntimePlanningProgramKey Key{99, 99};
	{
		FRuntimePlanningProgramPublication Reserved, Contended;
		REQUIRE(FRuntimePlanningProgramCatalogState::BeginPublish(State, Program, Reserved) == Ready);
		REQUIRE(FRuntimePlanningProgramCatalogState::BeginPublish(State, Program, Contended) == EPlanningProgramPublicationStatus::Busy &&
				State->PublishedCount() == 0);
		State->Close();
		REQUIRE(Reserved.Commit(Key) == EPlanningProgramPublicationStatus::Closed && Key == FRuntimePlanningProgramKey{99, 99} &&
				State->PublishedCount() == 0 && State->RetainedBytes() == 0);
	}
	REQUIRE(Publisher.TryPublish(Program, Key) == EPlanningProgramPublicationStatus::Closed && Key == FRuntimePlanningProgramKey{99, 99});
	Publisher = {};
	REQUIRE(FRuntimePlanningProgramCatalogState::Prepare(Config, false, false, State) == Ready);
	Publisher = FRuntimePlanningProgramCatalogState::MakePublisher(State);
	REQUIRE(Publisher.TryPublish(Program, Key) == Ready);
	FRuntimePlanningProgramLease Reader;
	REQUIRE(State->Find(Key, 1, Reader) == Ready);
	State->Close();
	REQUIRE(State->Find(Key, 1, Reader) == Ready);
	State.reset();
	Publisher = {};
	Program.reset();
	REQUIRE(Reader && Reader->GetKey() == Key && !Reader->GetCanonicalBytes().empty());
	std::thread Release([Owned = std::move(Reader)]() mutable { Owned.reset(); });
	Release.join();
	FPlanningProgramPublisher Empty;
	const auto PreviousKey = Key;
	REQUIRE(Empty.TryPublish({}, Key) == EPlanningProgramPublicationStatus::NotPrepared && Key == PreviousKey);
	return true;
}
} // namespace
int main(int Argc, char** Argv)
{
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	if (Case == "publication")
	{
		return Publication() ? 0 : 1;
	}
	if (Case == "limits")
	{
		return Limits() ? 0 : 1;
	}
	if (Case == "lifetime")
	{
		return Lifetime() ? 0 : 1;
	}
	return 2;
}
