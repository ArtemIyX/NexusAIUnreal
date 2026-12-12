#include "SpatialQueryAssetFixture.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Spatial/NexusSpatialQuery.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include <algorithm>

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialQueryAssetTest, "NexusAI.Spatial.Authoring.Asset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialQueryAssetTest::RunTest(const FString&)
{
	UNexusSpatialQuery* Original = NewObject<UNexusSpatialQuery>();
	UNexusSpatialQuery* Restored = NewObject<UNexusSpatialQuery>();
	if (!TestTrue(TEXT("Create transient spatial query assets"), IsValid(Original) && IsValid(Restored)))
	{
		return false;
	}
	FSpatialQueryAssetFixture::Author(*Original);
	if (!TestTrue(TEXT("Reflected authoring cooks a validated immutable query"),
		Original->RecookAuthoring() == ESpatialStatus::Ready))
	{
		return false;
	}
	const FSpatialCookedQueryLease Baseline = Original->AcquireRevision();
	if (!TestTrue(TEXT("Authoring matches the portable golden revision"),
		Baseline && Baseline->GetRevision() == FSpatialQueryAssetFixture::ExpectedRevision))
	{
		return false;
	}
	TArray<uint8> Archive;
	FObjectWriter Writer(Original, Archive);
	FObjectReader Reader(Restored, Archive);
	const FSpatialCookedQueryLease Loaded = Restored->AcquireRevision();
	TestTrue(TEXT("Object serialization round-trips the portable payload"),
		!Writer.IsError() && !Reader.IsError() && Loaded
			&& Loaded->GetRevision() == Baseline->GetRevision() && std::ranges::equal(Loaded->GetBytes(), Baseline->GetBytes()));
	const UNexusSpatialQuery* Duplicate = DuplicateObject(Original, GetTransientPackage());
	const FSpatialCookedQueryLease Copied = Duplicate ? Duplicate->AcquireRevision() : FSpatialCookedQueryLease{};
	TestTrue(TEXT("Object duplication carries the native cooked revision"),
		Copied && std::ranges::equal(Copied->GetBytes(), Baseline->GetBytes()));

	Original->Radius = -1.0;
	TestTrue(TEXT("An invalid edit preserves the active query revision"),
		Original->RecookAuthoring() == ESpatialStatus::InvalidInput && Original->AcquireRevision().get() == Baseline.get());
	Original->Radius = 21.0;
	Original->Kind = ENexusSpatialQueryKind::FindFiringPosition;
	if (!TestTrue(TEXT("Valid edit publishes a new immutable revision"), Original->RecookAuthoring() == ESpatialStatus::Ready))
	{
		return false;
	}
	const FSpatialCookedQueryLease Edited = Original->AcquireRevision();
	if (!TestTrue(TEXT("Prior acquired revision survives editing"),
		Edited && Edited->GetRevision() != Baseline->GetRevision()
			&& Edited->GetDefinition().Kind == ESpatialQueryKind::FindFiringPosition && Baseline->GetDefinition().Radius == 20.0))
	{
		return false;
	}

	constexpr int32 EnvelopeBytes = sizeof(uint32) * 2;
	const int32 VersionOffset = Archive.Num() - static_cast<int32>(FSpatialCookedQuery::PayloadSize) - EnvelopeBytes;
	if (!TestTrue(TEXT("Writer produced an explicit archive envelope"), VersionOffset >= 0))
	{
		return false;
	}
	TArray<uint8> Oversized = Archive;
	FMemoryWriter BadSize(Oversized, false);
	BadSize.Seek(VersionOffset + sizeof(uint32));
	uint32 LargerThanPayload = FSpatialCookedQuery::PayloadSize + 1;
	BadSize << LargerThanPayload;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	FObjectReader BadCount(Original, Oversized);
	TestTrue(TEXT("Invalid envelope count preserves the active revision without allocating"),
		BadCount.IsError() && Original->AcquireRevision().get() == Edited.get()
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before
			&& BadCount.Tell() == VersionOffset + EnvelopeBytes);
	TArray<uint8> Truncated = Archive;
	Truncated.SetNum(Truncated.Num() - 1, EAllowShrinking::No);
	FObjectReader ShortRead(Original, Truncated);
	TestTrue(TEXT("Truncated archived payload preserves the active revision"),
		ShortRead.IsError() && Original->AcquireRevision().get() == Edited.get());

	TArray<uint8> Unsupported = Archive;
	FMemoryWriter BadVersion(Unsupported, false);
	BadVersion.Seek(VersionOffset);
	uint32 UnknownVersion = 2;
	BadVersion << UnknownVersion;
	FObjectReader BadHeader(Original, Unsupported);
	TestTrue(TEXT("Unsupported archive envelope version preserves the active revision"),
		BadHeader.IsError() && Original->AcquireRevision().get() == Edited.get());
	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		FObjectReader AllocationFailure(Original, Archive);
		TestTrue(TEXT("Allocation failure loading a replacement preserves the active revision"),
			AllocationFailure.IsError() && Original->AcquireRevision().get() == Edited.get());
	}
	TArray<uint8> Trailing = Archive;
	Trailing.Add(0x5C);
	FObjectReader CookedTail(Trailing);
	CookedTail.SetIsLoadingFromCookedPackage(true);
	Original->Serialize(CookedTail);
	TestTrue(TEXT("Cooked export trailing data rejects before replacing the active revision"),
		CookedTail.IsError() && Original->AcquireRevision().get() == Edited.get()
			&& CookedTail.Tell() == VersionOffset + EnvelopeBytes);
	FObjectReader GenericTail(Restored, Trailing);
	TestTrue(TEXT("Generic memory archives leave following data unread"),
		!GenericTail.IsError() && Restored->AcquireRevision().get() == Loaded.get() && GenericTail.Tell() == Archive.Num());

	FObjectReader ValidReload(Original, Archive);
	const FSpatialCookedQueryLease Reload = Original->AcquireRevision();
	TestTrue(TEXT("A subsequent valid archive can publish after rejection"),
		!ValidReload.IsError() && Reload && Reload->GetRevision() == Baseline->GetRevision());
	return true;
}
}
#endif
