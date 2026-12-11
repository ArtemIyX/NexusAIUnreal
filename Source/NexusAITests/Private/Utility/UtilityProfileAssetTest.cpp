#include "Utility/NexusUtilityProfile.h"

#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
class FUtilityAssetFixture
{
public:
	[[nodiscard]] static UNexusUtilityProfile& Make();

	static constexpr int32 HealthId = 10;
	static constexpr int32 BusyId = 20;
	static constexpr int32 SuppliesId = 30;
	static constexpr int32 HealOption = 100;
	static constexpr int32 RestOption = 110;
	static constexpr int32 IdleOption = 120;

private:
	static void AddFacts(UNexusUtilityProfile& Asset);
	static void AddOptions(UNexusUtilityProfile& Asset);

	static constexpr int32 NeedsBucket = 5;
	static constexpr int32 FallbackBucket = 6;
};

UNexusUtilityProfile& FUtilityAssetFixture::Make()
{
	UNexusUtilityProfile& Asset = *NewObject<UNexusUtilityProfile>();
	Asset.ProfileId = 42;
	Asset.FallbackOptionId = IdleOption;
	FNexusUtilityBucket& Needs = Asset.Buckets.AddDefaulted_GetRef();
	Needs.Id = NeedsBucket;
	Needs.Rank = 2;
	Asset.Buckets.AddDefaulted_GetRef().Id = FallbackBucket;
	AddFacts(Asset);
	AddOptions(Asset);
	return Asset;
}

void FUtilityAssetFixture::AddFacts(UNexusUtilityProfile& Asset)
{
	FNexusUtilityFact& Health = Asset.Facts.AddDefaulted_GetRef();
	Health.Id = HealthId;
	Health.bHasDefault = true;
	Health.DefaultValue = 0.25;
	FNexusUtilityFact& Busy = Asset.Facts.AddDefaulted_GetRef();
	Busy.Id = BusyId;
	Busy.Type = ENexusUtilityFactType::Bool;
	Busy.Unit = ENexusUtilityFactUnit::Unitless;
	Busy.bIsSafety = true;
	FNexusUtilityFact& Supplies = Asset.Facts.AddDefaulted_GetRef();
	Supplies.Id = SuppliesId;
	Supplies.Type = ENexusUtilityFactType::Int32;
	Supplies.Unit = ENexusUtilityFactUnit::Count;
	Supplies.Maximum = 10.0;
}

void FUtilityAssetFixture::AddOptions(UNexusUtilityProfile& Asset)
{
	FNexusUtilityOption& Heal = Asset.Options.AddDefaulted_GetRef();
	Heal.Id = HealOption;
	Heal.HfsmStateId = HealOption;
	Heal.BucketId = NeedsBucket;
	Heal.EnterGate = ENexusUtilityGateMode::All;
	Heal.GateClauses.Add({HealthId, ENexusUtilityGateComparison::LessEqual, 0.5});
	Heal.GateClauses.Add({BusyId, ENexusUtilityGateComparison::NotEqual, 1.0});
	Heal.GateClauses.Add({SuppliesId, ENexusUtilityGateComparison::GreaterEqual, 1.0});
	FNexusUtilityConsideration& Benefit = Heal.Considerations.AddDefaulted_GetRef();
	Benefit.FactId = HealthId;
	Benefit.CurveShape = ENexusUtilityCurveShape::Inverse;

	FNexusUtilityOption& Rest = Asset.Options.AddDefaulted_GetRef();
	Rest.Id = RestOption;
	Rest.HfsmStateId = RestOption;
	Rest.BucketId = NeedsBucket;
	Rest.EnterGate = ENexusUtilityGateMode::Any;
	Rest.GateClauses.Add({BusyId, ENexusUtilityGateComparison::Equal, 0.0});
	Rest.GateClauses.Add({SuppliesId, ENexusUtilityGateComparison::GreaterEqual, 1.0});
	FNexusUtilityOption& Idle = Asset.Options.AddDefaulted_GetRef();
	Idle.Id = IdleOption;
	Idle.HfsmStateId = IdleOption;
	Idle.BucketId = FallbackBucket;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityProfileAssetTest, "NexusAI.Utility.Profile.AssetRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityProfileAssetTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Original = FUtilityAssetFixture::Make();
	const FUtilityProfileError Error = Original.RecookAuthoring();
	if (!TestTrue(FString::Printf(TEXT("Authored profile cooks (status %u, id %u)"),
		static_cast<unsigned>(Error.Status), Error.Id), !Error))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease First = Original.AcquireRevision();
	const TArray<uint8> Cooked(Original.GetCookedBytes());
	TArray<uint8> ArchiveBytes;
	FObjectWriter Writer(&Original, ArchiveBytes);
	UNexusUtilityProfile& Restored = *NewObject<UNexusUtilityProfile>();
	FObjectReader Reader(&Restored, ArchiveBytes);
	const FUtilityRuntimeProfileLease Reloaded = Restored.AcquireRevision();
	if (!TestTrue(TEXT("Asset deserialize binds the cooked profile"), !Reader.IsError() && static_cast<bool>(Reloaded)))
	{
		return false;
	}
	TestEqual(TEXT("Asset reload preserves cooked bytes"), TArray<uint8>(Restored.GetCookedBytes()), Cooked);
	TestEqual(TEXT("Asset reload preserves revision"), Reloaded->GetCooked().GetRevision(), First->GetCooked().GetRevision());
	const UNexusUtilityProfile* Duplicate = DuplicateObject(&Original, GetTransientPackage());
	if (!TestTrue(TEXT("Asset duplication carries the native revision"), Duplicate && Duplicate->AcquireRevision()))
	{
		return false;
	}
	TestEqual(TEXT("Duplicate preserves cooked bytes"), TArray<uint8>(Duplicate->GetCookedBytes()), Cooked);

	const FUtilityProfileOption* Heal = Reloaded->GetCooked().FindOption(FUtilityAssetFixture::HealOption);
	if (!TestNotNull(TEXT("Authoring mapped the option ID"), Heal))
	{
		return false;
	}
	TestEqual(TEXT("Inverse LUT begins at one"), Heal->Considerations[0].Samples.front(), 1.0F);
	TestEqual(TEXT("Inverse LUT ends at zero"), Heal->Considerations[0].Samples.back(), 0.0F);

	constexpr int32 WireLayoutHashOffset = 5 * sizeof(std::uint32_t);
	TArray<uint8> BadLayout = Cooked;
	BadLayout[WireLayoutHashOffset] ^= 0x40;
	TestTrue(TEXT("Layout mismatch is rejected"),
		Restored.InstallCooked(BadLayout).Status == EUtilityProfileStatus::InvalidLayout);
	TestTrue(TEXT("Rejected cook leaves the loaded lease active"), Restored.AcquireRevision().get() == Reloaded.get());
	TestEqual(TEXT("Rejected cook leaves serialized data unchanged"), TArray<uint8>(Restored.GetCookedBytes()), Cooked);

	Original.Options[0].Weight = 0.5F;
	if (!TestFalse(TEXT("Valid change publishes another revision"), static_cast<bool>(Original.RecookAuthoring())))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Second = Original.AcquireRevision();
	TestNotEqual(TEXT("Revision hash changes after recook"), Second->GetCooked().GetRevision(), First->GetCooked().GetRevision());
	TestEqual(TEXT("Pinned first revision retained its weight"),
		First->GetCooked().FindOption(FUtilityAssetFixture::HealOption)->Weight, 1.0F);
	Original.Options[0].Weight = -1.0F;
	TestTrue(TEXT("Invalid authoring change is rejected"),
		Original.RecookAuthoring().Status == EUtilityProfileStatus::InvalidOption);
	TestTrue(TEXT("Invalid edit retains the older publication"), Original.AcquireRevision().get() == Second.get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityProfileBoundsTest, "NexusAI.Utility.Profile.BoundedPublication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityProfileBoundsTest::RunTest(const FString&)
{
	using FAllocation = RuntimeSupport::FFallibleAllocation;
	UNexusUtilityProfile& Asset = FUtilityAssetFixture::Make();
	if (!TestFalse(TEXT("Initial asset publishes"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Previous = Asset.AcquireRevision();
	const TArray<uint8> Cooked(Asset.GetCookedBytes());
	TArray<uint8> PriorTransaction;
	FObjectWriter Writer(PriorTransaction);
	Writer.SetIsTransacting(true);
	Asset.Serialize(Writer);

	TArray<uint8> OversizedArchive = PriorTransaction;
	const int64 LengthOffset = static_cast<int64>(OversizedArchive.Num()) - Cooked.Num() - sizeof(uint32);
	uint32 Oversized = FUtilityProfileLimits::MaxCookedBytes + 1;
	FMemoryWriter LengthWriter(OversizedArchive);
	LengthWriter.Seek(LengthOffset);
	LengthWriter << Oversized;

	const std::size_t Before = FAllocation::AllocationAttempts();
	FObjectReader BadReader(OversizedArchive);
	BadReader.SetIsTransacting(true);
	Asset.Serialize(BadReader);
	TestTrue(TEXT("Oversized serialized payload is rejected"), BadReader.IsError());
	TestEqual(TEXT("Oversized count reaches no fallible allocation"), FAllocation::AllocationAttempts(), Before);
	TestTrue(TEXT("Oversized archive keeps the previous lease"), Asset.AcquireRevision().get() == Previous.get());
	TestEqual(TEXT("Oversized archive keeps the previous bytes"), TArray<uint8>(Asset.GetCookedBytes()), Cooked);

	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		FObjectReader OomReader(PriorTransaction);
		OomReader.SetIsTransacting(true);
		Asset.Serialize(OomReader);
		TestTrue(TEXT("Serialized payload OOM is recoverable"), OomReader.IsError());
		TestTrue(TEXT("OOM preserves the existing publication"), Asset.AcquireRevision().get() == Previous.get());
	}

	Asset.Options[0].Weight = 0.5F;
	if (!TestFalse(TEXT("Second revision publishes"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	FObjectReader UndoReader(PriorTransaction);
	UndoReader.SetIsTransacting(true);
	Asset.Serialize(UndoReader);
	TestFalse(TEXT("Transaction restore deserializes"), UndoReader.IsError());
	TestEqual(TEXT("Transaction restore retains cooked bytes"), TArray<uint8>(Asset.GetCookedBytes()), Cooked);
	TestEqual(TEXT("Transaction restore retains authoring"), Asset.Options[0].Weight, 1.0F);

	FUtilityProfileOption InvalidOption;
	InvalidOption.Id = FUtilityAssetFixture::HealOption;
	InvalidOption.ClauseCount = FUtilityProfileLimits::MaxGateClauses + 1;
	const FUtilityProfileDefinition Definition{Previous->GetCooked().GetSettings(), Previous->GetCooked().GetFacts(),
		Previous->GetCooked().GetBuckets(), std::span{&InvalidOption, 1}};
	FUtilityRuntimeProfileLease Candidate = Previous;
	const std::size_t BeforePreflight = FAllocation::AllocationAttempts();
	const RuntimeSupport::FAllocationFailureScope Fault(0);
	TestTrue(TEXT("Native cook rejects oversized nested inputs before allocation"),
		FUtilityRuntimeProfile::Cook(Definition, Candidate).Status == EUtilityProfileStatus::CountLimit);
	TestEqual(TEXT("Native count preflight reaches no fallible allocation"), FAllocation::AllocationAttempts(), BeforePreflight);
	TestTrue(TEXT("Native count preflight preserves the published revision"), Candidate.get() == Previous.get());

	Asset.Options[0].GateClauses.SetNum(FUtilityProfileLimits::MaxGateClauses + 1);
	TestTrue(TEXT("Asset cook preflights oversized nested arrays"),
		Asset.CookAuthoring(Candidate).Status == EUtilityProfileStatus::CountLimit);
	TestEqual(TEXT("Asset count preflight reaches no fallible allocation"), FAllocation::AllocationAttempts(), BeforePreflight);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityProfileEmptyPayloadTest, "NexusAI.Utility.Profile.EmptyPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityProfileEmptyPayloadTest::RunTest(const FString&)
{
	UNexusUtilityProfile& Asset = FUtilityAssetFixture::Make();
	TArray<uint8> EmptyArchive;
	FObjectWriter Writer(&Asset, EmptyArchive);
	TArray<uint8> InitialTransaction;
	FObjectWriter TransactionWriter(InitialTransaction);
	TransactionWriter.SetIsTransacting(true);
	Asset.Serialize(TransactionWriter);

	UNexusUtilityProfile& FreshAsset = *NewObject<UNexusUtilityProfile>();
	FObjectReader UncookedReader(&FreshAsset, EmptyArchive);
	TestFalse(TEXT("New uncooked asset can have an empty payload"), UncookedReader.IsError());
	TestFalse(TEXT("Uncooked payload publishes no revision"), static_cast<bool>(FreshAsset.AcquireRevision()));

	FObjectReader CookedReader(EmptyArchive);
	CookedReader.SetIsLoadingFromCookedPackage(true);
	FreshAsset.Serialize(CookedReader);
	TestTrue(TEXT("Cooked empty payload is malformed"), CookedReader.IsError());

	if (!TestFalse(TEXT("Valid initial profile publishes"), static_cast<bool>(Asset.RecookAuthoring())))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Previous = Asset.AcquireRevision();
	FObjectReader EmptyReload(&Asset, EmptyArchive);
	TestTrue(TEXT("Empty in-place reload is rejected"), EmptyReload.IsError());
	TestTrue(TEXT("Empty in-place reload preserves the active lease"), Asset.AcquireRevision().get() == Previous.get());

	FObjectReader UndoReader(InitialTransaction);
	UndoReader.SetIsTransacting(true);
	Asset.Serialize(UndoReader);
	TestFalse(TEXT("Undo can restore a new asset"), UndoReader.IsError());
	TestFalse(TEXT("Undo removes the published lease"), static_cast<bool>(Asset.AcquireRevision()));
	TestTrue(TEXT("Undo restores empty cooked bytes"), Asset.GetCookedBytes().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityProfileGateTest, "NexusAI.Utility.Profile.TypedGates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityProfileGateTest::RunTest(const FString&)
{
	const UNexusUtilityProfile& Asset = FUtilityAssetFixture::Make();
	FUtilityRuntimeProfileLease Profile;
	const FUtilityProfileError Error = Asset.CookAuthoring(Profile);
	if (!TestTrue(FString::Printf(TEXT("Valid profile prepares (status %u, id %u)"),
		static_cast<unsigned>(Error.Status), Error.Id), !Error))
	{
		return false;
	}
	using FFixture = FUtilityAssetFixture;
	FUtilityFactSnapshot Facts;
	TestFalse(TEXT("Empty provider is valid"), static_cast<bool>(Profile->PrepareFacts({}, Facts)));
	TestTrue(TEXT("Health scoring default is visible"), Facts.Read(0) == 0.25 && !Facts.HasExplicitSample(0));
	bool bEligible = true;
	TestFalse(TEXT("Missing typed values evaluate through the VM"),
		static_cast<bool>(Profile->EvaluateGate(FFixture::HealOption, Facts, bEligible)));
	TestFalse(TEXT("Negation cannot turn absence into success"), bEligible);
	TestFalse(TEXT("Any mode evaluates through the VM"),
		static_cast<bool>(Profile->EvaluateGate(FFixture::RestOption, Facts, bEligible)));
	TestFalse(TEXT("Any rejects when all clauses are missing"), bEligible);

	constexpr std::array<FUtilityFactSample, 3> Samples{{
		{FFixture::SuppliesId, EUtilityFactType::Int32, EUtilityFactSource::OwnBody, 2.0},
		{FFixture::BusyId, EUtilityFactType::Bool, EUtilityFactSource::OwnBody, 0.0},
		{FFixture::HealthId, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.5}
	}};
	TestFalse(TEXT("One present Any clause suffices"), static_cast<bool>(Profile->PrepareFacts(std::span{Samples}.first(1), Facts)));
	TestFalse(TEXT("Any gate evaluates"), static_cast<bool>(Profile->EvaluateGate(FFixture::RestOption, Facts, bEligible)));
	TestTrue(TEXT("One independently satisfied clause qualifies"), bEligible);
	TestFalse(TEXT("All typed samples stage"), static_cast<bool>(Profile->PrepareFacts(Samples, Facts)));
	TestFalse(TEXT("All gate evaluates"), static_cast<bool>(Profile->EvaluateGate(FFixture::HealOption, Facts, bEligible)));
	TestTrue(TEXT("All typed clauses pass at an inclusive boundary"), bEligible);

	FUtilityFactSample Foreign = Samples.front();
	Foreign.Source = EUtilityFactSource::SanitizedTarget;
	TestTrue(TEXT("Foreign fact source is rejected"),
		Profile->PrepareFacts(std::span{&Foreign, 1}, Facts).Status == EUtilityProfileStatus::InvalidFact);
	TestFalse(TEXT("Preserved snapshot still evaluates"),
		static_cast<bool>(Profile->EvaluateGate(FFixture::HealOption, Facts, bEligible)));
	TestTrue(TEXT("Invalid sample did not overwrite the previous snapshot"), bEligible);
	return true;
}
}
#endif
