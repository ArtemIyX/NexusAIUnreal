#include "AIRuntime/RuntimeWorker.h"
#ifndef NEXUSAI_API
#define NEXUSAI_API
#endif
#include "../../../Source/NexusAI/Public/Runtime/UnrealRuntimeHost.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <concepts>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string_view>
#include <thread>

namespace
{
using namespace Nexus;
using namespace Nexus::AIRuntime;
void Require(bool Passed, const char* Message)
{
	if (!Passed)
	{
		std::fprintf(stderr, "Condition host: %s\n", Message);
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
class FWatchdog
{
public:
	FWatchdog() : Thread([this]
	{
		std::unique_lock Lock(Mutex);
		if (!Changed.wait_for(Lock, std::chrono::seconds(15), [this] { return bDone; }))
		{
			std::fprintf(stderr, "Condition host cleanup timed out\n");
			std::_Exit(3);
		}
	}) {}
	~FWatchdog()
	{
		{
			std::lock_guard Lock(Mutex);
			bDone = true;
		}
		Changed.notify_one();
		Thread.join();
	}
private:
	std::mutex Mutex;
	std::condition_variable Changed;
	bool bDone = false;
	std::thread Thread;
};
template<class T> concept CConditionHost = requires(T& Host, const T& ConstHost, FConditionBundlePublisher& Publisher,
	std::span<std::byte> Bytes, ConditionVM::FConditionBundleKey& Key, std::size_t& Count, std::span<FConditionBundleVisibility> Visibility)
{
	{ Host.AcquireConditionBundlePublisher(Publisher) } noexcept -> std::same_as<ERuntimeStatus>;
	{ ConstHost.CopyConditionBundleRevision(0, Bytes, Key, Count) } noexcept -> std::same_as<ERuntimeStatus>;
	{ ConstHost.CopyConditionBundleVisibility(Visibility, Count) } noexcept -> std::same_as<ERuntimeStatus>;
};
static_assert(CConditionHost<FRuntimeExecutionSession> && CConditionHost<FRuntimeHostLoop>
	&& CConditionHost<FRuntimeWorker> && CConditionHost<FUnrealRuntimeHost>);
ConditionVM::FConditionBundleLease Bundle()
{
	const std::array<Blackboard::FBlackboardKeyDefinition, 1> Agent{{{"Enabled", Blackboard::EBlackboardValueType::Bool, true, 1}}};
	const std::array<Blackboard::FBlackboardKeyDefinition, 1> Squad{{{"Active", Blackboard::EBlackboardValueType::Bool, false, 2}}};
	const std::array<std::uint8_t, 3> Code{0x01, 1, 0x7f};
	const std::array<ConditionVM::FConditionBundleProgramInput, 1> Programs{{{7,
		{ConditionVM::FConditionAbi::Version, ConditionVM::EConditionResultKind::Bool, std::as_bytes(std::span{Code}), {}, {}}}}};
	ConditionVM::FConditionBundleLease Out;
	Require(ConditionVM::FConditionBundle::Prepare({{91, 3}, Agent, Squad, Programs}, {}, Out).Status
		== ConditionVM::EConditionBundleStatus::Ready, "prepare owned immutable bundle");
	return Out;
}
auto Runtime(FRuntimeOwner& Owner)
{
	auto Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	FRuntimeConfig Config;
	Config.MaxAgents = 0;
	Config.ConditionBundles.bEnabled = true;
	Config.Admission.MaxStreams = 1;
	Config.Admission.TraceRecordsPerStream = 8;
	Config.Admission.MaxReplayRecords = 16;
	Require(Instance && Instance->Prepare(Config) == ERuntimeStatus::Ready
		&& Instance->Start(Owner) == ERuntimeStatus::Ready, "prepare and start recorded runtime");
	Require(Instance->BeginPerceptionRecording(Owner) == ERuntimeStatus::Ready
		&& Instance->Pause(Owner) == ERuntimeStatus::Ready, "pristine recording before host claim");
	return Instance;
}
template<CConditionHost T> void Refused(T& Host, ERuntimeStatus Expected)
{
	std::array<std::byte, 4096> Bytes;
	Bytes.fill(std::byte{0xa5});
	const FSaved SavedBytes(Bytes);
	ConditionVM::FConditionBundleKey Key{77, 88};
	std::size_t Count = 999;
	Require(Host.CopyConditionBundleRevision(0, Bytes, Key, Count) == Expected
		&& Key == ConditionVM::FConditionBundleKey{77, 88} && Count == 999 && SavedBytes.Matches(Bytes), "refused revision preserves complete outputs");
	std::array<FConditionBundleVisibility, 8> Visibility{};
	const FSaved SavedVisibility(Visibility);
	Require(Host.CopyConditionBundleVisibility(Visibility, Count) == Expected
		&& Count == 999 && SavedVisibility.Matches(Visibility), "refused visibility preserves complete outputs");
}
template<CConditionHost T> void Export(T& Host, const ConditionVM::FConditionBundleLease& Lease)
{
	std::array<std::byte, 4096> Bytes;
	Bytes.fill(std::byte{0xa5});
	const FSaved SavedBytes(Bytes);
	ConditionVM::FConditionBundleKey Key{77, 88};
	std::size_t Count = 999;
	const auto Canonical = Lease->GetCanonicalBytes();
	Require(Canonical.size() > 0 && Canonical.size() < Bytes.size(), "bounded fixture canonical bytes");
	Require(Host.CopyConditionBundleRevision(0, std::span{Bytes}.first(Canonical.size() - 1), Key, Count) == ERuntimeStatus::CapacityExceeded
		&& Key == ConditionVM::FConditionBundleKey{77, 88} && Count == 999 && SavedBytes.Matches(Bytes), "short revision preserves complete outputs");
	Require(Host.CopyConditionBundleRevision(1, Bytes, Key, Count) == ERuntimeStatus::UnknownRequest
		&& Key == ConditionVM::FConditionBundleKey{77, 88} && Count == 999 && SavedBytes.Matches(Bytes), "unknown revision preserves complete outputs");
	Require(Host.CopyConditionBundleRevision(0, Bytes, Key, Count) == ERuntimeStatus::Ready
		&& Key == Lease->GetKey() && Count == Canonical.size() && std::equal(Canonical.begin(), Canonical.end(), Bytes.begin()), "copied stopped manifest equals owned canonical bundle");
	Require(std::all_of(Bytes.begin() + Count, Bytes.end(), [](auto Byte) { return Byte == std::byte{0xa5}; }), "export preserves unused byte tail");
	std::array<FConditionBundleVisibility, 8> Visibility{};
	const FSaved SavedVisibility(Visibility);
	Count = 999;
	Require(Host.CopyConditionBundleVisibility({}, Count) == ERuntimeStatus::CapacityExceeded
		&& Count == 999 && SavedVisibility.Matches(Visibility), "short visibility preserves count and rows");
	Require(Host.CopyConditionBundleVisibility(Visibility, Count) == ERuntimeStatus::Ready
		&& Count == 1 && Visibility[0].Tick == 1 && Visibility[0].PublishedPrefix == 1, "recorded first owner cutoff exposes complete published prefix");
}
template<CConditionHost T> void Publish(T& Host, const ConditionVM::FConditionBundleLease& Lease, FConditionBundlePublisher& Publisher)
{
	Require(Host.AcquireConditionBundlePublisher(Publisher) == ERuntimeStatus::Ready, "acquire forwarded publisher");
	ConditionVM::FConditionBundleKey Key;
	Require(Publisher.TryPublish(Lease, Key) == EConditionBundlePublicationStatus::Ready && Key == Lease->GetKey(), "publish pure bundle through host-owned catalog");
}
void Closed(const FConditionBundlePublisher& Publisher, const ConditionVM::FConditionBundleLease& Lease)
{
	ConditionVM::FConditionBundleKey Key{77, 88};
	Require(Publisher.TryPublish(Lease, Key) == EConditionBundlePublicationStatus::Closed
		&& Key == ConditionVM::FConditionBundleKey{77, 88}, "retained publisher closes and preserves output");
}
void Session()
{
	FRuntimeExecutionSession Host;
	Refused(Host, ERuntimeStatus::NotPrepared);
	FRuntimeOwner Owner;
	auto Instance = Runtime(Owner);
	auto Lease = Bundle();
	Require(FRuntimeExecutionSession::Claim(Instance, Owner, Host) == ERuntimeStatus::Ready, "claim session");
	FConditionBundlePublisher Publisher;
	Publish(Host, Lease, Publisher);
	Refused(Host, ERuntimeStatus::InvalidTransition);
	Require(Host.Resume() == ERuntimeStatus::Ready, "resume claimed session");
	FRuntimeAdvanceResult Advance;
	Require(Host.StepTicks(2, Advance) == ERuntimeStatus::Ready && Advance.Steps == 2, "session owns advancement");
	Require(Host.Stop() == ERuntimeStatus::Ready, "stop claimed session");
	Export(Host, Lease);
	Closed(Publisher, Lease);
	Require(Host.Release() == ERuntimeStatus::Ready, "release stopped session");
	Refused(Host, ERuntimeStatus::NotPrepared);
}
void Loop()
{
	FRuntimeHostLoop Host;
	Refused(Host, ERuntimeStatus::NotPrepared);
	FRuntimeOwner Owner;
	auto Instance = Runtime(Owner);
	auto Lease = Bundle();
	Require(Host.Start(Instance, Owner) == ERuntimeWorkerStatus::Ready, "claim value-driven loop");
	FConditionBundlePublisher Publisher;
	Publish(Host, Lease, Publisher);
	Refused(Host, ERuntimeStatus::InvalidTransition);
	FRuntimeHostDecision Decision;
	Require(Host.Poll(0, {}, Decision) == ERuntimeWorkerStatus::Ready
		&& Host.Poll(40'000'000, {}, Decision) == ERuntimeWorkerStatus::Ready && Decision.bAdvanced, "loop advances from monotonic values");
	Require(Host.Stop() == ERuntimeStatus::Ready, "stop value-driven loop");
	Export(Host, Lease);
	Closed(Publisher, Lease);
	Require(Host.Release() == ERuntimeStatus::Ready, "release value-driven loop");
	Refused(Host, ERuntimeStatus::NotPrepared);
}
template<class F> auto Retry(F&& Call)
{
	auto Status = Call();
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (Status == ERuntimeStatus::Busy && std::chrono::steady_clock::now() < Deadline)
	{
		std::this_thread::yield();
		Status = Call();
	}
	return Status;
}
bool WaitForTick(FRuntimeWorker& Host, bool Stopped)
{
	const auto Deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (std::chrono::steady_clock::now() < Deadline)
	{
		FRuntimeWorkerObservation Observation;
		const auto Status = Host.TryObserve(Observation);
		if (Status == ERuntimeWorkerStatus::Ready)
		{
			if (Stopped ? Observation.Runtime.Lifecycle == ERuntimeLifecycle::Stopped : Observation.Runtime.Clock.Tick >= 2)
			{
				return Observation.Status == ERuntimeWorkerStatus::Ready;
			}
		}
		else if (Status != ERuntimeWorkerStatus::Busy) { return false; }
		std::this_thread::yield();
	}
	return false;
}
void Native()
{
	FWatchdog Watchdog;
	FRuntimeWorker Host;
	Refused(Host, ERuntimeStatus::NotPrepared);
	FRuntimeOwner Owner;
	auto Instance = Runtime(Owner);
	auto Lease = Bundle();
	Require(Host.Start(Instance, Owner, {false}) == ERuntimeWorkerStatus::Ready, "claim automatic native worker paused");
	FConditionBundlePublisher Publisher;
	Require(Retry([&] { return Host.AcquireConditionBundlePublisher(Publisher); }) == ERuntimeStatus::Ready, "native publisher acquisition with loop gate");
	ConditionVM::FConditionBundleKey Key;
	Require(Publisher.TryPublish(Lease, Key) == EConditionBundlePublicationStatus::Ready && Key == Lease->GetKey(), "native controller publishes while owner thread parked");
	std::array<std::byte, 4096> Bytes{};
	const FSaved Saved(Bytes);
	std::size_t Count = 999;
	Key = {77, 88};
	Require(Retry([&] { return Host.CopyConditionBundleRevision(0, Bytes, Key, Count); }) == ERuntimeStatus::InvalidTransition
		&& Saved.Matches(Bytes) && Count == 999 && Key == ConditionVM::FConditionBundleKey{77, 88}, "live native readout refused without mutation");
	std::array<FConditionBundleVisibility, 8> Visibility{};
	const FSaved SavedVisibility(Visibility);
	Require(Retry([&] { return Host.CopyConditionBundleVisibility(Visibility, Count); }) == ERuntimeStatus::InvalidTransition
		&& SavedVisibility.Matches(Visibility) && Count == 999, "live native visibility refused without mutation");
	Require(Host.RequestResume() == ERuntimeWorkerStatus::Ready && WaitForTick(Host, false), "automatic owned worker advances without manual pumping");
	Require(Host.RequestStop() == ERuntimeWorkerStatus::Ready && WaitForTick(Host, true), "native owner stops before join");
	Refused(Host, ERuntimeStatus::InvalidTransition);
	Require(Host.Join() == ERuntimeWorkerStatus::Ready, "native join retains history owner");
	Export(Host, Lease);
	Closed(Publisher, Lease);
	Require(Host.Reset() == ERuntimeWorkerStatus::Ready, "release native history ownership");
	Refused(Host, ERuntimeStatus::NotPrepared);
}
}
int main(int Argc, char** Argv)
{
	const std::string_view Case = Argc > 1 ? Argv[1] : "";
	if (Case == "session") { Session(); }
	else if (Case == "loop") { Loop(); }
	else if (Case == "native") { Native(); }
	else { return 2; }
	std::puts("Condition bundle host passed");
	return 0;
}
