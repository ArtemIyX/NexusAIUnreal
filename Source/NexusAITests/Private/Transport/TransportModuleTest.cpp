#include "AITransport/SpscChannel.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::AITransport::Tests
{
struct FTransportSmokeHeader
{
	std::uint64_t Id = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTransportModuleTest, "NexusAI.Transport.Channel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTransportModuleTest::RunTest(const FString&)
{
	TSpscChannel<FTransportSmokeHeader, 4> Channel;
	FChannelConfig Config;
	Config.Slots = 1;
	Config.MaxPayloadBytes = 4;
	if (!TestTrue(TEXT("Portable typed channel prepares through its module"), Channel.Prepare(Config) == ETransportStatus::Success))
	{
		return false;
	}
	TSpscChannel<FTransportSmokeHeader, 4>::FMessage Message;
	Message.Header.Id = 42;
	Message.PayloadBytes = 1;
	Message.Payload[0] = std::byte{7};
	TestTrue(TEXT("Copied typed value enters bounded channel"), Channel.TryPush(Message) == ETransportStatus::Success
		&& Channel.TryPush(Message) == ETransportStatus::Full);
	Channel.Close();
	TSpscChannel<FTransportSmokeHeader, 4>::FMessage Output;
	TestTrue(TEXT("Close permits draining published bytes without engine progress"), Channel.TryPop(Output) == ETransportStatus::Success
		&& Output.Header.Id == 42 && Output.PayloadBytes == 1 && Output.Payload[0] == std::byte{7});
	return TestTrue(TEXT("Closed channel cannot publish or dequeue additional values"), Channel.TryPush(Message) == ETransportStatus::Closed
		&& Channel.TryPop(Output) == ETransportStatus::Closed);
}
}
#endif
