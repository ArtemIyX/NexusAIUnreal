#include "RuntimeCognitionTestSupport.h"
#include "Beliefs/BeliefUpdate.h"
#include <string_view>
namespace Nexus::AIRuntime::Tests
{
bool CognitionPreparation()
{
	COG_REQUIRE(sizeof(FRuntimeAttentionConfig) < 1024);
	FCognitionFixture F;
	std::uint64_t Bytes = 0;
	COG_REQUIRE(FRuntimeCognitionState::Measure(F.A, F.B, Bytes) == ERuntimeStatus::Ready && F.Prepare());
	const auto CombinedBytes = Bytes;
	F.Time(1, 14285);
	const auto R = F.Register();
	COG_REQUIRE(R.Disposition == ECognitionDisposition::Ready);
	F.Time(2, 28571);
	F.Capture(F.Heard(R.Audience));
	const auto Old = F.State.Data.get();
	const auto Seeds = F.State.GetSeeds();
	FRuntimeCognitionState Probe;
	const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	COG_REQUIRE(Probe.Prepare(F.A, F.B, 2, 1, 70, 1, {}) == ERuntimeStatus::Ready);
	const auto Count = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
	for (std::size_t I = 0; I < Count; ++I)
	{
		RuntimeSupport::FAllocationFailureScope Fail(I);
		COG_REQUIRE(F.State.Prepare(F.A, F.B, 1, 2, 70, 1, {}) == ERuntimeStatus::AllocationFailure && F.State.Data.get() == Old &&
					F.State.GetSeeds() == Seeds);
	}
	for (bool Attention : {true, false})
	{
		auto A = F.A;
		auto B = F.B;
		A.bEnabled = Attention;
		B.bEnabled = !Attention;
		COG_REQUIRE(FRuntimeCognitionState::Measure(A, B, Bytes) == ERuntimeStatus::Ready);
		if (Attention)
		{
			A.MaxReservedBytes = Bytes;
		}
		else
		{
			B.MaxReservedBytes = Bytes;
		}
		COG_REQUIRE(Probe.Prepare(A, B, 2, 2, 70, 1, {}) == ERuntimeStatus::Ready);
		if (Attention)
		{
			--A.MaxReservedBytes;
		}
		else
		{
			--B.MaxReservedBytes;
		}
		const auto N = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		COG_REQUIRE(Probe.Prepare(A, B, 2, 3, 70, 1, {}) == ERuntimeStatus::CapacityExceeded &&
					RuntimeSupport::FFallibleAllocation::AllocationAttempts() == N);
	}
	auto DisabledA = F.A;
	DisabledA.bEnabled = false;
	auto DisabledB = F.B;
	DisabledB.bEnabled = false;
	std::uint64_t DisabledBytes = 0;
	COG_REQUIRE(FRuntimeCognitionState::Measure(DisabledA, DisabledB, DisabledBytes) == ERuntimeStatus::Ready &&
				DisabledBytes == DisabledA.Profile.GetPreparedStorageBytes());
	DisabledA.MaxReservedBytes = DisabledBytes;
	COG_REQUIRE(Probe.Prepare(DisabledA, DisabledB, 2, 4, 70, 1, {}) == ERuntimeStatus::Ready && !Probe.Data);
	--DisabledA.MaxReservedBytes;
	const auto Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	COG_REQUIRE(Probe.Prepare(DisabledA, DisabledB, 2, 5, 70, 1, {}) == ERuntimeStatus::CapacityExceeded && !Probe.Data &&
				RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Attempts);
	auto InvalidA = F.A;
	auto InvalidB = F.B;
	InvalidA.RetainedCuesPerAudience = 1;
	InvalidB.Intake.MaxHearingCues = 1;
	InvalidB.Intake.MaxProducerRowsPerUpdate = 3;
	const auto BeforeInvalid = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	std::uint64_t Preserved = 123;
	COG_REQUIRE(FRuntimeCognitionState::Measure(InvalidA, InvalidB, Preserved) == ERuntimeStatus::InvalidConfiguration && Preserved == 123);
	COG_REQUIRE(F.State.Prepare(InvalidA, InvalidB, 1, 2, 70, 1, {}) == ERuntimeStatus::InvalidConfiguration && F.State.Data.get() == Old &&
				F.State.GetSeeds() == Seeds);
	InvalidA = F.A;
	InvalidB = F.B;
	InvalidB.VisionInputObservations = 1;
	InvalidB.Intake.MaxProducerRowsPerUpdate = 3;
	COG_REQUIRE(FRuntimeCognitionState::Measure(InvalidA, InvalidB, Preserved) == ERuntimeStatus::InvalidConfiguration && Preserved == 123);
	COG_REQUIRE(F.State.Prepare(InvalidA, InvalidB, 1, 2, 70, 1, {}) == ERuntimeStatus::InvalidConfiguration && F.State.Data.get() == Old &&
				F.State.GetSeeds() == Seeds);
	COG_REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeInvalid);
	InvalidA = F.A;
	InvalidB = F.B;
	InvalidB.Intake.MaxHearingCues = 2;
	InvalidB.Intake.MaxProducerRowsPerUpdate = 2;
	InvalidB.VisionInputObservations = 2;
	const auto BeforeExpiredReuse = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	COG_REQUIRE(FRuntimeCognitionState::Measure(InvalidA, InvalidB, Preserved) == ERuntimeStatus::InvalidConfiguration && Preserved == 123);
	COG_REQUIRE(F.State.Prepare(InvalidA, InvalidB, 1, 2, 70, 1, {}) == ERuntimeStatus::InvalidConfiguration &&
		F.State.Data.get() == Old && F.State.GetSeeds() == Seeds);
	COG_REQUIRE(RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeExpiredReuse);
	auto Boundary = F.B;
	Boundary.Intake.MaxProducerRowsPerUpdate = 4;
	COG_REQUIRE(FRuntimeCognitionState::Measure(F.A, Boundary, Preserved) == ERuntimeStatus::Ready);
	COG_REQUIRE(Probe.Prepare(F.A, Boundary, 2, 6, 70, 1, {}) == ERuntimeStatus::Ready);
	auto Equivalent = CognitionAttentionConfig();
	COG_REQUIRE(F.A == Equivalent && F.A.Profile.ReadProfile() != Equivalent.Profile.ReadProfile());
	std::fprintf(stdout, "Cognition combinedbytes=%llu allocations=%zu\n", static_cast<unsigned long long>(CombinedBytes), Count);
	return true;
}
bool CognitionNotice(FRuntimeCognitionData& D, ECognitionDisposition Expected, std::size_t Count)
{
	std::array<std::byte, 4096> Bytes{};
	FRuntimeAttentionFrame Frame{D.LastTick, D.Counters, {}, {}, std::span{D.CognitiveOutput}.first(D.CognitiveCount)}, Out;
	std::array<FRuntimeAttentionCognitive, 16> Rows{};
	std::size_t Written = 0;
	COG_REQUIRE(EncodeAttentionFrame(Frame, Bytes, Written) == ERuntimeStatus::Ready);
	COG_REQUIRE(DecodeAttentionFrame(std::span{Bytes}.first(Written), {{}, {}, Rows}, Out) == ERuntimeStatus::Ready &&
				Out.Cognitive.size() == Count);
	for (const auto& Row : Out.Cognitive)
	{
		COG_REQUIRE(Row.Disposition == Expected);
	}
	return true;
}
bool CognitionExpiredReleaseBatch()
{
	FCognitionFixture F;
	F.B.Intake.MaxHearingCues = 2;
	F.B.Intake.MaxProducerRowsPerUpdate = 4;
	F.B.VisionInputObservations = 2;
	F.B.Intake.MaxLatenessUs = F.B.Settings.MaxLatenessUs = 500000;
	auto Profile = *F.A.Profile.ReadProfile();
	Profile.CognitiveLatency = {100000, 1000000};
	COG_REQUIRE(Attention::FAttention::PrepareProfile(Profile, F.A.Profile) == Attention::EAttentionStatus::Ok);
	COG_REQUIRE(F.Prepare());
	F.Time(1, 14285);
	const auto Owner = F.Register();
	COG_REQUIRE(Owner.Disposition == ECognitionDisposition::Ready);
	auto& D = *F.State.Data;
	auto& S = F.Slot(Owner.Audience);
	FRuntimeAttentionCommand Update;
	Update.Kind = ERuntimeAttentionCommand::UpdateAttention;
	Update.Audience = Owner.Audience;
	Update.Sample.Tick = 1;
	Update.Sample.CognitiveDelayFactor = 1;
	COG_REQUIRE(D.Command(CognitionOwner, Update).Disposition == ECognitionDisposition::Ready);
	F.Time(2, 23000);
	for (std::uint64_t I = 1; I <= 2; ++I)
	{
		auto H = F.Heard(Owner.Audience, I, 20000, 22000);
		F.Capture(H);
	}
	COG_REQUIRE(D.AttentionStep() == ERuntimeStatus::Ready);
	F.Time(63, 900000);
	COG_REQUIRE(D.AttentionStep() == ERuntimeStatus::Ready && D.BeliefsStep() == ERuntimeStatus::Ready);
	COG_REQUIRE(S.LastStatus == Beliefs::EBeliefStatus::Ok);
	for (std::size_t I = 0; I < 2; ++I)
	{
		COG_REQUIRE(S.Cues[I].bBeliefCaptured && !S.Cues[I].Value.bHasCognitive);
		COG_REQUIRE(S.Intake.ReadHearingStatus(S.Cues[I].IntakeKey) == Beliefs::EBeliefIntakeCaptureStatus::NotFound);
	}
	Update.Sample.Tick = 63;
	Update.Sample.CognitiveDelayFactor = 0;
	COG_REQUIRE(D.Command(CognitionOwner, Update).Disposition == ECognitionDisposition::Ready);
	F.Time(65, 930000);
	for (std::uint64_t I = 3; I <= 4; ++I)
	{
		auto H = F.Heard(Owner.Audience, I, 920000, 925000);
		H.Localization->SampleUs = 910000;
		F.Capture(H);
	}
	COG_REQUIRE(D.Counters.Captured == 4 && D.AttentionStep() == ERuntimeStatus::Ready);
	F.Time(72, 1020000);
	COG_REQUIRE(D.AttentionStep() == ERuntimeStatus::Ready && CognitionNotice(D, ECognitionDisposition::Pending, 4));
	for (const auto& Q : S.Cues)
	{
		COG_REQUIRE(Q.Value.Cognitive.ReadyUs == 1020000);
	}
	COG_REQUIRE(D.BeliefsStep() == ERuntimeStatus::Ready && S.LastStatus == Beliefs::EBeliefStatus::Ok);
	COG_REQUIRE(S.Kernel.GetCounters().EvidenceRows == 2 && !S.Kernel.GetTracks().empty());
	for (std::size_t I = 0; I < 4; ++I)
	{
		const auto Expected = I < 2 ? ECognitionDisposition::Cancelled : ECognitionDisposition::Ready;
		FRuntimeAttentionCommand Read;
		Read.Kind = ERuntimeAttentionCommand::ReadCue;
		Read.Cue = S.Cues[I].Value.Key;
		const auto Reply = D.Command(CognitionOwner, Read);
		COG_REQUIRE(Reply.Disposition == Expected && Reply.Cue.Cognitive.Disposition == Expected);
		COG_REQUIRE(Reply.Cue.bCommitted == (I >= 2));
	}
	F.Time(73, 1030000);
	COG_REQUIRE(D.AttentionStep() == ERuntimeStatus::Ready && CognitionNotice(D, ECognitionDisposition::Ready, 0));
	COG_REQUIRE(D.BeliefsStep() == ERuntimeStatus::Ready && S.LastStatus == Beliefs::EBeliefStatus::Ok);
	COG_REQUIRE(S.Kernel.GetCounters().EvidenceRows == 0 && S.Kernel.GetCounters().DuplicateRows == 0 && D.Counters.Delivered == 2);
	return true;
}
bool CognitionEvidence()
{
	FCognitionFixture F;
	F.B.Settings.MaxEvidencePerUpdate = F.B.Intake.MaxEvidencePerUpdate = 1;
	F.B.Intake.MaxProducerRowsPerUpdate = 4;
	COG_REQUIRE(F.Prepare());
	F.Time(1, 14285);
	const auto R = F.Register();
	F.Time(2, 28571);
	F.Capture(F.Heard(R.Audience, 1));
	F.Capture(F.Heard(R.Audience, 2));
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	F.Time(3, 200000);
	COG_REQUIRE(F.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	COG_REQUIRE(CognitionNotice(*F.State.Data, ECognitionDisposition::Pending, 2));
	COG_REQUIRE(F.State.Data->BeliefsStep() == ERuntimeStatus::Ready);
	auto& S = F.Slot(R.Audience);
	COG_REQUIRE(S.LastStatus == Beliefs::EBeliefStatus::Ok);
	const auto Committed = std::count_if(S.Cues.begin(), S.Cues.end(), [](const auto& Q) { return Q.Value.bCommitted; });
	COG_REQUIRE(Committed == 1 && S.Kernel.GetCounters().EvidenceRows == 1);
	COG_REQUIRE(CognitionNotice(*F.State.Data, ECognitionDisposition::Pending, 2));
	for (const auto& Q : S.Cues)
	{
		if (Q.Value.bCommitted)
		{
			COG_REQUIRE(Q.Value.Cognitive.Disposition == ECognitionDisposition::Ready);
		}
	}
	FRuntimeCognitionCue* Pending = nullptr;
	for (auto& Q : S.Cues)
	{
		if (Q.bUsed && !Q.Value.bCommitted)
		{
			Pending = &Q;
			break;
		}
	}
	COG_REQUIRE(Pending);
	FRuntimeAttentionCommand C;
	C.Kind = ERuntimeAttentionCommand::CancelCue;
	C.Cue = Pending->Value.Key;
	COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Cancelled);
	COG_REQUIRE(Pending->Value.Cognitive.Disposition == ECognitionDisposition::Cancelled);
	F.Time(4, 200001);
	COG_REQUIRE(F.State.Data->BeliefsStep() == ERuntimeStatus::Ready && S.Kernel.GetCounters().EvidenceRows == 0);
	COG_REQUIRE(std::count_if(S.Cues.begin(), S.Cues.end(), [](const auto& Q) { return Q.Value.bCommitted; }) == 1);
	const auto Tracks = S.Kernel.GetTracks().size();
	F.State.CloseSource(CognitionEmitter, 5);
	COG_REQUIRE(S.Kernel.GetTracks().size() == Tracks && Tracks > 0);
	F.State.CloseSource(CognitionOwner, 6);
	COG_REQUIRE(F.State.Data->Find(R.Audience) == UINT32_MAX);
	FCognitionFixture Retry;
	Retry.B.Settings.MaxEvidencePerUpdate = Retry.B.Intake.MaxEvidencePerUpdate = 1;
	Retry.B.Settings.MaxRetainedEvidence = 1;
	Retry.B.Settings.MaxLatenessUs = Retry.B.Intake.MaxLatenessUs = 1'000'000;
	COG_REQUIRE(Retry.Prepare());
	Retry.Time(1, 14285);
	const auto Owner = Retry.Register();
	auto& RS = Retry.Slot(Owner.Audience);
	Beliefs::FBeliefEvidence Existing;
	Existing.Audience = Owner.Audience.Incarnation;
	Existing.Key = {99, 1, 1};
	Existing.SampleUs = 1;
	Existing.DeliveryUs = 500000;
	Existing.Estimate = Beliefs::FBeliefPosition{{0, 0, 0}, 1};
	COG_REQUIRE(RS.Kernel.Update({500000, {&Existing, 1}}) == Beliefs::EBeliefStatus::Ok);
	Retry.Time(50, 714285);
	auto Heard = Retry.Heard(Owner.Audience, 1, 700000, 710000);
	Heard.Localization->SampleUs = 500000;
	Retry.Capture(Heard);
	COG_REQUIRE(Retry.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	Retry.Time(63, 900000);
	COG_REQUIRE(Retry.State.Data->AttentionStep() == ERuntimeStatus::Ready);
	COG_REQUIRE(CognitionNotice(*Retry.State.Data, ECognitionDisposition::Pending, 1));
	COG_REQUIRE(Retry.State.Data->BeliefsStep() == ERuntimeStatus::Ready && RS.LastStatus == Beliefs::EBeliefStatus::CapacityExceeded);
	COG_REQUIRE(!RS.Cues[0].Value.bCommitted && RS.Cues[0].Value.Cognitive.Disposition == ECognitionDisposition::Pending);
	Retry.Time(77, 1100000);
	COG_REQUIRE(Retry.State.Data->AttentionStep() == ERuntimeStatus::Ready && Retry.State.Data->BeliefsStep() == ERuntimeStatus::Ready);
	COG_REQUIRE(RS.LastStatus == Beliefs::EBeliefStatus::Ok && RS.Cues[0].Value.bCommitted &&
				RS.Cues[0].Value.Cognitive.Disposition == ECognitionDisposition::Ready);
	COG_REQUIRE(CognitionNotice(*Retry.State.Data, ECognitionDisposition::Ready, 0));
	FRuntimeAttentionCommand Read;
	Read.Kind = ERuntimeAttentionCommand::ReadCue;
	Read.Cue = RS.Cues[0].Value.Key;
	const auto Delivered = Retry.State.Data->Command(CognitionOwner, Read);
	COG_REQUIRE(Delivered.Disposition == ECognitionDisposition::Ready &&
				Delivered.Cue.Cognitive.Disposition == ECognitionDisposition::Ready);
	return CognitionExpiredReleaseBatch();
}
bool PrepareCognitionNavigation(FCognitionFixture& F)
{
	FRuntimeBeliefNavigationCatalogConfig Config;
	Config.bEnabled = true;
	if (FRuntimeBeliefNavigationCatalogState::Prepare(Config, F.Catalog) != EBeliefNavigationPublicationStatus::Ready)
	{
		return false;
	}
	Beliefs::FBeliefNavigationCell Cell;
	Cell.State = Beliefs::EBeliefNavigationCellState::Walkable;
	Beliefs::FBeliefNavigationInput Input{{1, 1}, 1, 1, 0, 0, 1.5, {&Cell, 1}};
	Beliefs::FBeliefNavigationLease Lease;
	if (Beliefs::FBeliefNavigationSnapshot::Prepare(Input, {}, Lease) != Beliefs::EBeliefStatus::Ok)
	{
		return false;
	}
	auto Publisher = FRuntimeBeliefNavigationCatalogState::MakePublisher(F.Catalog);
	Beliefs::FBeliefNavigationKey Key;
	return Publisher.TryPublish(Lease, Key) == EBeliefNavigationPublicationStatus::Ready;
}
bool CognitionCoverage()
{
	for (auto Authority : {EBeliefAbsenceAuthority::None, EBeliefAbsenceAuthority::ConfirmedSearch})
	{
		FCognitionFixture F;
		F.A.bEnabled = false;
		F.B.HearingPolicy = EBeliefHearingPolicy::Disabled;
		COG_REQUIRE(PrepareCognitionNavigation(F) && F.Prepare());
		F.State.SetNavigationVisibility(1);
		F.Time(1, 14285);
		const auto R = F.Register(CognitionOwner, 1, Authority);
		COG_REQUIRE(R.Disposition == ECognitionDisposition::Ready);
		FRuntimeBeliefsCommand C;
		C.Audience = R.Audience;
		C.Kind = ERuntimeBeliefsCommand::SelectNavigation;
		C.Navigation = {1, 1};
		COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready);
		auto& S = F.Slot(R.Audience);
		C.Kind = ERuntimeBeliefsCommand::SubmitCoverage;
		C.Coverage.Audience = R.Audience;
		auto& V = C.Coverage;
		V.Evidence = {9, 1, 1};
		V.Navigation = {1, 1};
		V.Node = V.Region = 1;
		V.SampleUs = 14285;
		V.RadiusM = 1;
		V.Solid = EBeliefSolidFact::Clear;
		V.ActualMediaStatus = Foliage::ETransmittanceStatus::Exact;
		V.ActualMediaRevision = V.ExpectedMediaRevision = 7;
		V.ActualMediaSequence = 1;
		V.Transmittance = .8;
		V.AbsenceClaim = EBeliefAbsenceClaim::ConfirmedSearch;
		COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready);
		COG_REQUIRE(S.Coverage[0].Kind == (Authority == EBeliefAbsenceAuthority::ConfirmedSearch
											   ? Beliefs::EBeliefCoverageKind::ConfirmedEmpty
											   : Beliefs::EBeliefCoverageKind::Observed));
		V.Evidence.Sequence = V.ActualMediaSequence = 2;
		V.ActualMediaStatus = Foliage::ETransmittanceStatus::RegionalFallback;
		COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready &&
					S.Coverage[1].Kind == Beliefs::EBeliefCoverageKind::Unknown);
		V.Evidence.Sequence = V.ActualMediaSequence = 3;
		V.Solid = EBeliefSolidFact::Blocked;
		COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready &&
					S.Coverage[2].Kind == Beliefs::EBeliefCoverageKind::Occluded);
		V.SampleUs = 1;
		V.Evidence.Sequence = 4;
		COG_REQUIRE(F.State.Data->Command(CognitionOwner, C).Disposition == ECognitionDisposition::Ready && S.CoverageCount == 3);
		COG_REQUIRE(F.State.Data->Command(CognitionOther, C).Disposition == ECognitionDisposition::Forbidden);
		COG_REQUIRE(F.State.Data->BeliefsStep() == ERuntimeStatus::Ready && S.LastStatus == Beliefs::EBeliefStatus::Ok);
	}
	return true;
}
bool CognitionVision()
{
	FCognitionFixture F;
	F.A.bEnabled = false;
	F.B.HearingPolicy = EBeliefHearingPolicy::Disabled;
	COG_REQUIRE(F.Prepare());
	F.Time(2, 28571);
	auto& D = *F.State.Data;
	D.VisionFrame.Owner = CognitionOwner;
	D.VisionFrame.DomainIncarnation = 1;
	D.VisionFrame.FrameSequence = 2;
	const auto R = F.Register();
	COG_REQUIRE(R.Disposition == ECognitionDisposition::Ready);
	Vision::FVisionObservation O;
	O.Id = 1;
	O.Audience = 1;
	O.Stage = Vision::EVisionStage::Identified;
	O.bHasFreshVisibility = true;
	O.PositionEstimate = Vision::FVisionPositionEstimate{{3, 0, 0}, 2, 28571, 500000};
	D.VisionFrame.FrameSequence = 4;
	D.VisionFrame.Observations = {&O, 1};
	F.Time(4, 57142);
	COG_REQUIRE(D.BeliefsStep() == ERuntimeStatus::Ready && F.Slot(R.Audience).Kernel.GetTracks().empty());
	O.PositionEstimate->SampleUs = 57142;
	O.PositionEstimate->Sequence = 4;
	F.Time(5, 71428);
	COG_REQUIRE(D.BeliefsStep() == ERuntimeStatus::Ready && !F.Slot(R.Audience).Kernel.GetTracks().empty());
	const auto& S = F.Slot(R.Audience);
	const auto Sample = S.Kernel.GetTracks()[0].LatestSampleUs;
	O.bHasFreshVisibility = false;
	F.Time(6, 85714);
	COG_REQUIRE(D.BeliefsStep() == ERuntimeStatus::Ready && S.Kernel.GetTracks()[0].LatestSampleUs == Sample);
	D.VisionFrame = {};
	F.Time(7, 100000);
	COG_REQUIRE(D.BeliefsStep() == ERuntimeStatus::Ready && S.BoundVisionEpoch == 1);
	return true;
}
bool CognitionBeliefsHot()
{
	bool Good = false;
	std::size_t Attempts = 99, NewCalls = 99;
	std::thread Owner(
		[&]
		{
			FCognitionFixture F;
			F.A.bEnabled = false;
			F.B.HearingPolicy = EBeliefHearingPolicy::Immediate;
			if (!F.Prepare())
			{
				return;
			}
			Good = AITransport::Tests::AllocationProbe::Calibrate();
			const auto Cal = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				auto* P = RuntimeSupport::FFallibleAllocation::TryAllocate(8, alignof(std::max_align_t));
				Good &= !P && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Cal + 1;
				RuntimeSupport::FFallibleAllocation::Free(P, alignof(std::max_align_t));
			}
			const auto Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
			{
				RuntimeSupport::FAllocationFailureScope Fail(0);
				AITransport::Tests::AllocationProbe::Begin();
				for (std::uint64_t I = 1; I <= 100 && Good; ++I)
				{
					F.Time(I, I * 1000000);
					auto R = F.Register();
					Good &= R.Disposition == ECognitionDisposition::Ready;
					if (!Good)
					{
						break;
					}
					auto H = F.Heard(R.Audience, I, I * 1000000 - 2, I * 1000000 - 1);
					H.Localization->SampleUs = I * 1000000 - 3;
					F.Capture(H);
					Good &= F.State.Data->BeliefsStep() == ERuntimeStatus::Ready && F.Slot(R.Audience).Cues[0].Value.bCommitted;
					F.State.CloseSource(CognitionOwner, I);
					Good &= F.State.Data->Find(R.Audience) == UINT32_MAX;
				}
				Good &= F.State.Shutdown(100) == ERuntimeStatus::Ready;
				NewCalls = AITransport::Tests::AllocationProbe::End();
			}
			Attempts = RuntimeSupport::FFallibleAllocation::AllocationAttempts() - Before;
		});
	Owner.join();
	COG_REQUIRE(Good && Attempts == 0 && NewCalls == 0);
	return true;
}
} // namespace Nexus::AIRuntime::Tests
int main(int N, char** V)
{
	using namespace Nexus::AIRuntime::Tests;
	if (N != 2)
	{
		return 2;
	}
	const std::string_view C = V[1];
	return (C == "preparation" ? CognitionPreparation()
			: C == "evidence"  ? CognitionEvidence()
			: C == "coverage"  ? CognitionCoverage()
			: C == "vision"	   ? CognitionVision()
			: C == "hot"	   ? CognitionBeliefsHot()
							   : false)
			   ? 0
			   : 1;
}
