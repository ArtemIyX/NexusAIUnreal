#include "RuntimePlanningState.h"
#include "RuntimePlanningData.h"
#include "RuntimePlanningWire.h"
#include "RuntimeInstanceState.h"
#include <algorithm>
#include <limits>
namespace Nexus::AIRuntime
{
namespace RuntimePlanningPreparation
{
template<class T> bool Charge(std::size_t& Total, std::size_t Count) noexcept
{
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Total > Maximum || Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (Maximum - Total) / sizeof(T)) { return false; }
	Total += Count * sizeof(T); return true;
}
GOAP::FGoapPreparationLimits GoapLimits(const FRuntimePlanningConfig& C) noexcept
{
	GOAP::FGoapPreparationLimits L; L.MaxPreparedBytes = C.MaxReservedBytes; L.MaxColdPeakBytes = C.MaxReservedBytes; return L;
}
HTN::FHtnWorkspaceLimits HtnWorkspace(const FRuntimePlanningConfig& C) noexcept { return {C.HtnAgendaNodes, C.HtnChoices, C.MaxPlanSteps, C.HtnTraceEntries}; }
HTN::FHtnPreparationLimits HtnLimits(const FRuntimePlanningConfig& C) noexcept { return {C.MaxReservedBytes, C.MaxReservedBytes, false}; }
bool SeedsValid(FRuntimePlanningSeeds S) noexcept { return S.NextGoal && S.NextPlan; }
}
FRuntimePlanningState::FRuntimePlanningState() noexcept = default;
FRuntimePlanningState::~FRuntimePlanningState() noexcept { static_cast<void>(Shutdown(Data ? Data->Tick : 0)); }
ERuntimeStatus FRuntimePlanningState::Measure(const FRuntimePlanningConfig& C, std::size_t& Out) noexcept
{
	if (RuntimePlanningCanonical::Overlap(&C, sizeof(C), &Out, sizeof(Out))) { return ERuntimeStatus::InvalidConfiguration; }
	if (!C.bGoapEnabled && !C.bHtnEnabled) { Out = 0; return ERuntimeStatus::Ready; }
	constexpr std::uint32_t MaxSources = 32, MaxGoals = 128, MaxJobs = 128, MaxHtnOperations = 65536, MaxWorkspaceEntries = 4096;
	if (!C.MaxSources || C.MaxSources > MaxSources || !C.MaxGoals || C.MaxGoals > MaxGoals || !C.MaxGoalsPerSource || C.MaxGoalsPerSource > C.MaxGoals ||
		!C.MaxPendingJobs || C.MaxPendingJobs > MaxJobs || !C.MaxPlanSteps || C.MaxPlanSteps > PlanningMaxSteps || !C.AttemptsPerTick || !C.AttemptsPerSource ||
		!C.MaxReservedBytes || C.MaxOutputBytes > PlanningMaxFrameBytes ||
		(C.bGoapEnabled && (!C.GoapNodes || C.GoapNodes > GOAP::FGoapLimits::MaxSupportedNodes || !C.GoapMaxDepth || C.GoapMaxDepth > GOAP::FGoapLimits::MaxSupportedDepth || C.GoapMaxDepth > C.MaxPlanSteps)) ||
		(C.bHtnEnabled && (!C.HtnMaxOperations || C.HtnMaxOperations > MaxHtnOperations || !C.HtnMaxDepth || C.HtnMaxDepth > HTN::HtnHardMaxDepth ||
		!C.HtnAgendaNodes || C.HtnAgendaNodes > MaxWorkspaceEntries || !C.HtnChoices || C.HtnChoices > MaxWorkspaceEntries || C.HtnTraceEntries > MaxWorkspaceEntries))) { return ERuntimeStatus::InvalidConfiguration; }
	const auto FrameBytes = RuntimePlanningWire::FrameHeaderBytes + std::size_t(C.MaxGoals) * (RuntimePlanningWire::PlanBaseBytes + std::size_t(C.MaxPlanSteps) * RuntimePlanningWire::StepBytes);
	if (FrameBytes > C.MaxOutputBytes) { return ERuntimeStatus::CapacityExceeded; }
	std::size_t Bytes = sizeof(FRuntimePlanningState) + sizeof(FRuntimePlanningData);
	using RuntimePlanningPreparation::Charge;
	if (!Charge<FRuntimePlanningSource>(Bytes, C.MaxSources) || !Charge<FRuntimePlanningGoal>(Bytes, C.MaxGoals) || !Charge<FRuntimePlanningJob>(Bytes, C.MaxPendingJobs) ||
		!Charge<HTN::FHtnMethodTraceEntry>(Bytes, C.bHtnEnabled ? C.HtnTraceEntries : 0u) || !Charge<FRuntimePlanningPlanValue>(Bytes, C.MaxGoals) || !Charge<std::byte>(Bytes, C.MaxOutputBytes)) { return ERuntimeStatus::CapacityExceeded; }
	if (C.bGoapEnabled)
	{
		GOAP::FGoapPreparationCapacity Capacity;
		if (GOAP::FGoapWorkspace::MeasurePreparation(C.GoapNodes, RuntimePlanningPreparation::GoapLimits(C), Capacity) != GOAP::EGoapPreparationStatus::Ready ||
			!Charge<std::byte>(Bytes, Capacity.ReservedBytes - sizeof(GOAP::FGoapWorkspace))) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (C.bHtnEnabled)
	{
		HTN::FHtnPreparationCapacity Capacity;
		if (HTN::FHtnWorkspace::MeasurePreparation(RuntimePlanningPreparation::HtnWorkspace(C), RuntimePlanningPreparation::HtnLimits(C), Capacity) != HTN::EHtnStatus::Ready ||
			!Charge<std::byte>(Bytes, Capacity.ReservedBytes - sizeof(HTN::FHtnWorkspace))) { return ERuntimeStatus::CapacityExceeded; }
	}
	if (Bytes > C.MaxReservedBytes) { return ERuntimeStatus::CapacityExceeded; }
	Out = Bytes; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimePlanningState::Prepare(const FRuntimePlanningConfig& C, std::uint64_t Instance, std::uint64_t DirectoryEpoch,
	const RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState>& Programs, const RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState>& Conditions,
	FRuntimePlanningSeeds Seeds) noexcept
{
	std::size_t Bytes = 0; const auto Status = Measure(C, Bytes); if (Status != ERuntimeStatus::Ready) { return Status; }
	if (!Instance || !DirectoryEpoch || !RuntimePlanningPreparation::SeedsValid(Seeds)) { return ERuntimeStatus::InvalidConfiguration; }
	if (!C.bGoapEnabled && !C.bHtnEnabled) { Data.reset(); return ERuntimeStatus::Ready; }
	if (!Programs) { return ERuntimeStatus::InvalidConfiguration; }
	auto Candidate = RuntimeSupport::TryMakeUnique<FRuntimePlanningData>(); if (!Candidate) { return ERuntimeStatus::AllocationFailure; }
	auto& D = *Candidate; D.Owner = this; D.Config = C; D.Seeds = Seeds; D.Programs = Programs.get(); D.Conditions = Conditions.get();
	if (!D.Sources.TryResize(C.MaxSources) || !D.Goals.TryResize(C.MaxGoals) || !D.Jobs.TryResize(C.MaxPendingJobs) || !D.Trace.TryResize(C.bHtnEnabled ? C.HtnTraceEntries : 0u) ||
		!D.OutputPlans.TryResize(C.MaxGoals) || !D.Output.TryResize(C.MaxOutputBytes)) { return ERuntimeStatus::AllocationFailure; }
	if (C.bGoapEnabled && D.Goap.Prepare(C.GoapNodes, RuntimePlanningPreparation::GoapLimits(C)) != GOAP::EGoapPreparationStatus::Ready) { return ERuntimeStatus::AllocationFailure; }
	if (C.bHtnEnabled && D.Htn.Prepare(RuntimePlanningPreparation::HtnWorkspace(C), RuntimePlanningPreparation::HtnLimits(C)) != HTN::EHtnStatus::Ready) { return ERuntimeStatus::AllocationFailure; }
	Data = std::move(Candidate); return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimePlanningState::Shutdown(std::uint64_t Tick) noexcept
{
	if (!Data || Data->bClosed) { return ERuntimeStatus::Ready; }
	auto& D = *Data; D.Tick = Tick;
	for (std::uint32_t G = 0; G < D.Goals.size(); ++G)
	{
		if (!D.Goals[G].bUsed) { continue; } D.Invalidate(G, EPlanningInvalidation::Shutdown, false); D.Goals[G].Program.reset(); D.Goals[G].Conditions.reset();
	}
	for (auto& J : D.Jobs) { J = {}; }
	D.bClosed = true; return ERuntimeStatus::Ready;
}
void FRuntimePlanningState::OnAgentRemoved(FAgentLogicalKey Key, std::uint64_t Tick) noexcept { if (Data && !Data->bClosed) { Data->Tick = Tick; Data->RemoveSubject(Key); } }
void FRuntimePlanningState::CloseSource(FAgentSourceKey Key, std::uint64_t Tick) noexcept
{
	if (!Data || Data->bClosed) { return; } auto& D = *Data; D.Tick = Tick;
	for (std::uint32_t G = 0; G < D.Goals.size(); ++G) { if (D.Goals[G].bUsed && D.Goals[G].Key.Subject.Source == Key) { D.Invalidate(G, EPlanningInvalidation::SourceClosed, true); } }
	const auto S = D.Source(Key, false); if (S != NoPlanningIndex) { D.Sources[S] = {}; }
}
void FRuntimePlanningState::SetVisiblePrefix(std::uint32_t Prefix) noexcept { if (Data) { Data->VisiblePrefix = Prefix; } }
FRuntimePlanningSeeds FRuntimePlanningState::GetSeeds() const noexcept { return Data ? Data->Seeds : FRuntimePlanningSeeds{}; }
bool FRuntimePlanningState::IsPristine() const noexcept { return !Data || Data->bPristine; }
ERuntimeStatus FRuntimePlanningState::SetSeeds(FRuntimePlanningSeeds Seeds) noexcept
{
	if (!Data || !Data->bPristine || !RuntimePlanningPreparation::SeedsValid(Seeds) || Seeds.NextGoal < Data->Seeds.NextGoal || Seeds.NextPlan < Data->Seeds.NextPlan) { return ERuntimeStatus::InvalidConfiguration; }
	Data->Seeds = Seeds; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimePlanningState::CopyPlans(std::span<FRuntimePlanningPlanValue> Out, std::size_t& OutCount) const noexcept
{
	if (Out.size() > RuntimeSupport::FBuffer<FRuntimePlanningPlanValue>::max_size()) { return ERuntimeStatus::InvalidConfiguration; }
	if (RuntimePlanningCanonical::Overlap(Out.data(), Out.size_bytes(), &OutCount, sizeof(OutCount))) { return ERuntimeStatus::InvalidConfiguration; }
	std::size_t Count = 0;
	if (Data)
	{
		if (RuntimePlanningCanonical::Overlap(Out.data(), Out.size_bytes(), Data.get(), sizeof(*Data)) || RuntimePlanningCanonical::Overlap(&OutCount, sizeof(OutCount), Data.get(), sizeof(*Data)) ||
			RuntimePlanningCanonical::Overlap(Out.data(), Out.size_bytes(), Data->Goals.data(), Data->Goals.size() * sizeof(FRuntimePlanningGoal)) || RuntimePlanningCanonical::Overlap(&OutCount, sizeof(OutCount), Data->Goals.data(), Data->Goals.size() * sizeof(FRuntimePlanningGoal))) { return ERuntimeStatus::InvalidConfiguration; }
		const auto Aliases = [&](const auto& Buffer)
		{
			return RuntimePlanningCanonical::Overlap(Out.data(), Out.size_bytes(), Buffer.data(), Buffer.size() * sizeof(*Buffer.data())) ||
				RuntimePlanningCanonical::Overlap(&OutCount, sizeof(OutCount), Buffer.data(), Buffer.size() * sizeof(*Buffer.data()));
		};
		if (Aliases(Data->Sources) || Aliases(Data->Jobs) || Aliases(Data->Trace) || Aliases(Data->OutputPlans) || Aliases(Data->Output)) { return ERuntimeStatus::InvalidConfiguration; }
		for (const auto& G : Data->Goals) { Count += G.bUsed; }
	}
	if (Out.size() < Count) { return ERuntimeStatus::CapacityExceeded; }
	std::size_t Position = 0; if (Data) { for (const auto& G : Data->Goals) { if (G.bUsed) { Out[Position++] = G.Current; } } }
	OutCount = Count; return ERuntimeStatus::Ready;
}
ERuntimeStatus FRuntimePlanningState::PreflightSubject(FStageContext& C, FAgentRegistration R, FAgentLogicalKey& Key, std::uint32_t& Slot) const noexcept { return C.PreflightSubject(R, Key, Slot); }
void FRuntimePlanningState::CommitSubject(FStageContext& C, std::uint32_t Slot, FAgentRegistration R, FAgentLogicalKey& Key) noexcept { C.CommitSubject(Slot, R, Key); }
ERuntimeStatus FRuntimePlanningState::ValidateSubject(FStageContext& C, FAgentLogicalKey Key) const noexcept { return C.ValidateSubject(Key); }
ERuntimeStatus FRuntimePlanningState::RemoveSubject(FStageContext& C, FAgentLogicalKey Key) noexcept { return C.RemoveSubject(Key); }
EPlanningDisposition FRuntimePlanningState::ResolveConditions(FStageContext& C, ConditionVM::FConditionBundleKey Key, ConditionVM::FConditionBundleLease& Out) const noexcept
{
	return C.State.ConditionBundles && C.State.ConditionBundles->Find(Key, C.State.ConditionBundleVisiblePrefix, Out) == EConditionBundlePublicationStatus::Ready ? EPlanningDisposition::Ready : EPlanningDisposition::InvalidBinding;
}
EBlackboardDisposition FRuntimePlanningState::ValidateFactContext(FStageContext& C, FAgentSourceKey Source, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad,
	const ConditionVM::FConditionBundleLease& Bundle, std::span<const FRuntimePlanningFactBinding> Bindings) const noexcept
{
	return C.State.Blackboard ? C.State.Blackboard->ValidateTrustedBoolFactContext(Source, Agent, Squad, Bundle, Bindings, C.Tick()) : EBlackboardDisposition::InvalidBinding;
}
EBlackboardDisposition FRuntimePlanningState::CaptureFacts(FStageContext& C, FAgentSourceKey Source, FRuntimeBoardKey Agent, FRuntimeBoardKey Squad,
	const ConditionVM::FConditionBundleLease& Bundle, std::span<const FRuntimePlanningFactBinding> Bindings, std::uint64_t Expected, FRuntimePlanningFactSnapshot& Out) const noexcept
{
	return C.State.Blackboard ? C.State.Blackboard->CaptureTrustedBoolFacts(Source, Agent, Squad, Bundle, Bindings, C.Tick(), Expected, Out) : EBlackboardDisposition::InvalidBinding;
}
}
