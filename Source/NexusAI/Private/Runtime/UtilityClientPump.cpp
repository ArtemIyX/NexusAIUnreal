#include "Runtime/UtilityClientPump.h"

#include "Misc/CoreDelegates.h"

#include <array>
#include <utility>

namespace Nexus::Utility
{
namespace
{
constexpr std::size_t MaxClientSessions = 32;
std::array<RuntimeSupport::TShared<FUtilityClientSession>, MaxClientSessions> Sessions;
FDelegateHandle PumpDelegate;

void PumpUtilityClients()
{
	for (const auto& Session : Sessions)
	{
		if (Session)
		{
			FUtilityClientProgress Progress;
			static_cast<void>(Session->Pump({}, Progress));
		}
	}
}
}

bool RegisterUtilityClient(RuntimeSupport::TShared<FUtilityClientSession> Session)
{
	if (!IsInGameThread() || !Session)
	{
		return false;
	}
	for (auto& Anchor : Sessions)
	{
		if (!Anchor)
		{
			Anchor = std::move(Session);
			if (!PumpDelegate.IsValid())
			{
				PumpDelegate = FCoreDelegates::OnEndFrame.AddStatic(&PumpUtilityClients);
			}
			return true;
		}
	}
	return false;
}

void UnregisterUtilityClient(const RuntimeSupport::TShared<FUtilityClientSession>& Session)
{
	if (!IsInGameThread())
	{
		return;
	}
	for (auto& Anchor : Sessions)
	{
		if (Anchor.get() == Session.get())
		{
			Anchor.reset();
		}
	}
}

void ShutdownUtilityClients()
{
	FCoreDelegates::OnEndFrame.Remove(PumpDelegate);
	PumpDelegate.Reset();
	for (auto& Session : Sessions)
	{
		if (Session)
		{
			static_cast<void>(Session->Close());
			Session.reset();
		}
	}
}
}
