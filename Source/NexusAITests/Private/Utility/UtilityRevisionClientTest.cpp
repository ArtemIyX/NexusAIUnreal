#include "Utility/UtilityRevisionClient.h"
#include "UtilityLiveProfileFixture.h"
#include "AIRuntime/RuntimeInstance.h"
#include "Misc/AutomationTest.h"
#include "UObject/GarbageCollection.h"

#include <algorithm>
#include <thread>
#include <utility>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Utility::Tests
{
namespace
{
bool PreparePublication(AIRuntime::FRuntimeInstance& Instance, AIRuntime::FRuntimeOwner& Owner,
	AIRuntime::FUtilityRevisionPublisher& Publisher)
{
	AIRuntime::FRuntimeConfig Config;
	Config.MaxAgents = 1;
	Config.Utility.bEnabled = true;
	return Instance.Prepare(Config) == AIRuntime::ERuntimeStatus::Ready
		&& Instance.Start(Owner) == AIRuntime::ERuntimeStatus::Ready
		&& Instance.AcquireUtilityPublisher(Owner, Publisher) == AIRuntime::ERuntimeStatus::Ready;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityRevisionAssetLifetimeTest, "NexusAI.Utility.Publication.AssetLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityRevisionAssetLifetimeTest::RunTest(const FString&)
{
	auto Instance = RuntimeSupport::TryMakeShared<AIRuntime::FRuntimeInstance>();
	AIRuntime::FRuntimeOwner Owner;
	AIRuntime::FUtilityRevisionPublisher Publisher;
	if (!TestTrue(TEXT("Public owner API supplies a pure publisher"), Instance && PreparePublication(*Instance, Owner, Publisher)))
	{
		return false;
	}
	UNexusUtilityProfile* Asset = &FUtilityLiveProfileFixture::Make();
	if (!TestFalse(TEXT("In-memory asset cooks"), static_cast<bool>(Asset->RecookAuthoring())))
	{
		return false;
	}
	TWeakObjectPtr<UNexusUtilityProfile> WeakAsset(Asset);
	FUtilityPublishedRevision First;
	if (!TestTrue(TEXT("Asset revision publishes"), PublishUtilityAssetRevision(Asset, Publisher, First).Status == EUtilityAssetPublicationStatus::Ready))
	{
		return false;
	}
	const std::vector<std::byte> FirstBytes(First.Profile->GetCooked().GetBytes().begin(), First.Profile->GetCooked().GetBytes().end());
	Asset->Options[0].Weight = 0.5F;
	FUtilityPublishedRevision Replacement;
	if (!TestTrue(TEXT("Replacement publishes independently"), !Asset->RecookAuthoring()
		&& PublishUtilityAssetRevision(Asset, Publisher, Replacement).Status == EUtilityAssetPublicationStatus::Ready
		&& Replacement.Key.Revision != First.Key.Revision))
	{
		return false;
	}
	const UNexusUtilityProfile* DestroyedAsset = Asset;
	Asset = nullptr;
	CollectGarbage(RF_NoFlags);
	TestFalse(TEXT("Publication retains no UObject"), WeakAsset.IsValid());
	TestTrue(TEXT("Prior publication retains exact bytes after replacement and asset collection"),
		std::ranges::equal(First.Profile->GetCooked().GetBytes(), FirstBytes));
	AddExpectedError(TEXT("Utility asset revision publication requires the game thread"), EAutomationExpectedErrorFlags::Contains, 1);
	bool bPublishedOffThread = false;
	bool bDestroyedAssetRejected = false;
	std::thread Publish([&]
	{
		FUtilityPublishedRevision Sentinel = First;
		bDestroyedAssetRejected = PublishUtilityAssetRevision(DestroyedAsset, Publisher, Sentinel).Status == EUtilityAssetPublicationStatus::WrongThread
			&& Sentinel.Key == First.Key && Sentinel.Profile.get() == First.Profile.get();
		AIRuntime::FUtilityRevisionKey Key;
		bPublishedOffThread = Publisher.TryPublish(First.Profile, Key) == AIRuntime::EUtilityPublicationStatus::Ready && Key == First.Key;
	});
	Publish.join();
	TestTrue(TEXT("Destroyed asset pointer is rejected off thread before UObject access"), bDestroyedAssetRejected);
	TestTrue(TEXT("Pure revision publication succeeds off thread after asset destruction"), bPublishedOffThread);
	TestTrue(TEXT("Stop closes publication without client acknowledgement"), Instance->Stop() == AIRuntime::ERuntimeStatus::Ready);
	Instance.reset();
	bool bReleasedOffThread = false;
	std::thread Release([OwnedPublisher = std::move(Publisher), OwnedFirst = std::move(First),
		OwnedReplacement = std::move(Replacement), &bReleasedOffThread]() mutable
	{
		OwnedPublisher = {};
		OwnedReplacement = {};
		OwnedFirst = {};
		bReleasedOffThread = true;
	});
	Release.join();
	TestTrue(TEXT("Final catalog and profile releases complete on another thread"), bReleasedOffThread);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityRevisionThreadBoundaryTest, "NexusAI.Utility.Publication.ThreadBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityRevisionThreadBoundaryTest::RunTest(const FString&)
{
	AIRuntime::FRuntimeInstance Instance;
	AIRuntime::FRuntimeOwner Owner;
	AIRuntime::FUtilityRevisionPublisher Publisher;
	if (!TestTrue(TEXT("Publication fixture prepares"), PreparePublication(Instance, Owner, Publisher)))
	{
		return false;
	}
	UNexusUtilityProfile& Asset = FUtilityLiveProfileFixture::Make();
	FUtilityPublishedRevision Out;
	if (!TestTrue(TEXT("Sentinel publication succeeds"), !Asset.RecookAuthoring()
		&& PublishUtilityAssetRevision(&Asset, Publisher, Out).Status == EUtilityAssetPublicationStatus::Ready))
	{
		return false;
	}
	const AIRuntime::FUtilityRevisionKey SentinelKey = Out.Key;
	const FUtilityRuntimeProfile* SentinelProfile = Out.Profile.get();
	const auto Preserved = [&] { return Out.Key == SentinelKey && Out.Profile.get() == SentinelProfile; };
	TestTrue(TEXT("Null asset preserves output"), PublishUtilityAssetRevision(nullptr, Publisher, Out).Status == EUtilityAssetPublicationStatus::InvalidAsset && Preserved());
	UNexusUtilityProfile* Empty = NewObject<UNexusUtilityProfile>();
	TestTrue(TEXT("Uncooked asset preserves output"), PublishUtilityAssetRevision(Empty, Publisher, Out).Status == EUtilityAssetPublicationStatus::InvalidRevision && Preserved());
	AIRuntime::FUtilityRevisionPublisher MissingPublisher;
	const FUtilityAssetPublicationResult Missing = PublishUtilityAssetRevision(&Asset, MissingPublisher, Out);
	TestTrue(TEXT("Unprepared publisher preserves output and exact detail"), Missing.Status == EUtilityAssetPublicationStatus::PublicationFailure
		&& Missing.Detail == AIRuntime::EUtilityPublicationStatus::NotPrepared && Preserved());
	AddExpectedError(TEXT("Utility asset revision publication requires the game thread"), EAutomationExpectedErrorFlags::Contains, 1);
	FUtilityAssetPublicationResult WrongThread;
	std::thread Capture([&] { WrongThread = PublishUtilityAssetRevision(nullptr, Publisher, Out); });
	Capture.join();
	TestTrue(TEXT("Wrong-thread check precedes even null asset validation and preserves output"),
		WrongThread.Status == EUtilityAssetPublicationStatus::WrongThread && Preserved());
	TestTrue(TEXT("Stop succeeds"), Instance.Stop() == AIRuntime::ERuntimeStatus::Ready);
	const FUtilityAssetPublicationResult Closed = PublishUtilityAssetRevision(&Asset, Publisher, Out);
	TestTrue(TEXT("Closed publication preserves output"), Closed.Status == EUtilityAssetPublicationStatus::PublicationFailure
		&& Closed.Detail == AIRuntime::EUtilityPublicationStatus::Closed && Preserved());
	return true;
}
}
#endif
