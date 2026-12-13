#include "AIRuntime/RuntimeInstance.h"
#include "AIRuntime/RuntimeSimulationTime.h"
#include "AIRuntime/RuntimeProviders.h"
#include "RuntimeHearingData.h"
#include "RuntimeCognitionData.h"
#include "RuntimeVisionData.h"
#include "Vision/Vision.h"
#include "Vision/VisionRayPort.h"
#include "Vision/Data/Structs/VisionFrame.h"
#include "Vision/Data/Structs/VisionCounters.h"
#include "Beliefs/Beliefs.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace
{
using namespace Nexus;
using namespace Nexus::AIRuntime;
constexpr auto Exhausted = UINT64_MAX;
constexpr FAgentSourceKey Owner{11, 12, 13};
void Require(bool Passed, const char* Message)
{
	if (!Passed)
	{
		std::fprintf(stderr, "Seed continuity: %s\n", Message);
		std::exit(1);
	}
}
template<class T> struct FSaved
{
	std::array<std::byte, sizeof(T)> Bytes;
	explicit FSaved(const T& Value)
	{
		std::memcpy(Bytes.data(), &Value, sizeof(T));
	}
	bool Matches(const T& Value) const
	{
		return std::memcmp(Bytes.data(), &Value, sizeof(T)) == 0;
	}
};
FRuntimeHearingConfig HearingConfig()
{
	FRuntimeHearingConfig C;
	C.bEnabled = true;
	C.MaxSources = 1;
	C.MaxListeners = C.MaxListenersPerSource = 2;
	C.MaxSampleHistoryPerListener = 4;
	C.MaxPendingPairs = C.MaxPathFacts = C.MaxResults = C.MaxResultsPerSource = 4;
	C.MaxInputEvents = C.MaxInputAmbientControls = 4;
	C.CategoryCount = 1;
	C.Categories[0] = {1, Hearing::EHearingBand::Low, 10000, 0, 0};
	C.PathPolicy = EHearingPathPolicy::Flat;
	return C;
}
FHearingListenerSample HearingSample(std::uint64_t Tick)
{
	FHearingListenerSample Sample;
	Sample.Tick = Tick;
	Sample.Revision = Tick + 1;
	Sample.Position = {1, 0, 0};
	Require(SimulationTickToMicroseconds(Tick, 70, 1, Sample.Reception.SampleTimeUs) == ERuntimeStatus::Ready, "sample clock");
	return Sample;
}
void HearingSeeds()
{
	FRuntimeHearingState State;
	const auto C = HearingConfig();
	Require(State.Prepare(C, 1, 1, 70, 1) == ERuntimeStatus::Ready, "prepare hearing");
	Require(State.SetSeeds({Exhausted - 1, Exhausted - 1}) == ERuntimeStatus::Ready, "last hearing identity seeds");
	Require(State.SetSeeds({0, 1}) == ERuntimeStatus::InvalidConfiguration
		&& State.GetSeeds() == FRuntimeHearingSeeds{Exhausted - 1, Exhausted - 1}, "hearing zero rejected without seed mutation");
	FHearingCommandView Register;
	Register.Kind = EHearingCommand::RegisterListener;
	Register.ListenerId = 1;
	Register.Sample = HearingSample(0);
	const auto Registered = State.Data->Command(Owner, Register, 0);
	Require(Registered.Disposition == EHearingDisposition::Ready && Registered.Listener.Incarnation == Exhausted - 1
		&& State.GetSeeds().NextListener == Exhausted, "last hearing registration naturally reaches exhausted sentinel");
	std::array<std::byte, HearingAcousticPayloadBytes> Acoustic{};
	std::size_t Written = 0;
	Require(EncodeHearingAcousticPayload({1, 80}, Acoustic, Written) == ERuntimeStatus::Ready, "acoustic evidence");
	FStimulusFrameEvent Event;
	Event.Source = {21, 22, 23};
	Event.Input.Emitter = Event.Input.Generation = Event.Input.Sequence = Event.Input.EmissionTick = 1;
	Event.Input.Category = 1;
	Event.Input.Payload = Acoustic;
	Require(SimulationTickToMicroseconds(1, 70, 1, Event.EmissionTimeUs) == ERuntimeStatus::Ready, "sound clock");
	FStimulusFrameView Frame;
	Frame.Tick = 1;
	Frame.Events = {&Event, 1};
	State.Data->Intake(Frame);
	FHearingCommandView Update;
	Update.Kind = EHearingCommand::UpdateListener;
	Update.ListenerId = 1;
	Update.ListenerIncarnation = Registered.Listener.Incarnation;
	Update.Sample = HearingSample(2);
	Require(State.Data->Command(Owner, Update, 2).Disposition == EHearingDisposition::Ready, "receiver update");
	State.Data->Process(2);
	Require(State.GetSeeds().NextResult == Exhausted, "last hearing result reservation naturally reaches exhausted sentinel");
	Register.ListenerId = 2;
	Register.Sample = HearingSample(2);
	Require(State.Data->Command(Owner, Register, 2).Disposition == EHearingDisposition::IdentityExhausted, "new listener refuses exhaustion");
	FHearingCommandView Remove;
	Remove.Kind = EHearingCommand::RemoveListener;
	Remove.ListenerId = 1;
	Remove.ListenerIncarnation = Registered.Listener.Incarnation;
	Require(State.Data->Command(Owner, Remove, 2).Disposition == EHearingDisposition::Ready, "exhausted listener removal remains usable");
	FHearingCommandView Read;
	Read.Kind = EHearingCommand::ReadResult;
	Read.ResultOrdinal = Exhausted - 1;
	Require(State.Data->Command(Owner, Read, 2).Disposition == EHearingDisposition::Ready, "last result remains readable after receiver removal");
	FRuntimeHearingState Cold;
	Require(Cold.Prepare(C, 2, 1, 70, 1) == ERuntimeStatus::Ready && Cold.SetSeeds(State.GetSeeds()) == ERuntimeStatus::Ready, "cold hearing accepts exhausted output");
	Require(Cold.SetSeeds({Exhausted - 1, Exhausted}) == ERuntimeStatus::InvalidConfiguration
		&& Cold.GetSeeds() == State.GetSeeds(), "hearing monotonic fence remains");
	State.Shutdown();
	Require(State.Prepare(C, 1, 2, 70, 1) == ERuntimeStatus::Ready && State.GetSeeds() == Cold.GetSeeds(), "hearing stop and prepare carry exhausted state");
}
void CognitionSeeds()
{
	FRuntimeAttentionConfig A;
	FRuntimeBeliefsConfig B;
	B.bEnabled = true;
	B.HearingPolicy = EBeliefHearingPolicy::Immediate;
	B.MaxSources = 1;
	B.MaxAudiences = B.MaxAudiencesPerSource = 2;
	FRuntimeCognitionState State;
	const FRuntimeCognitionSeeds Initial{Exhausted - 1, Exhausted - 1, Exhausted};
	Require(State.Prepare(A, B, 1, 1, 70, 1, {}, Initial) == ERuntimeStatus::Ready, "prepare cognition with exhausted intake ordinal");
	Require(State.SetSeeds({0, Exhausted - 1, Exhausted}) == ERuntimeStatus::InvalidConfiguration
		&& State.GetSeeds() == Initial, "cognition zero preserves seed triple");
	FRuntimeAttentionCommand Register;
	Register.Kind = ERuntimeAttentionCommand::RegisterAudience;
	Register.Audience.Id = 1;
	Register.HearingListener = {Owner, 1, 1};
	const auto Registered = State.Data->Command(Owner, Register);
	Require(Registered.Disposition == ECognitionDisposition::Ready && Registered.Audience.Incarnation == Exhausted - 1
		&& State.GetSeeds().NextAudience == Exhausted, "last audience naturally reaches exhausted sentinel");
	State.Data->NowUs = 10;
	FHearingTerminalResult Heard;
	Heard.Ordinal = 1;
	Heard.Listener = Register.HearingListener;
	Heard.Sound = {{21, 22, 23}, 1, 1, 1};
	Heard.Disposition = EHearingDisposition::Heard;
	Heard.Propagation.ArrivalUs = 1;
	Heard.ReceptionSampleUs = 2;
	Heard.Localization.emplace();
	Heard.Localization->Direction = {1, 0, 0};
	Heard.Localization->AngularSigmaRad = .2;
	Heard.Localization->MinRangeM = 1;
	Heard.Localization->MaxRangeM = 2;
	Heard.Localization->Confidence = .8;
	Heard.Localization->SampleUs = 1;
	FHearingFrameView HearingFrame;
	HearingFrame.Receptions = {&Heard, 1};
	State.Data->Capture(HearingFrame);
	Require(State.GetSeeds().NextCue == Exhausted && State.Data->Counters.Captured == 1, "last accepted hearing cue naturally reaches exhausted sentinel");
	Heard.Ordinal = 2;
	Heard.Sound.Sequence = 2;
	State.Data->Capture(HearingFrame);
	Require(State.GetSeeds().NextCue == Exhausted && State.Data->Counters.Captured == 1, "exhausted cue capture never wraps or consumes identity");
	Register.Audience.Id = 2;
	Require(State.Data->Command(Owner, Register).Disposition == ECognitionDisposition::IdentityExhausted, "new audience refuses exhaustion");
	FRuntimeAttentionCommand Remove;
	Remove.Kind = ERuntimeAttentionCommand::RemoveAudience;
	Remove.Audience = Registered.Audience;
	Require(State.Data->Command(Owner, Remove).Disposition == ECognitionDisposition::Ready, "audience removal remains usable");
	FRuntimeCognitionState Cold;
	Require(Cold.Prepare(A, B, 2, 1, 70, 1, {}, State.GetSeeds()) == ERuntimeStatus::Ready
		&& Cold.GetSeeds() == FRuntimeCognitionSeeds{Exhausted, Exhausted, Exhausted}, "cold cognition preserves every exhausted counter");
	Require(Cold.SetSeeds({Exhausted - 1, Exhausted, Exhausted}) == ERuntimeStatus::InvalidConfiguration, "cognition monotonic fence remains");
	Require(State.Shutdown(1) == ERuntimeStatus::Ready, "exhausted cognition shutdown");
}
class FOneRayPort final : public Vision::IVisionRayPort
{
public:
	std::uint64_t Sequence = 0, Ticket = 0;
	std::size_t Submissions = 0;
	Vision::EVisionSubmitStatus Submit(Vision::FVisionSequence InTicket, std::span<const Vision::FVisionRayRequest> Requests) noexcept override
	{
		Require(Requests.size() == 1, "one-ray workload");
		Ticket = InTicket;
		Sequence = Requests[0].Sequence;
		++Submissions;
		return Vision::EVisionSubmitStatus::Accepted;
	}
	Vision::FVisionPoll Poll(Vision::FVisionSequence InTicket, std::span<Vision::FVisionRayResult> Results) noexcept override
	{
		if (InTicket != Ticket || !Ticket) { return {Vision::EVisionPollStatus::Pending, 0}; }
		Require(!Results.empty(), "prepared result buffer");
		Results[0] = {Sequence, Vision::EVisionRayOutcome::Clear, 1};
		Ticket = 0;
		return {Vision::EVisionPollStatus::Complete, 1};
	}
	void RequestCancel(Vision::FVisionSequence) noexcept override {}
};
Vision::FVisionProfile VisionProfile()
{
	Vision::FVisionProfile P;
	P.Limits.MaxObservers = P.Limits.MaxTargets = P.Limits.MaxPairs = P.Limits.MaxCandidateVisits = 1;
	P.Limits.MaxRaysPerFrame = P.Limits.MaxOutstandingBatches = P.Limits.MaxBodyPoints = 1;
	P.Limits.EngagedReserve = 0;
	P.NearCandidates = P.FarCandidates = 1;
	return P;
}
void VisionSeeds()
{
	const auto Profile = VisionProfile();
	Vision::FVision Core;
	FOneRayPort Port;
	Require(Core.Prepare(Profile) == Vision::EVisionStatus::Ok
		&& Core.SetInitialIdentitySeeds({Exhausted - 2, 1}) == Vision::EVisionStatus::Ok, "prepare final natural vision sequence");
	Vision::FVisionTarget Target;
	Target.Entity = {2, 1};
	Target.Points[0] = {30, 0, 0};
	const Vision::FVisionCandidateRef Reference{Target.Entity, 0};
	Vision::FVisionObserver Observer;
	Observer.Entity = {1, 1};
	Observer.Audience = 1;
	Observer.Nearby = {&Reference, 1};
	const Vision::FVisionFrame Frame{1, 0, {&Observer, 1}, {&Target, 1}};
	Require(Core.Update(Frame, Port) == Vision::EVisionStatus::Ok && Port.Submissions == 1
		&& Core.ReadIdentitySeeds().NextSequence == Exhausted, "one ray plus ticket naturally consumes MAX minus two through MAX");
	const auto Seeds = Core.ReadIdentitySeeds();
	Require(Core.Update({2, 1, {&Observer, 1}, {&Target, 1}}, Port) == Vision::EVisionStatus::SequenceExhausted
		&& Core.ReadIdentitySeeds() == Seeds && Port.Submissions == 1, "exhausted ray sequence refuses new work without mutation");
	Require(Core.Shutdown(Port) == Vision::EVisionStatus::Ok && Core.ResetAfterDrain() == Vision::EVisionStatus::Ok, "natural exhaustion drains and resets");
	Vision::FVision Cold;
	Require(Cold.Prepare(Profile) == Vision::EVisionStatus::Ok && Cold.SetInitialIdentitySeeds(Seeds) == Vision::EVisionStatus::Ok, "cold vision accepts naturally exhausted ray seed");
	Vision::FVision Observation;
	FOneRayPort UnusedPort;
	Require(Observation.Prepare(Profile) == Vision::EVisionStatus::Ok
		&& Observation.SetInitialIdentitySeeds({1, Exhausted}) == Vision::EVisionStatus::Ok, "explicit exhausted observation seed is safe without claiming natural reachability");
	const auto Counters = Observation.GetCounters();
	const FSaved SavedCounters(Counters);
	Require(Observation.Update(Frame, UnusedPort) == Vision::EVisionStatus::SequenceExhausted
		&& Observation.AdvanceWithoutFrame(1, 0, UnusedPort) == Vision::EVisionStatus::SequenceExhausted
		&& Observation.ReadIdentitySeeds() == Vision::FVisionIdentitySeeds{1, Exhausted}
		&& SavedCounters.Matches(Observation.GetCounters()) && Observation.GetObservations().empty()
		&& Observation.GetTransitions().empty() && UnusedPort.Submissions == 0, "observation reserve guard rejects both entry points before any publication or submission");
	Require(Observation.Shutdown(UnusedPort) == Vision::EVisionStatus::Ok
		&& Observation.ResetAfterDrain() == Vision::EVisionStatus::Ok, "explicit observation exhaustion still shuts down");
	FRuntimeVisionConfig C;
	C.bEnabled = true;
	C.Profile = Profile;
	const FRuntimeVisionSeeds RuntimeSeeds{{Exhausted, Exhausted}, Exhausted, Exhausted};
	FRuntimeVisionState Runtime;
	Require(Runtime.Prepare(C, 1, 1, 70, 1, {}, RuntimeSeeds) == ERuntimeStatus::Ready
		&& Runtime.GetSeeds() == RuntimeSeeds, "runtime vision accepts all guarded exhausted seeds");
	Require(Runtime.SetSeeds({{0, Exhausted}, Exhausted, Exhausted}) == ERuntimeStatus::InvalidConfiguration
		&& Runtime.SetSeeds({{Exhausted - 1, Exhausted}, Exhausted, Exhausted}) == ERuntimeStatus::InvalidConfiguration
		&& Runtime.GetSeeds() == RuntimeSeeds, "runtime vision zero and monotonic fences preserve exhausted state");
	Require(Runtime.Shutdown(0) == ERuntimeStatus::Ready, "runtime vision exhausted shutdown");
}
void IntakeSeeds()
{
	Beliefs::FBeliefIntake Intake;
	Beliefs::FBeliefs Kernel;
	Require(Intake.Prepare({1, 1, 1, 1}, {}) == Beliefs::EBeliefStatus::Ok
		&& Intake.SetInitialSeeds({Exhausted - 1}) == Beliefs::EBeliefStatus::Ok
		&& Kernel.Prepare(1, {}) == Beliefs::EBeliefStatus::Ok, "prepare last intake visual ordinal");
	Require(Intake.SetInitialSeeds({0}) == Beliefs::EBeliefStatus::InvalidSettings
		&& Intake.GetSeeds().NextVisionOrdinal == Exhausted - 1, "intake zero rejected without mutation");
	Beliefs::FBeliefIntakeVisual Visual{1, {7, 1}, 1, 1000, Beliefs::EBeliefEvidenceKind::Identified,
		Beliefs::FBeliefPosition{{8, 0, 0}, .5}, .85, true};
	Beliefs::FBeliefIntakeFrame Frame;
	Frame.NowUs = 2;
	Frame.VisionEpoch = 1;
	Frame.Observations = {&Visual, 1};
	Require(Intake.Update(Frame, Kernel) == Beliefs::EBeliefStatus::Ok && Intake.GetSeeds().NextVisionOrdinal == Exhausted, "last accepted visual evidence naturally reaches exhausted sentinel");
	const auto Before = Intake.GetCounters();
	const FSaved Saved(Before);
	Visual.Sample.RaySequence = 2;
	Visual.SampleUs = 3;
	Frame.NowUs = 4;
	Require(Intake.Update(Frame, Kernel) == Beliefs::EBeliefStatus::GenerationExhausted
		&& Intake.GetSeeds().NextVisionOrdinal == Exhausted && Saved.Matches(Intake.GetCounters()), "new visual evidence refuses exhaustion transactionally");
	Beliefs::FBeliefIntake Cold;
	Require(Cold.Prepare({1, 1, 1, 1}, {}) == Beliefs::EBeliefStatus::Ok
		&& Cold.SetInitialSeeds(Intake.GetSeeds()) == Beliefs::EBeliefStatus::Ok, "cold intake accepts naturally exhausted seed");
	Frame.Observations = {};
	Require(Intake.Update(Frame, Kernel) == Beliefs::EBeliefStatus::Ok, "existing intake evidence still ages after exhaustion");
}
void ProviderSeeds()
{
	FProviderLedger Ledger;
	FProviderLedgerConfig Config;
	Config.MaxBindings = Config.MaxTicketsPerBinding = 1;
	Require(Ledger.Prepare(Config, Exhausted - 1) == EProviderStatus::Ready, "prepare final provider incarnation");
	const FProviderDescriptor Descriptor{17, EProviderMode::ExternalAsync, 1, EProviderUnits::Metres, {1, 1, 1}, 7, 8, 1};
	FProviderBinding Binding;
	Require(Ledger.Bind(Descriptor, {}, Binding) == EProviderStatus::Ready && Ledger.ReadNextIncarnation() == Exhausted, "last provider binding naturally reaches exhausted sentinel");
	auto Sentinel = Binding;
	Require(Ledger.Replace(Binding, Descriptor, {}, Sentinel) == EProviderStatus::IdentityExhausted && Sentinel == Binding, "exhausted provider replacement preserves output");
	Require(Ledger.RemoveBinding(Binding) == EProviderStatus::Ready, "exhausted provider removal remains usable");
	Require(Ledger.Prepare(Config, Exhausted) == EProviderStatus::Ready && Ledger.ReadNextIncarnation() == Exhausted, "cold provider accepts exhausted counter");
	Require(Ledger.Bind(Descriptor, {}, Sentinel) == EProviderStatus::IdentityExhausted && Sentinel == Binding, "cold exhausted provider never reuses identity");
	Require(Ledger.Prepare(Config, Exhausted - 1) == EProviderStatus::Invalid && Ledger.ReadNextIncarnation() == Exhausted, "provider monotonic fence remains");
	Ledger.Stop();
	Require(Ledger.Prepare(Config) == EProviderStatus::Ready && Ledger.ReadNextIncarnation() == Exhausted, "implicit provider carry never resets exhaustion");
}
void ReplaySeeds()
{
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	Config.ConditionBundles.bEnabled = true;
	Config.Admission.MaxStreams = 1;
	Config.Admission.TraceRecordsPerStream = 8;
	Config.Admission.MaxReplayRecords = 16;
	FRuntimeInstance Template;
	FRuntimeOwner Owner;
	Require(Template.Prepare(Config) == ERuntimeStatus::Ready && Template.Start(Owner) == ERuntimeStatus::Ready
		&& Template.BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready && Template.Stop() == ERuntimeStatus::Ready, "record seed-only setup");
	FPerceptionReplaySetup Setup;
	Require(Template.ReadPerceptionReplaySetup(Owner, Setup) == ERuntimeStatus::Ready, "read initial setup");
	Setup.Hearing = {Exhausted, Exhausted};
	Setup.Cognition = {Exhausted, Exhausted, Exhausted};
	Setup.Vision = {{Exhausted, Exhausted}, Exhausted, Exhausted};
	Setup.Stimulus = {Exhausted, Exhausted};
	FRuntimeInstance Runtime;
	FRuntimeOwner ReplayOwner;
	Require(Runtime.Prepare(Config) == ERuntimeStatus::Ready && Runtime.Start(ReplayOwner) == ERuntimeStatus::Ready, "prepare cold replay");
	FRuntimeObservation Before, After;
	Require(Runtime.TryObserve(Before) == ERuntimeStatus::Ready, "observe before malformed replay");
	auto Invalid = Setup;
	Invalid.Cognition.NextCue = 0;
	Require(Runtime.PreparePerceptionReplay(ReplayOwner, Invalid, {}, {}) == ERuntimeStatus::InvalidReplay
		&& Runtime.TryObserve(After) == ERuntimeStatus::Ready && Before == After, "zero replay seed preserves entire active state");
	Require(Runtime.PreparePerceptionReplay(ReplayOwner, Setup, {}, {}) == ERuntimeStatus::Ready, "disabled features carry exhausted seeds through cold replay candidate");
	Require(Runtime.Stop() == ERuntimeStatus::Ready && Runtime.Prepare(Config) == ERuntimeStatus::Ready
		&& Runtime.Start(ReplayOwner) == ERuntimeStatus::Ready && Runtime.BeginPerceptionRecording(ReplayOwner) == ERuntimeStatus::Ready
		&& Runtime.Stop() == ERuntimeStatus::Ready, "stop prepare and record remain usable with retained exhausted seeds");
	FPerceptionReplaySetup Actual;
	Require(Runtime.ReadPerceptionReplaySetup(ReplayOwner, Actual) == ERuntimeStatus::Ready
		&& Actual.Hearing == Setup.Hearing && Actual.Cognition == Setup.Cognition && Actual.Vision == Setup.Vision
		&& Actual.Stimulus == Setup.Stimulus, "disabled feature exhausted counters survive rerecord exactly");
}
}
int main(int Argc, char** Argv)
{
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	if (Case == "hearing") { HearingSeeds(); }
	else if (Case == "cognition") { CognitionSeeds(); }
	else if (Case == "vision") { VisionSeeds(); }
	else if (Case == "intake") { IntakeSeeds(); }
	else if (Case == "provider") { ProviderSeeds(); }
	else if (Case == "replay") { ReplaySeeds(); }
	else { return 2; }
	std::puts("Seed continuity passed");
	return 0;
}
