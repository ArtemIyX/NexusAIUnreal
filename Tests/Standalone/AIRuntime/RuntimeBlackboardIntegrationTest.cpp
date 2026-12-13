#include "RuntimeBlackboardTestSupport.h"
#include "AIRuntime/RuntimeUtilityProtocol.h"
#include "NexusRuntimeSupport/FloatingPointEnvironmentFailureScope.h"
#include "../Utility/UtilityProfileFixture.h"
#include "Attention/Attention.h"
#include "Attention/Data/Structs/AttentionProfile.h"
#include "Attention/Data/Enums/AttentionStatus.h"
#include <cfenv>
#include <cmath>
#include <string_view>
#if defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace Nexus::AIRuntime::Tests
{
ConditionVM::FConditionBundleLease IntegrationBundle(std::uint64_t Revision = 1, bool Default = false)
{
	using namespace Blackboard; using namespace ConditionVM;
	std::array<FBlackboardKeyDefinition, 2> Agent{{{"Available", EBlackboardValueType::Bool, Default, 1}, {"Number", EBlackboardValueType::Float32, 0.0F, 2}}};
	std::array<FBlackboardKeyDefinition, 1> Squad{{{"Available", EBlackboardValueType::Bool, Default, 3}}};
	FBlackboardLayout A, S;
	if (A.Prepare({EBlackboardKind::Agent, Agent}).Error != EBlackboardLayoutError::None || S.Prepare({EBlackboardKind::Squad, Squad}).Error != EBlackboardLayoutError::None) { return {}; }
	const auto Available = A.FindKey("Available")->Offset, Number = A.FindKey("Number")->Offset, Shared = S.FindKey("Available")->Offset;
	std::array<std::uint8_t, 4> BoolCode{0x10, std::uint8_t(Available), std::uint8_t(Available >> 8), 0x7f};
	std::array<std::uint8_t, 10> FloatCode{0x12, std::uint8_t(Number), std::uint8_t(Number >> 8), 0x03, 0, 0, 0, 0x7f, 0x2a, 0x7f};
	std::array<std::uint8_t, 4> SquadCode{0x13, std::uint8_t(Shared), std::uint8_t(Shared >> 8), 0x7f};
	std::array<FConditionBundleProgramInput, 3> Programs{{
		{1, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{BoolCode}), A.GetHash(), {}}},
		{2, {FConditionAbi::Version, EConditionResultKind::Float32, std::as_bytes(std::span{FloatCode}), A.GetHash(), {}}},
		{3, {FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{SquadCode}), {}, S.GetHash()}}}};
	FConditionBundleLease Lease;
	const auto Prepared = FConditionBundle::Prepare({{23, Revision}, Agent, Squad, Programs}, {}, Lease);
	if (Prepared.Status != EConditionBundleStatus::Ready)
	{
		std::fprintf(stderr, "Bundle failure status=%u program=%llu error=%u offset=%u layout=%u\n", unsigned(Prepared.Status), static_cast<unsigned long long>(Prepared.ProgramId), unsigned(Prepared.Program.Error), unsigned(Prepared.Program.Offset), unsigned(Prepared.Layout.Error));
		return {};
	}
	return Lease;
}
Utility::FUtilityRuntimeProfileLease IntegrationProfile(bool Compatible = true)
{
	Utility::Tests::FUtilityProfileFixture Fixture; Fixture.Settings.Id = Compatible ? 230 : 231;
	if (!Compatible) { Fixture.Facts[0].Source = Utility::EUtilityFactSource::Personality; }
	Fixture.Options[0].Clauses[0].Comparison = Utility::EUtilityGateComparison::Equal;
	Fixture.Options[0].Clauses[0].Operand = 1;
	Utility::FUtilityRuntimeProfileLease Lease;
	if (Utility::FUtilityRuntimeProfile::Cook(Fixture.Definition(), Lease)) { return {}; }
	return Lease;
}
bool IntegrationChoice(FRuntimeInstance& Runtime, FRuntimeOwner Owner, FAgentHandle Agent, std::uint32_t Expected)
{
	FUtilityServiceAgentObservation Observation;
	return Runtime.ReadUtilityObservation(Owner, Agent, Observation) == ERuntimeStatus::Ready && Observation.Agent.Choice.Identity.Option == Expected;
}
bool IntegrationCatalog()
{
	const auto A = IntegrationBundle(), Duplicate = IntegrationBundle(), Conflict = IntegrationBundle(1, true), Next = IntegrationBundle(2);
	BB_REQUIRE(A && Duplicate && Conflict && Next);
	FRuntimeConfig Config; Config.ConditionBundles.bEnabled = true; Config.ConditionBundles.MaxRetainedBytes = A->GetRetainedBytes();
	FRuntimeInstance Runtime; FRuntimeOwner Owner; FConditionBundlePublisher Publisher;
	BB_REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Runtime.AcquireConditionBundlePublisher(Owner, Publisher) == ERuntimeStatus::Ready);
	ConditionVM::FConditionBundleKey Key;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	BB_REQUIRE(Publisher.TryPublish(A, Key) == EConditionBundlePublicationStatus::Ready && Key == A->GetKey()
		&& Publisher.TryPublish(Duplicate, Key) == EConditionBundlePublicationStatus::Ready);
	Key = {99, 99};
	BB_REQUIRE(Publisher.TryPublish(Conflict, Key) == EConditionBundlePublicationStatus::IdentityConflict && Key == ConditionVM::FConditionBundleKey{99, 99}
		&& Publisher.TryPublish(Next, Key) == EConditionBundlePublicationStatus::ByteCapacity && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	BB_REQUIRE(Runtime.Stop() == ERuntimeStatus::Ready && Publisher.TryPublish(A, Key) == EConditionBundlePublicationStatus::Closed && Runtime.Prepare(Config) == ERuntimeStatus::Busy);
	Publisher = {}; BB_REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready);
	return true;
}
bool IntegrationMappings()
{
	FBlackboardTestFixture F; F.Bundle = IntegrationBundle(); const auto Profile = IntegrationProfile(), BadProfile = IntegrationProfile(false);
	BB_REQUIRE(F.Bundle && Profile && BadProfile);
	FRuntimeBlackboardBindingRow Row; Row.Field = F.Bundle->GetSquadLayout().FindKey("Available")->Id; Row.UtilityFact = 14;
	std::array<FRuntimeBlackboardBindingTemplate, 2> Templates;
	for (std::size_t Index = 0; Index < Templates.size(); ++Index)
	{
		auto& T = Templates[Index]; T.Kind = ERuntimeBlackboardBindingKind::UtilityFacts; T.Source = {10, 1, 1}; T.AgentId = Index + 1;
		T.BoardId = 9; T.BoardSubjectId = 999; T.BoardKind = Blackboard::EBlackboardKind::Squad; T.Bundle = F.Bundle->GetKey();
		T.UtilityProfileSchema = Profile->GetCooked().GetSchemaFingerprint(); T.Rows = std::span{&Row, 1};
	}
	const std::array Bundles{F.Bundle}; const std::array Profiles{Profile};
	const FRuntimeBlackboardBindingsInput Input{Templates, Bundles, Profiles}; FRuntimeBlackboardBindingsCapacity Capacity;
	BB_REQUIRE(FRuntimeBlackboardBindings::Measure(Input, {}, Capacity) == ERuntimeBlackboardBindingsStatus::Ready
		&& FRuntimeBlackboardBindings::Prepare(Input, {}, F.Config.BlackboardBindings) == ERuntimeBlackboardBindingsStatus::Ready
		&& F.Config.BlackboardBindings->GetRetainedBytes() == Capacity.ReservedBytes);
	const auto Existing = F.Config.BlackboardBindings;
	for (std::uint64_t Index = 0; Index < Capacity.AllocationCount; ++Index)
	{
		RuntimeSupport::FAllocationFailureScope Fail(Index);
		BB_REQUIRE(FRuntimeBlackboardBindings::Prepare(Input, {}, F.Config.BlackboardBindings) == ERuntimeBlackboardBindingsStatus::AllocationFailure && Existing.get() == F.Config.BlackboardBindings.get());
	}
	{
		Utility::Tests::FUtilityProfileFixture Ranged; Ranged.Settings.Id = 232; Ranged.Facts[0].Minimum = 0.5; Ranged.Facts[0].DefaultValue = 0.75; Ranged.Options[0].Considerations[0].Minimum = 0.5F;
		Utility::FUtilityRuntimeProfileLease RangedProfile; BB_REQUIRE(!Utility::FUtilityRuntimeProfile::Cook(Ranged.Definition(), RangedProfile));
		FRuntimeBlackboardBindingRow RangedRow; RangedRow.Field = F.Bundle->GetAgentLayout().FindKey("Number")->Id;
		RangedRow.Type = Blackboard::EBlackboardValueType::Float32; RangedRow.UtilityFact = 11; RangedRow.UnavailableBits = std::bit_cast<std::uint32_t>(0.25F);
		FRuntimeBlackboardBindingTemplate RangedTemplate; RangedTemplate.Kind = ERuntimeBlackboardBindingKind::UtilityFacts; RangedTemplate.Source = {10, 1, 1};
		RangedTemplate.AgentId = 1; RangedTemplate.BoardId = 1; RangedTemplate.Bundle = F.Bundle->GetKey();
		RangedTemplate.UtilityProfileSchema = RangedProfile->GetCooked().GetSchemaFingerprint(); RangedTemplate.Rows = std::span{&RangedRow, 1};
		const std::array RangedProfiles{RangedProfile}; const FRuntimeBlackboardBindingsInput RangedInput{std::span{&RangedTemplate, 1}, Bundles, RangedProfiles};
		FRuntimeBlackboardBindingsCapacity Sentinel; Sentinel.ReservedBytes = 987; auto Unchanged = Existing;
		const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(FRuntimeBlackboardBindings::Measure(RangedInput, {}, Sentinel) == ERuntimeBlackboardBindingsStatus::InvalidBinding && Sentinel.ReservedBytes == 987
			&& FRuntimeBlackboardBindings::Prepare(RangedInput, {}, Unchanged) == ERuntimeBlackboardBindingsStatus::InvalidBinding && Unchanged.get() == Existing.get()
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
		RangedRow.UnavailableBits = std::bit_cast<std::uint32_t>(0.75F);
		BB_REQUIRE(FRuntimeBlackboardBindings::Measure(RangedInput, {}, Sentinel) == ERuntimeBlackboardBindingsStatus::Ready
			&& FRuntimeBlackboardBindings::Prepare(RangedInput, {}, Unchanged) == ERuntimeBlackboardBindingsStatus::Ready);
	}
	F.Config.Utility.bEnabled = true; F.Config.Utility.NearPeriodTicks = F.Config.Utility.FarPeriodTicks = 1;
	F.Config.Utility.HistoryPerAgent = 0; F.Config.Utility.Capture.MaxCaptures = 0; F.Config.Utility.Catalog.MaxRetainedProfileBytes = 1024 * 1024;
	F.Config.MaxStages = 2; F.Config.MaxStageDependencies = 1; F.Config.MaxReservedBytes = 32 * 1024 * 1024;
	BB_REQUIRE(F.Prepare());
	FAgentRegistrationResult A, B; const auto Source = F.Ports[0].Source;
	const std::array<Utility::FUtilityFactSample, 1> External{{{11, Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::OwnBody, 0.25}}};
	BB_REQUIRE(!F.Runtime.RegisterUtilityAgent(F.Owner, {Source, 1}, {Profile}, A) && !F.Runtime.RegisterUtilityAgent(F.Owner, {Source, 2}, {Profile}, B)
		&& !F.Runtime.SetUtilityFacts(F.Owner, A.Handle, External) && !F.Runtime.SetUtilityFacts(F.Owner, B.Handle, External));
	const FRuntimeBoardWriterBinding Writer{3, EBlackboardWriterBinding::ExternalPeer, Source, 0};
	FRuntimeBlackboardCommand Register; Register.Kind = ERuntimeBlackboardCommand::RegisterSubject; Register.Subject.Id = 999;
	Register.Board.Id = 9; Register.BoardKind = Blackboard::EBlackboardKind::Squad; Register.Bundle = F.Bundle->GetKey(); Register.Writers = std::span{&Writer, 1};
	FRuntimeBlackboardReply Reply;
	BB_REQUIRE(F.Call(0, Register, Reply) && Reply.Disposition == EBlackboardDisposition::Ready);
	const auto Board = Reply.Board; const auto Subject = Reply.Subject;
	BB_REQUIRE(IntegrationChoice(F.Runtime, F.Owner, A.Handle, 99) && IntegrationChoice(F.Runtime, F.Owner, B.Handle, 99));
	FRuntimeBoardFieldValue Value{Row.Field, {Blackboard::EBlackboardValueType::Bool, 1}};
	FRuntimeBlackboardCommand Write; Write.Kind = ERuntimeBlackboardCommand::WriteBatch; Write.Board = Board; Write.Bundle = F.Bundle->GetKey(); Write.Writes = std::span{&Value, 1};
	BB_REQUIRE(F.Call(0, Write, Reply) && Reply.Disposition == EBlackboardDisposition::Ready
		&& IntegrationChoice(F.Runtime, F.Owner, A.Handle, 75) && IntegrationChoice(F.Runtime, F.Owner, B.Handle, 75));
	const std::array<Utility::FUtilityFactSample, 2> Conflict{{{14, Utility::EUtilityFactType::Bool, Utility::EUtilityFactSource::OwnBody, 0},
		{11, Utility::EUtilityFactType::Float32, Utility::EUtilityFactSource::OwnBody, 0.9}}};
	BB_REQUIRE(F.Runtime.SetUtilityFacts(F.Owner, A.Handle, Conflict).Status == ERuntimeStatus::UtilityFailure && F.Step()
		&& IntegrationChoice(F.Runtime, F.Owner, A.Handle, 75));
	BB_REQUIRE(F.Runtime.SetUtilityPreferredProfile(F.Owner, A.Handle, BadProfile).Status == ERuntimeStatus::UtilityFailure && F.Step()
		&& IntegrationChoice(F.Runtime, F.Owner, A.Handle, 75));
	BB_REQUIRE(F.Call(1, Write, Reply) && Reply.Disposition == EBlackboardDisposition::Forbidden && IntegrationChoice(F.Runtime, F.Owner, B.Handle, 75));
	FRuntimeBlackboardCommand Remove; Remove.Kind = ERuntimeBlackboardCommand::RemoveSubject; Remove.Subject = Subject;
	BB_REQUIRE(F.Call(0, Remove, Reply) && Reply.Disposition == EBlackboardDisposition::Ready && IntegrationChoice(F.Runtime, F.Owner, A.Handle, 99)
		&& IntegrationChoice(F.Runtime, F.Owner, B.Handle, 99));
	BB_REQUIRE(F.Call(0, Register, Reply) && Reply.Disposition == EBlackboardDisposition::Ready && Reply.Subject.Incarnation != Subject.Incarnation);
	Write.Board = Reply.Board;
	BB_REQUIRE(IntegrationChoice(F.Runtime, F.Owner, A.Handle, 99) && F.Call(0, Write, Reply) && Reply.Disposition == EBlackboardDisposition::Ready);
	BB_REQUIRE(F.Runtime.RemoveAgent(F.Owner, A.Handle) == ERuntimeStatus::Ready && !F.Runtime.RegisterUtilityAgent(F.Owner, {Source, 1}, {Profile}, A) && F.Step()
		&& IntegrationChoice(F.Runtime, F.Owner, A.Handle, 99) && IntegrationChoice(F.Runtime, F.Owner, B.Handle, 75));
	BB_REQUIRE(!F.Runtime.SetUtilityFacts(F.Owner, A.Handle, External) && F.Step() && IntegrationChoice(F.Runtime, F.Owner, A.Handle, 75));
	BB_REQUIRE(AITransport::Tests::AllocationProbe::Calibrate());
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts(); AITransport::Tests::AllocationProbe::Begin();
	bool Good = true;
	{
		RuntimeSupport::FAllocationFailureScope Fail(0);
		for (unsigned Index = 0; Index < 100; ++Index) { Value.Value.Bits = Index & 1; Good &= F.Call(0, Write, Reply) && Reply.Disposition == EBlackboardDisposition::Ready; }
	}
	const auto Allocations = AITransport::Tests::AllocationProbe::End();
	BB_REQUIRE(Good && !Allocations && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && F.Runtime.Stop() == ERuntimeStatus::Ready);
	return true;
}
class FBlackboardIntegrationCounter final : public IRuntimeStage
{
public:
	std::uint64_t Calls = 0;
	std::uint64_t RetainedBytes() const noexcept override { return RuntimeSupport::SharedAllocationSize<FBlackboardIntegrationCounter>(); }
	void ResetForInstance() noexcept override { Calls = 0; }
	ERuntimeStatus Execute(FStageContext&) noexcept override
	{
		++Calls; return std::fegetround() == FE_TONEAREST ? ERuntimeStatus::Ready : ERuntimeStatus::FloatingPointEnvironmentFailure;
	}
};
bool IntegrationConfiguration()
{
	const auto Bundle = IntegrationBundle(); BB_REQUIRE(Bundle);
	FRuntimeBlackboardBindingRow Row; Row.Field = Bundle->GetAgentLayout().FindKey("Available")->Id; Row.Writer = 1;
	FRuntimeBlackboardBindingTemplate Template; Template.Source = {10, 1, 1}; Template.AgentId = 1; Template.BoardId = 1; Template.AudienceId = 77;
	Template.Bundle = Bundle->GetKey(); Template.Rows = std::span{&Row, 1};
	const std::array Bundles{Bundle}; const FRuntimeBlackboardBindingsInput Input{std::span{&Template, 1}, Bundles, {}};
	FRuntimeBlackboardBindingsLease Lease, Equal;
	BB_REQUIRE(FRuntimeBlackboardBindings::Prepare(Input, {}, Lease) == ERuntimeBlackboardBindingsStatus::Ready && FRuntimeBlackboardBindings::Prepare(Input, {}, Equal) == ERuntimeBlackboardBindingsStatus::Ready);
	FRuntimeConfig Empty, Disabled, Other; FRuntimeCapacity Base, Definition;
	Disabled.BlackboardBindings = Lease; Other.BlackboardBindings = Equal;
	BB_REQUIRE(Disabled == Other && FRuntimeInstance::Measure(Empty, Base) == ERuntimeStatus::Ready && FRuntimeInstance::Measure(Disabled, Definition) == ERuntimeStatus::Ready
		&& Definition.BlackboardBindingBytes == Lease->GetRetainedBytes() && Definition.ReservedBytes == Base.ReservedBytes + Lease->GetRetainedBytes()
		&& Definition.BlackboardBytes == 0 && Definition.ConditionBundleBytes == 0);
	std::uint64_t EmptyAllocations = 0;
	{
		FRuntimeInstance Runtime; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(Runtime.Prepare(Empty) == ERuntimeStatus::Ready); EmptyAllocations = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	}
	{
		FRuntimeInstance Runtime; Disabled.MaxReservedBytes = Definition.ReservedBytes; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(Runtime.Prepare(Disabled) == ERuntimeStatus::Ready && RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts == EmptyAllocations);
		FRuntimeObservation Before, After; BB_REQUIRE(Runtime.TryObserve(Before) == ERuntimeStatus::Ready); --Disabled.MaxReservedBytes;
		const auto BeforeInvalid = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(Runtime.Prepare(Disabled) == ERuntimeStatus::CapacityExceeded && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeInvalid
			&& Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
	}
	FBlackboardTestFixture Fixture; auto Config = Fixture.Config; Config.BlackboardBindings = Lease; Config.Beliefs.bEnabled = true;
	Config.Beliefs.MaxAudiences = 2; Config.Beliefs.MaxSources = 2; Config.Beliefs.MaxAudiencesPerSource = 1;
	Config.MaxStages = 2; Config.MaxStageDependencies = 1; Config.MaxStageOutputBytes = Config.Beliefs.MaxPublicationBytes;
	Config.MaxReservedBytes = 64 * 1024 * 1024;
	FRuntimeCapacity Capacity; BB_REQUIRE(FRuntimeInstance::Measure(Config, Capacity) == ERuntimeStatus::Ready);
	std::uint64_t Sites = 0;
	{
		FRuntimeInstance Runtime; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::Ready); Sites = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Attempts;
	}
	for (std::uint64_t Index = 0; Index < Sites; ++Index)
	{
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeObservation Before, After;
		BB_REQUIRE(Runtime.Prepare(Empty) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready && Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
		{
			RuntimeSupport::FAllocationFailureScope Fail(Index);
			BB_REQUIRE(Runtime.Prepare(Config) == ERuntimeStatus::AllocationFailure && Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After);
		}
		BB_REQUIRE(Runtime.Start(Owner) == ERuntimeStatus::Ready && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	{
		auto All = Config; All.Utility.bEnabled = All.Spatial.bEnabled = All.Stimulus.bEnabled = All.Hearing.bEnabled = All.Vision.bEnabled = All.Attention.bEnabled = true;
		All.MaxStages = 9; All.MaxStageDependencies = 16; All.MaxReservedBytes = 512ULL * 1024 * 1024; All.StageBudget = 0;
		All.Attention.MaxSources = All.Beliefs.MaxSources; All.Attention.MaxAudiences = All.Beliefs.MaxAudiences; All.Attention.MaxAudiencesPerSource = All.Beliefs.MaxAudiencesPerSource;
		All.Stimulus.CategoryCount = 1; All.Stimulus.Categories[0] = {7, StimulusBus::EStimulusKind::Sound, 0, 0, 1};
		All.Hearing.CategoryCount = 1; All.Hearing.Categories[0] = {2, Hearing::EHearingBand::Low, 1000, 0, 0};
		Attention::FAttentionCategory Category; Category.Id = 2; Attention::FAttentionProfile Profile; Profile.Categories = std::span{&Category, 1};
		BB_REQUIRE(Attention::FAttention::PrepareProfile(Profile, All.Attention.Profile) == Attention::EAttentionStatus::Ok);
		auto Counter = RuntimeSupport::TryMakeShared<FBlackboardIntegrationCounter>(); BB_REQUIRE(Counter);
		const FStageRegistration Registration{{99, 0, 1, 1, 0, EStageWorkClass::Normal}, Counter};
		FRuntimeInstance Runtime; FRuntimeOwner Owner; FRuntimeAdvanceResult Advance;
		BB_REQUIRE(Runtime.Prepare(All, std::span{&Registration, 1}) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Runtime.StepTicks(Owner, 1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready && Counter->Calls == 0);
		for (auto Stage : {UtilityStageId, SpatialStageId, StimulusStageId, HearingStageId, VisionStageId, AttentionStageId, BeliefsStageId, BlackboardStageId})
		{
			FStageObservation Observation; BB_REQUIRE(Runtime.ReadStageObservation(Owner, Stage, Observation) == ERuntimeStatus::Ready && Observation.ExecutionCount == 1);
		}
		BB_REQUIRE(Runtime.SetStageBudget(Owner, UINT32_MAX - 7) == ERuntimeStatus::CapacityExceeded && Runtime.SetStageBudget(Owner, 1) == ERuntimeStatus::Ready
			&& Runtime.StepTicks(Owner, 1, Advance) == ERuntimeStatus::Ready && Advance.FirstFailure == ERuntimeStatus::Ready && Counter->Calls == 1 && Runtime.Stop() == ERuntimeStatus::Ready);
	}
	{
		FBlackboardTestFixture SeedFixture; auto SeedConfig = SeedFixture.Config;
		SeedConfig.Admission.MaxStreams = 1; SeedConfig.Admission.TraceRecordsPerStream = 8; SeedConfig.Admission.MaxReplayRecords = 16;
		FRuntimeInstance TemplateRuntime; FRuntimeOwner TemplateOwner; FPerceptionReplaySetup Setup;
		BB_REQUIRE(TemplateRuntime.Prepare(SeedConfig) == ERuntimeStatus::Ready && TemplateRuntime.Start(TemplateOwner) == ERuntimeStatus::Ready
			&& TemplateRuntime.BeginPerceptionRecording(TemplateOwner) == ERuntimeStatus::Ready && TemplateRuntime.Stop() == ERuntimeStatus::Ready
			&& TemplateRuntime.ReadPerceptionReplaySetup(TemplateOwner, Setup) == ERuntimeStatus::Ready);
		std::array<FAdmissionControlRecord, 8> Controls; std::size_t Count = 0;
		while (Count < Controls.size())
		{
			const auto Status = TemplateRuntime.TryExtractAdmissionControl(TemplateOwner, Controls[Count]);
			if (Status == ERuntimeStatus::Empty) { break; } BB_REQUIRE(Status == ERuntimeStatus::Ready); ++Count;
		}
		Setup.Blackboard.NextBoard = UINT64_MAX; Setup.InitialNextAgentOrdinal = UINT64_MAX;
		FRuntimeInstance Runtime; FRuntimeOwner Owner;
		BB_REQUIRE(Runtime.Prepare(SeedConfig) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready
			&& Runtime.PreparePerceptionReplay(Owner, Setup, {}, std::span{Controls}.first(Count)) == ERuntimeStatus::Ready
			&& Runtime.Prepare(SeedConfig) == ERuntimeStatus::Ready && Runtime.Start(Owner) == ERuntimeStatus::Ready);
		FAgentRegistrationResult Output; Output.Key.Id = 987; const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		BB_REQUIRE(Runtime.RegisterAgent(Owner, {{10, 1, 1}, 1}, Output) == ERuntimeStatus::GenerationExhausted && Output.Key.Id == 987
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts && Runtime.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready
			&& Runtime.Stop() == ERuntimeStatus::Ready && Runtime.ReadPerceptionReplaySetup(Owner, Setup) == ERuntimeStatus::Ready
			&& Setup.Blackboard.NextBoard == UINT64_MAX && Setup.InitialNextAgentOrdinal == UINT64_MAX);
	}
	std::printf("Blackboard parent preparation sites=%llu reserved=%llu board=%llu bindings=%llu\n", static_cast<unsigned long long>(Sites),
		static_cast<unsigned long long>(Capacity.ReservedBytes), static_cast<unsigned long long>(Capacity.BlackboardBytes), static_cast<unsigned long long>(Capacity.BlackboardBindingBytes));
	return true;
}
bool IntegrationFloatingPoint()
{
#if defined(_M_X64) || defined(__x86_64__)
	{
		FBlackboardTestFixture F; F.Bundle = IntegrationBundle(); BB_REQUIRE(F.Bundle);
		Utility::Tests::FUtilityProfileFixture Definition; Definition.Settings.Id = 233;
		Definition.Facts[0].Minimum = std::ldexp(1.0, -128); Definition.Facts[0].DefaultValue = std::ldexp(1.0, -127);
		Definition.Options[0].Considerations[0].Minimum = 0.5F;
		Utility::FUtilityRuntimeProfileLease Profile; BB_REQUIRE(!Utility::FUtilityRuntimeProfile::Cook(Definition.Definition(), Profile));
		FRuntimeBlackboardBindingRow Row; Row.Field = F.Bundle->GetAgentLayout().FindKey("Number")->Id;
		Row.Type = Blackboard::EBlackboardValueType::Float32; Row.UtilityFact = 11; Row.UnavailableBits = 0x00400000;
		FRuntimeBlackboardBindingTemplate Template; Template.Kind = ERuntimeBlackboardBindingKind::UtilityFacts; Template.Source = {10, 1, 1};
		Template.AgentId = 1; Template.BoardId = 1; Template.Bundle = F.Bundle->GetKey(); Template.UtilityProfileSchema = Profile->GetCooked().GetSchemaFingerprint();
		Template.Rows = std::span{&Row, 1}; const std::array Bundles{F.Bundle}; const std::array Profiles{Profile};
		BB_REQUIRE(FRuntimeBlackboardBindings::Prepare({std::span{&Template, 1}, Bundles, Profiles}, {}, F.Config.BlackboardBindings) == ERuntimeBlackboardBindingsStatus::Ready);
		F.Config.Utility.bEnabled = true; F.Config.Utility.HistoryPerAgent = 0; F.Config.Utility.Capture.MaxCaptures = 0;
		F.Config.Utility.Catalog.MaxRetainedProfileBytes = 1024 * 1024; F.Config.MaxStages = 2; F.Config.MaxStageDependencies = 1;
		F.Config.MaxReservedBytes = 32 * 1024 * 1024; BB_REQUIRE(F.Prepare());
		RuntimeSupport::FScopedFloatingPointEnvironment CallerRestore; BB_REQUIRE(CallerRestore.GetStatus() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready);
		BB_REQUIRE(std::fesetround(FE_DOWNWARD) == 0); _mm_setcsr(_mm_getcsr() | 0x8040);
		BB_REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0 && std::feraiseexcept(FE_DIVBYZERO) == 0);
		const auto Controls = _mm_getcsr(); const auto Exceptions = std::fetestexcept(FE_ALL_EXCEPT);
		auto Preserved = [&]() { return _mm_getcsr() == Controls && std::fegetround() == FE_DOWNWARD && std::fetestexcept(FE_ALL_EXCEPT) == Exceptions; };
		FAgentRegistrationResult Agent;
		BB_REQUIRE(!F.Runtime.RegisterUtilityAgent(F.Owner, {{10, 1, 1}, 1}, {Profile}, Agent) && Preserved());
		BB_REQUIRE(!F.Runtime.SetUtilityPreferredProfile(F.Owner, Agent.Handle, Profile) && Preserved());
		const std::array<Utility::FUtilityFactSample, 1> Facts{{{14, Utility::EUtilityFactType::Bool, Utility::EUtilityFactSource::OwnBody, 0}}};
		BB_REQUIRE(!F.Runtime.SetUtilityFacts(F.Owner, Agent.Handle, Facts) && Preserved());
		BB_REQUIRE(CallerRestore.Restore() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready && F.Runtime.Stop() == ERuntimeStatus::Ready);
	}
	for (int Rounding : {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO})
	{
		for (std::uint32_t Mode = 0; Mode < 4; ++Mode)
		{
			FBlackboardTestFixture F; F.Bundle = IntegrationBundle(); BB_REQUIRE(F.Bundle && F.Prepare());
			const std::array<FRuntimeBoardWriterBinding, 2> Writers{{{1, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0}, {2, EBlackboardWriterBinding::ExternalPeer, F.Ports[0].Source, 0}}};
			FRuntimeBlackboardCommand Register; Register.Kind = ERuntimeBlackboardCommand::RegisterSubject; Register.Subject.Id = 7; Register.Board.Id = 1;
			Register.Bundle = F.Bundle->GetKey(); Register.Writers = Writers;
			const FRuntimeBoardKey Board{{F.Ports[0].Source, 7, 1}, 1, 1};
			FRuntimeBoardFieldValue Value{F.Bundle->GetAgentLayout().FindKey("Number")->Id, {Blackboard::EBlackboardValueType::Float32, 0x00400000}};
			FRuntimeBlackboardCommand Write; Write.Kind = ERuntimeBlackboardCommand::WriteBatch; Write.Board = Board; Write.Bundle = F.Bundle->GetKey(); Write.Writes = std::span{&Value, 1};
			FRuntimeBlackboardCommand Evaluate; Evaluate.Kind = ERuntimeBlackboardCommand::Evaluate; Evaluate.Board = Board; Evaluate.Program = 2;
			BB_REQUIRE(F.Ports[0].Send(Register) && F.Ports[0].Send(Write) && F.Ports[0].Send(Evaluate));
			RuntimeSupport::FScopedFloatingPointEnvironment CallerRestore; BB_REQUIRE(CallerRestore.GetStatus() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready);
			BB_REQUIRE(std::fesetround(Rounding) == 0);
			_mm_setcsr(_mm_getcsr() | ((Mode & 1) ? 0x8000 : 0) | ((Mode & 2) ? 0x0040 : 0));
			const auto Controls = _mm_getcsr(); const auto Round = std::fegetround();
			FRuntimeObservation Before, After; BB_REQUIRE(F.Runtime.TryObserve(Before) == ERuntimeStatus::Ready);
			for (auto Point : {RuntimeSupport::EFloatingPointEntryFailure::AfterPreMask, RuntimeSupport::EFloatingPointEntryFailure::AfterHoldExcept,
				RuntimeSupport::EFloatingPointEntryFailure::AfterSetRounding, RuntimeSupport::EFloatingPointEntryFailure::AfterSetMxcsr})
			{
				RuntimeSupport::FScopedFloatingPointEntryFailure Failure(Point); FRuntimeAdvanceResult Out; Out.Steps = 987;
				BB_REQUIRE(F.Runtime.StepTicks(F.Owner, 1, Out) == ERuntimeStatus::FloatingPointEnvironmentFailure && Out.Steps == 987
					&& F.Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After && _mm_getcsr() == Controls && std::fegetround() == Round);
				BB_REQUIRE(F.Runtime.Advance(F.Owner, 1.0 / 70.0, Out) == ERuntimeStatus::FloatingPointEnvironmentFailure && Out.Steps == 987
					&& F.Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After && _mm_getcsr() == Controls && std::fegetround() == Round);
			}
			BB_REQUIRE(F.Step() && _mm_getcsr() == Controls && std::fegetround() == Round);
			BB_REQUIRE(F.Runtime.TryObserve(Before) == ERuntimeStatus::Ready); FRuntimeAdvanceResult Rejected; Rejected.Steps = 987;
			BB_REQUIRE(F.Runtime.Advance(F.Owner, (std::numeric_limits<double>::quiet_NaN)(), Rejected) == ERuntimeStatus::InvalidDelta
				&& F.Runtime.StepTicks({}, 1, Rejected) == ERuntimeStatus::StaleOwner && Rejected.Steps == 987
				&& F.Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After && _mm_getcsr() == Controls && std::fegetround() == Round);
			FRuntimeBlackboardReply Reply;
			BB_REQUIRE(F.Ports[0].Receive(Reply) && Reply.Disposition == EBlackboardDisposition::Ready && F.Ports[0].Receive(Reply)
				&& Reply.Disposition == EBlackboardDisposition::Ready && F.Ports[0].Receive(Reply) && Reply.Disposition == EBlackboardDisposition::Ready
				&& Reply.Evaluation.ResultBits == 0x3f800000);
			BB_REQUIRE(CallerRestore.Restore() == RuntimeSupport::EFloatingPointEnvironmentStatus::Ready && F.Runtime.Stop() == ERuntimeStatus::Ready);
		}
	}
	return true;
#else
	RuntimeSupport::FScopedFloatingPointEnvironment Environment;
	return Environment.GetStatus() == RuntimeSupport::EFloatingPointEnvironmentStatus::Unsupported;
#endif
}
}
int main(int Argc, char** Argv)
{
	using namespace Nexus::AIRuntime::Tests;
	if (Argc != 2) { return 2; } const std::string_view Case = Argv[1];
	if (Case == "config") { return IntegrationConfiguration() ? 0 : 1; }
	if (Case == "catalog") { return IntegrationCatalog() ? 0 : 1; }
	if (Case == "mapping") { return IntegrationMappings() ? 0 : 1; }
	if (Case == "floating") { return IntegrationFloatingPoint() ? 0 : 1; }
	return 2;
}
