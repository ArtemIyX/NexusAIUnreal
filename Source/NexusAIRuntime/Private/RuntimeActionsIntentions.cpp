#include "RuntimeActionsData.h"
#include <algorithm>
namespace Nexus::AIRuntime
{
std::uint32_t FRuntimeActionsData::Source(FAgentSourceKey Key, bool Create) noexcept
{
	for (std::uint32_t I = 0; I < Sources.size(); ++I)
	{
		if (Sources[I].bUsed && Sources[I].Key == Key)
		{
			return Create && (Sources[I].bClosed || bStopping) ? NoActionIndex : I;
		}
	}
	if (Create && !bStopping && Key.Id && Key.Generation && Key.Connection)
	{
		for (std::uint32_t I = 0; I < Sources.size(); ++I)
		{
			if (Sources[I].bUsed && Sources[I].bClosed)
			{
				DropClosedSource(I);
			}
		}
		for (std::uint32_t I = 0; I < Sources.size(); ++I)
		{
			if (!Sources[I].bUsed)
			{
				Sources[I] = {};
				Sources[I].Key = Key;
				Sources[I].bUsed = true;
				return I;
			}
		}
	}
	return NoActionIndex;
}
std::uint32_t FRuntimeActionsData::Find(FRuntimeMachineKey Key) const noexcept
{
	for (std::uint32_t I = 0; I < Machines.size(); ++I)
	{
		if (Machines[I].bUsed && Machines[I].Observation.Key == Key)
		{
			return I;
		}
	}
	return NoActionIndex;
}
std::span<std::uint32_t> FRuntimeActionsData::Bindings(std::uint32_t Index) noexcept
{
	return std::span{BindingInvocations.data(), BindingInvocations.size()}.subspan(std::size_t(Index) * Config.MaxBindingsPerMachine,
																				   Config.MaxBindingsPerMachine);
}
void FRuntimeActionsData::CollectInvocation(std::uint32_t Index) noexcept
{
	auto& V = Invocations[Index];
	if (!V.bUsed || V.bActive || V.bCancelPending || V.BeginSequence)
	{
		return;
	}
	const auto M = Find(V.Key.Machine);
	if (M != NoActionIndex && V.Key.Binding < Config.MaxBindingsPerMachine && Bindings(M)[V.Key.Binding] == Index)
	{
		Bindings(M)[V.Key.Binding] = NoActionIndex;
	}
	V = {};
}
void FRuntimeActionsData::EndInvocation(std::uint32_t Index, ERuntimeActionCancelReason Reason) noexcept
{
	auto& V = Invocations[Index];
	if (!V.bUsed || !V.bActive)
	{
		return;
	}
	NEXUS_CHECKF(ReservedCancels != 0, "Active action lost its reserved cancellation credit");
	NEXUS_CHECKF(V.bResultReady || Seeds.NextEvent < UINT64_MAX, "Reserved cancellation event headroom was consumed");
	V.bActive = false;
	--ReservedCancels;
	if (!V.bResultReady)
	{
		V.Cancel = {};
		V.Cancel.Sequence = Seeds.NextEvent++;
		V.Cancel.Tick = Tick;
		V.Cancel.Kind = ERuntimeActionIntentionKind::Cancel;
		V.Cancel.Reason = Reason;
		V.Cancel.Destination = V.Peer;
		V.Cancel.Invocation = V.Key;
		V.bCancelPending = true;
		const auto S = Source(V.Peer, false);
		if (S != NoActionIndex)
		{
			Sources[S].Highest = V.Cancel.Sequence;
		}
		++Counters.Cancels;
	}
	CollectInvocation(Index);
}
void FRuntimeActionsData::DropClosedSource(std::uint32_t Index) noexcept
{
	auto& S = Sources[Index];
	if (!S.bUsed || !S.bClosed || bStopping)
	{
		return;
	}
	for (auto& Row : Begins)
	{
		if (Row.bUsed && Row.Value.Destination == S.Key)
		{
			Row = {};
			++Counters.DisconnectDiscards;
		}
	}
	for (std::uint32_t I = 0; I < Invocations.size(); ++I)
	{
		auto& V = Invocations[I];
		if (!V.bUsed || V.Peer != S.Key)
		{
			continue;
		}
		if (V.bActive)
		{
			EndInvocation(I, ERuntimeActionCancelReason::PeerClosed);
		}
		Counters.DisconnectDiscards += V.bCancelPending;
		V.BeginSequence = 0;
		V.bCancelPending = false;
		CollectInvocation(I);
	}
	S.Released = S.Highest;
	bool Retained = false;
	for (const auto& M : Machines)
	{
		Retained |= M.bUsed && (M.Peer == S.Key || M.Observation.Key.Subject.Source == S.Key);
	}
	for (const auto& V : Invocations)
	{
		Retained |= V.bUsed && V.Peer == S.Key;
	}
	if (!Retained)
	{
		S = {};
	}
}
EActionDisposition FRuntimeActionsData::ReadIntentions(FAgentSourceKey Peer, std::uint64_t Cursor, std::uint32_t Limit,
													   FRuntimeActionReply& Out) noexcept
{
	const auto Index = Source(Peer, false);
	if (!Limit || Limit > ActionsMaxIntentionRead)
	{
		return EActionDisposition::InvalidValue;
	}
	Out.ReleasedThrough = 0;
	Out.HighestEmitted = 0;
	Out.EndCursor = 0;
	Out.Intentions = {};
	if (Index == NoActionIndex)
	{
		return Cursor ? EActionDisposition::InvalidCursor : EActionDisposition::Ready;
	}
	const auto& S = Sources[Index];
	Out.ReleasedThrough = S.Released;
	Out.HighestEmitted = S.Highest;
	Out.EndCursor = S.Released;
	if (Cursor < S.Released)
	{
		return EActionDisposition::HistoryReleased;
	}
	if (Cursor > S.Highest)
	{
		return EActionDisposition::InvalidCursor;
	}
	std::size_t Count = 0;
	auto Insert = [&](const FRuntimeActionIntention& V)
	{
		if (V.Destination != Peer || V.Sequence <= Cursor)
		{
			return;
		}
		std::size_t Position = 0;
		while (Position < Count && ReplyIntentions[Position].Sequence < V.Sequence)
		{
			++Position;
		}
		if (Position >= Limit)
		{
			return;
		}
		const auto Last = (std::min)(Count, std::size_t(Limit - 1));
		for (auto J = Last; J > Position; --J)
		{
			ReplyIntentions[J] = ReplyIntentions[J - 1];
		}
		ReplyIntentions[Position] = V;
		Count = (std::min)(Count + 1, std::size_t(Limit));
	};
	for (const auto& Row : Begins)
	{
		if (Row.bUsed)
		{
			Insert(Row.Value);
		}
	}
	for (const auto& V : Invocations)
	{
		if (V.bUsed && V.bCancelPending)
		{
			Insert(V.Cancel);
		}
	}
	Out.Intentions = std::span{ReplyIntentions}.first(Count);
	Out.EndCursor = Count ? ReplyIntentions[Count - 1].Sequence : Cursor;
	return EActionDisposition::Ready;
}
EActionDisposition FRuntimeActionsData::ReleaseIntentions(FAgentSourceKey Peer, std::uint64_t Cursor) noexcept
{
	const auto Index = Source(Peer, false);
	if (Index == NoActionIndex)
	{
		return Cursor ? EActionDisposition::InvalidCursor : EActionDisposition::Ready;
	}
	auto& S = Sources[Index];
	if (Cursor > S.Highest)
	{
		return EActionDisposition::InvalidCursor;
	}
	if (Cursor <= S.Released)
	{
		return EActionDisposition::Ready;
	}
	for (auto& Row : Begins)
	{
		if (Row.bUsed && Row.Value.Destination == Peer && Row.Value.Sequence <= Cursor)
		{
			Row = {};
		}
	}
	for (std::uint32_t I = 0; I < Invocations.size(); ++I)
	{
		auto& V = Invocations[I];
		if (!V.bUsed || V.Peer != Peer)
		{
			continue;
		}
		if (V.BeginSequence <= Cursor)
		{
			V.BeginSequence = 0;
		}
		if (V.bCancelPending && V.Cancel.Sequence <= Cursor)
		{
			V.bCancelPending = false;
		}
		CollectInvocation(I);
	}
	S.Released = Cursor;
	return EActionDisposition::Ready;
}
ERuntimeStatus FRuntimeActionsState::CopyIntentionJournal(std::span<FRuntimeActionIntention> Out, std::size_t& OutCount) const noexcept
{
	if (!Out.empty())
	{
		const auto Output = reinterpret_cast<std::uintptr_t>(Out.data());
		const auto Counter = reinterpret_cast<std::uintptr_t>(&OutCount);
		if (Output <= Counter ? Counter - Output < Out.size_bytes() : Output - Counter < sizeof(OutCount))
		{
			return ERuntimeStatus::InvalidConfiguration;
		}
	}
	std::size_t Count = 0;
	if (Data)
	{
		for (const auto& Row : Data->Begins)
		{
			Count += Row.bUsed;
		}
		for (const auto& V : Data->Invocations)
		{
			Count += V.bUsed && V.bCancelPending;
		}
	}
	if (Out.size() < Count)
	{
		return ERuntimeStatus::CapacityExceeded;
	}
	std::size_t Position = 0;
	if (Data)
	{
		for (const auto& Row : Data->Begins)
		{
			if (Row.bUsed)
			{
				Out[Position++] = Row.Value;
			}
		}
		for (const auto& V : Data->Invocations)
		{
			if (V.bUsed && V.bCancelPending)
			{
				Out[Position++] = V.Cancel;
			}
		}
	}
	if (Count > 1)
	{
		std::sort(Out.begin(), Out.begin() + Count, [](const auto& A, const auto& B) { return A.Sequence < B.Sequence; });
	}
	OutCount = Count;
	return ERuntimeStatus::Ready;
}
} // namespace Nexus::AIRuntime
