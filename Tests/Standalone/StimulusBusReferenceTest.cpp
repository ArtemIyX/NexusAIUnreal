#include "StimulusBus/Data/Enums/EStimulusFlag.h"
#include "StimulusBus/Data/Structs/StimulusBusConfig.h"
#include "StimulusBus/Data/Structs/StimulusCategory.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"
#include "StimulusBus/StimulusBus.h"
#include "StimulusBus/Consumer/StimulusConsumer.h"
#include "StimulusBus/Consumer/StimulusLease.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <deque>
#include <limits>
#include <random>
#include <tuple>
#include <utility>
#include <vector>

namespace Nexus::StimulusBus::Tests
{
class FStimulusReferenceRow
{
public:
	FStimulusInput Input;
	std::vector<std::byte> Bytes;
};

class FStimulusReferenceBatch
{
public:
	FStimulusFrameInfo Frame;
	std::vector<FStimulusEvent> Rows;
	std::vector<std::byte> Bytes;
};

class FStimulusBusReferenceTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EStimulusStatus;
	using FLogicalFrame = std::vector<FStimulusReferenceRow>;
	using FExpectedQueue = std::deque<FStimulusReferenceBatch>;

	static constexpr std::uint32_t Seed = 0x843E78;
	static constexpr FStimulusCount FrameRows = 64;
	static constexpr FStimulusCount MaxPayload = 16;
	static constexpr FStimulusFrameId HistoryFrames = 80;
	static constexpr FStimulusTime FrameDuration = 1'000;
	static constexpr FStimulusCategoryId First = 1;
	static constexpr FStimulusCategoryId Second = 2;
	static constexpr FStimulusCategoryId Third = 3;
	static constexpr FStimulusCategoryId Unknown = 9;
	static constexpr FStimulusFlags Directional = static_cast<FStimulusFlags>(EStimulusFlag::HasDirection);
	static constexpr std::array<FStimulusCategory, 3> Categories{{{Third, EStimulusKind::Social, 0, 0, -1},
		{First, EStimulusKind::Sound, Directional, 0, 2}, {Second, EStimulusKind::Light, 0, 0, 2}}};

	[[nodiscard]] static FLogicalFrame MakeFrame(FStimulusFrameId Frame, std::mt19937& Random);
	[[nodiscard]] static FStimulusReferenceBatch Model(
		const FLogicalFrame& Input, const FStimulusBusConfig& Config, FStimulusFrameId Frame);
	[[nodiscard]] static bool CompareNext(FStimulusConsumer& Consumer, FExpectedQueue& Expected);
	[[nodiscard]] static bool Chronological(const FStimulusReferenceRow* Left, const FStimulusReferenceRow* Right);
	[[nodiscard]] static bool Ranked(const FStimulusReferenceRow* Left, const FStimulusReferenceRow* Right);
	[[nodiscard]] static bool CheckReplay(FStimulusLaneId Lanes);
	[[nodiscard]] static bool CheckContracts();
	[[nodiscard]] static bool CheckCapacity();
	[[nodiscard]] static bool CheckAllFitBoundary();
	[[nodiscard]] static bool CheckRankedPrefixBoundary();
	[[nodiscard]] static bool EmitFrame(FStimulusBus& Bus, const FLogicalFrame& Rows, FStimulusLaneId Lanes);
};

bool FStimulusBusReferenceTest::Chronological(
	const FStimulusReferenceRow* const Left, const FStimulusReferenceRow* const Right)
{
	const FStimulusKey& L = Left->Input.Key;
	const FStimulusKey& R = Right->Input.Key;
	return std::tie(L.SimTimeUs, L.Source.Index, L.Source.Generation, L.Category, L.Sequence, L.Emitter)
		 < std::tie(R.SimTimeUs, R.Source.Index, R.Source.Generation, R.Category, R.Sequence, R.Emitter);
}

bool FStimulusBusReferenceTest::Ranked(
	const FStimulusReferenceRow* const Left, const FStimulusReferenceRow* const Right)
{
	const FStimulusInput& L = Left->Input;
	const FStimulusInput& R = Right->Input;
	if ((L.Key.Category == Third) != (R.Key.Category == Third))
	{
		return L.Key.Category != Third;
	}
	if (L.Key.Category != R.Key.Category)
	{
		return L.Key.Category < R.Key.Category;
	}
	if (L.Strength != R.Strength)
	{
		return L.Strength > R.Strength;
	}
	return Chronological(Left, Right);
}

FStimulusBusReferenceTest::FLogicalFrame FStimulusBusReferenceTest::MakeFrame(
	const FStimulusFrameId Frame, std::mt19937& Random)
{
	static constexpr std::array<FStimulusCategoryId, 4> Ids{First, Second, Third, Unknown};
	FLogicalFrame Rows;
	Rows.reserve(FrameRows);
	for (FStimulusSequence Sequence = 0; Sequence < FrameRows; ++Sequence)
	{
		FStimulusReferenceRow Row;
		FStimulusInput& Input = Row.Input;
		const FStimulusCategoryId Id = Ids[Random() % Ids.size()];
		Input.Key = {Random() % (Frame * FrameDuration + 1U),
			{static_cast<std::uint32_t>(Random() % 7U), static_cast<std::uint32_t>(Random() % 3U)}, Id, Sequence,
			static_cast<FStimulusEmitterId>(1U + Random() % 5U)};
		Input.Position = {static_cast<float>(Sequence), static_cast<float>(Random() % 17U), -1.0F};
		Input.Direction = {1.0F, 0.0F, 0.0F};
		Input.RoomId = static_cast<std::uint32_t>(Random() % 3U);
		Input.Strength = static_cast<float>(Random() % 7U);
		Input.Count = static_cast<FStimulusCount>(1U + Random() % 9U);
		Input.Kind = Id == Second ? EStimulusKind::Light : EStimulusKind::Sound;
		if (Id == Third)
		{
			Input.Kind = EStimulusKind::Social;
		}
		Input.Flags = Id == First ? Directional : 0;
		const FStimulusCount Size = static_cast<FStimulusCount>(Random() % MaxPayload);
		Row.Bytes.resize(Size);
		for (std::byte& Byte : Row.Bytes)
		{
			Byte = static_cast<std::byte>(Random() & 0xFFU);
		}
		Rows.push_back(std::move(Row));
	}
	std::shuffle(Rows.begin(), Rows.end(), Random);
	return Rows;
}

FStimulusReferenceBatch FStimulusBusReferenceTest::Model(
	const FLogicalFrame& Input, const FStimulusBusConfig& Config, const FStimulusFrameId Frame)
{
	FStimulusReferenceBatch Batch;
	Batch.Frame.Id = Frame;
	Batch.Frame.PublicationTimeUs = Frame * FrameDuration;
	FStimulusFrameStats& Stats = Batch.Frame.Stats;
	std::vector<const FStimulusReferenceRow*> Remaining;
	Remaining.reserve(Input.size());
	for (const FStimulusReferenceRow& Row : Input)
	{
		if (Row.Input.Key.Category == Unknown)
		{
			++Stats.UnknownCategories;
			continue;
		}
		++Stats.Candidates;
		Stats.RepresentedInputs += Row.Input.Count;
		Remaining.push_back(&Row);
	}
	std::stable_sort(Remaining.begin(), Remaining.end(), Ranked);

	std::vector<const FStimulusReferenceRow*> Kept;
	Kept.reserve(Remaining.size());
	std::size_t Bytes = 0;
	for (const FStimulusReferenceRow* Row : Remaining)
	{
		if (Kept.size() >= Config.OutputEvents)
		{
			++Stats.DroppedForEventCap;
		}
		else if (Bytes + Row->Bytes.size() > Config.OutputBytes)
		{
			++Stats.DroppedForByteCap;
		}
		else
		{
			Kept.push_back(Row);
			Bytes += Row->Bytes.size();
		}
	}

	std::stable_sort(Kept.begin(), Kept.end(), Chronological);
	Batch.Rows.reserve(Kept.size());
	Batch.Bytes.reserve(Bytes);
	for (const FStimulusReferenceRow* Row : Kept)
	{
		Batch.Rows.push_back({Row->Input, static_cast<FStimulusCount>(Batch.Bytes.size()),
			static_cast<FStimulusCount>(Row->Bytes.size())});
		Batch.Bytes.insert(Batch.Bytes.end(), Row->Bytes.begin(), Row->Bytes.end());
	}
	return Batch;
}

bool FStimulusBusReferenceTest::CompareNext(FStimulusConsumer& Consumer, FExpectedQueue& Expected)
{
	FStimulusLease Lease;
	if (Expected.empty() || Consumer.TryAcquireNext(Lease) != EStatus::Ok)
	{
		return false;
	}
	const FStimulusReferenceBatch& Batch = Expected.front();
	const FStimulusFrameInfo& Frame = *Lease.GetFrame();
	const bool bIsMatch =
		Frame.Id == Batch.Frame.Id && Frame.PublicationTimeUs == Batch.Frame.PublicationTimeUs
		&& Frame.DiscardedFrames == Batch.Frame.DiscardedFrames && Frame.RejectedFrames == Batch.Frame.RejectedFrames
		&& Frame.Stats == Batch.Frame.Stats
		&& std::equal(Batch.Rows.begin(), Batch.Rows.end(), Lease.GetEvents().begin(), Lease.GetEvents().end())
		&& std::equal(Batch.Bytes.begin(), Batch.Bytes.end(), Lease.GetPayload().begin(), Lease.GetPayload().end());
	if (!bIsMatch)
	{
		std::fprintf(stderr, "Model mismatch at frame %llu\n", static_cast<unsigned long long>(Batch.Frame.Id));
		return false;
	}
	Expected.pop_front();
	return true;
}

bool FStimulusBusReferenceTest::EmitFrame(FStimulusBus& Bus, const FLogicalFrame& Rows, const FStimulusLaneId Lanes)
{
	for (std::size_t Index = 0; Index < Rows.size(); ++Index)
	{
		const FStimulusReferenceRow& Row = Rows[Index];
		const FStimulusLaneId Lane =
			static_cast<FStimulusLaneId>((Index * 13U + Row.Input.Key.Sequence + Row.Input.Key.SimTimeUs) % Lanes);
		const EStatus Expected = Row.Input.Key.Category == Unknown ? EStatus::UnknownCategory : EStatus::Ok;
		if (Bus.TryEmit(Lane, Row.Input, Row.Bytes) != Expected)
		{
			std::fprintf(stderr, "Emit mismatch at lane %u row %zu\n", Lane, Index);
			return false;
		}
	}
	return true;
}

bool FStimulusBusReferenceTest::CheckReplay(const FStimulusLaneId Lanes)
{
	FStimulusBusConfig Config{Lanes, FrameRows, FrameRows * MaxPayload, FrameRows, 16, 48, 4};
	FStimulusBus Bus;
	if (Bus.Initialize(Config, Categories) != EStatus::Ok)
	{
		return false;
	}

	FStimulusConsumer Consumer = Bus.GetConsumer();
	FExpectedQueue Expected;
	std::mt19937 Random(Seed);
	std::mt19937 Placement(Seed ^ Lanes);
	for (FStimulusFrameId Frame = 0; Frame < HistoryFrames; ++Frame)
	{
		FLogicalFrame Input = MakeFrame(Frame, Random);
		const FStimulusReferenceBatch Want = Model(Input, Config, Frame);
		std::shuffle(Input.begin(), Input.end(), Placement);
		if (Bus.BeginFrame(Frame, Frame * FrameDuration) != EStatus::Ok || !EmitFrame(Bus, Input, Lanes)
			|| Bus.SealFrame() != EStatus::Ok)
		{
			std::fprintf(stderr, "Frame setup failed at frame %llu\n", static_cast<unsigned long long>(Frame));
			return false;
		}
		if (Expected.size() == Config.RingSlots)
		{
			if (Bus.TryPublish() != EStatus::RingFull || !CompareNext(Consumer, Expected))
			{
				return false;
			}
		}
		if (Bus.TryPublish() != EStatus::Ok)
		{
			return false;
		}
		Expected.push_back(Want);
	}
	while (!Expected.empty())
	{
		if (!CompareNext(Consumer, Expected))
		{
			return false;
		}
	}
	FStimulusLease Empty;
	return Consumer.TryAcquireNext(Empty) == EStatus::Empty;
}

bool FStimulusBusReferenceTest::CheckContracts()
{
	FStimulusBus Bus;
	constexpr FStimulusBusConfig Config{2, 1, 0, 2, 0, 0, 2};
	constexpr std::array<FStimulusCategory, 2> Duplicates{Categories[0], Categories[0]};
	FStimulusInput Event;
	Event.Key.Category = First;
	Event.Key.Emitter = 1;
	if (Bus.Initialize(Config, Categories) != EStatus::Ok
		|| Bus.Initialize(Config, Duplicates) != EStatus::InvalidConfig || Bus.BeginFrame(0, 0) != EStatus::Ok
		|| Bus.TryEmit(0, Event) != EStatus::Ok || Bus.TryEmit(1, Event) != EStatus::Ok
		|| Bus.SealFrame() != EStatus::DuplicateKey || Bus.TryPublish() != EStatus::WrongState
		|| Bus.DiscardFrame() != EStatus::Ok || Bus.BeginFrame(0, 1) != EStatus::InvalidInput)
	{
		return false;
	}

	FStimulusInput Bad = Event;
	Bad.Key.Category = Unknown;
	Bad.Strength = (std::numeric_limits<float>::quiet_NaN)();
	if (Bus.BeginFrame(1, 1) != EStatus::Ok || Bus.TryEmit(0, Event) != EStatus::Ok
		|| Bus.TryEmit(0, Event) != EStatus::LaneFull || Bus.TryEmit(1, Bad) != EStatus::InvalidInput
		|| Bus.SealFrame() != EStatus::InvalidInput || Bus.DiscardFrame() != EStatus::Ok
		|| Bus.BeginFrame(2, 0) != EStatus::InvalidInput || Bus.BeginFrame(2, 1) != EStatus::Ok
		|| Bus.SealFrame() != EStatus::Ok || Bus.TryPublish() != EStatus::Ok)
	{
		return false;
	}

	FStimulusLease Lease;
	FStimulusConsumer Consumer = Bus.GetConsumer();
	return Consumer.TryAcquireNext(Lease) == EStatus::Ok && Lease.GetFrame()->Id == 2
		&& Lease.GetFrame()->DiscardedFrames == 2 && Lease.GetFrame()->RejectedFrames == 2 && Lease.GetEvents().empty();
}

bool FStimulusBusReferenceTest::CheckCapacity()
{
	FStimulusBus Bus;
	constexpr FStimulusBusConfig Config{1, 4, 8, 4, 1, 2, 2};
	FStimulusInput Event;
	Event.Key.Category = First;
	Event.Key.Emitter = 1;
	constexpr std::array<std::byte, 3> TooLarge{std::byte{1}, std::byte{2}, std::byte{3}};
	constexpr std::array<std::byte, 2> Fits{std::byte{4}, std::byte{5}};
	if (Bus.Initialize(Config, Categories) != EStatus::Ok || Bus.BeginFrame(0, 0) != EStatus::Ok
		|| Bus.TryEmit(0, Event, TooLarge) != EStatus::Ok)
	{
		return false;
	}
	Event.Key.Sequence = 1;
	if (Bus.TryEmit(0, Event, Fits) != EStatus::Ok)
	{
		return false;
	}
	Event.Key.Sequence = 2;
	if (Bus.TryEmit(0, Event) != EStatus::Ok || Bus.SealFrame() != EStatus::Ok || Bus.TryPublish() != EStatus::Ok)
	{
		return false;
	}

	FStimulusLease Lease;
	FStimulusConsumer Consumer = Bus.GetConsumer();
	if (Consumer.TryAcquireNext(Lease) != EStatus::Ok || Lease.GetEvents().size() != 1)
	{
		return false;
	}
	const FStimulusEvent& Kept = Lease.GetEvents().front();
	const FStimulusFrameStats& Stats = Lease.GetFrame()->Stats;
	return Kept.Input.Key.Sequence == 1 && Kept.PayloadOffset == 0 && Kept.PayloadLength == Fits.size()
		&& Stats.DroppedForByteCap == 1 && Stats.DroppedForEventCap == 1
		&& std::equal(Fits.begin(), Fits.end(), Lease.GetPayload().begin(), Lease.GetPayload().end());
}

bool FStimulusBusReferenceTest::CheckAllFitBoundary()
{
	constexpr FStimulusLaneId Lanes = 2;
	constexpr FStimulusCount FullCap = 4;
	constexpr FStimulusBusConfig Config{Lanes, 1, FullCap, Lanes, Lanes, FullCap, 2};
	FStimulusBus Bus;
	if (Bus.Initialize(Config, Categories) != EStatus::Ok)
	{
		return false;
	}

	FLogicalFrame Rows(Lanes);
	Rows.front().Input.Key = {0, {1, 0}, First, 0, 1};
	Rows.front().Bytes = {std::byte{1}, std::byte{2}};
	Rows.back().Input.Key = {0, {0, 0}, Second, 0, 1};
	Rows.back().Input.Kind = EStimulusKind::Light;
	Rows.back().Bytes = {std::byte{3}, std::byte{4}};

	FStimulusConsumer Consumer = Bus.GetConsumer();
	FExpectedQueue Expected;
	constexpr FStimulusFrameId BoundaryFrames = 2;
	for (FStimulusFrameId Frame = 0; Frame < BoundaryFrames; ++Frame)
	{
		if (Frame != 0)
		{
			// The frame is one byte over budget although both lanes fit.
			Rows.back().Bytes.push_back(std::byte{5});
		}
		Expected.push_back(Model(Rows, Config, Frame));
		if (Bus.BeginFrame(Frame, Frame * FrameDuration) != EStatus::Ok || !EmitFrame(Bus, Rows, Lanes)
			|| Bus.SealFrame() != EStatus::Ok || Bus.TryPublish() != EStatus::Ok || !CompareNext(Consumer, Expected))
		{
			return false;
		}
	}
	return true;
}

bool FStimulusBusReferenceTest::CheckRankedPrefixBoundary()
{
	constexpr FStimulusLaneId Lanes = 2;
	constexpr FStimulusCount CandidateCount = 5;
	constexpr FStimulusCount RowLimit = 2;
	constexpr FStimulusCount ByteLimit = 3;
	constexpr FStimulusBusConfig Config{Lanes, CandidateCount, MaxPayload, CandidateCount, RowLimit, ByteLimit, 2};
	FStimulusBus Bus;
	if (Bus.Initialize(Config, Categories) != EStatus::Ok)
	{
		return false;
	}

	FLogicalFrame Rows(CandidateCount);
	for (FStimulusSequence Index = 0; Index < CandidateCount; ++Index)
	{
		FStimulusInput& Input = Rows[Index].Input;
		Input.Key = {CandidateCount - Index, {}, First, Index, 1};
		Input.Strength = static_cast<float>(CandidateCount - Index);
	}
	Rows[0].Bytes.resize(ByteLimit, std::byte{1});
	Rows[1].Bytes.resize(ByteLimit - 1, std::byte{2});
	Rows[2].Bytes.push_back(std::byte{3});
	Rows[3].Input.Strength = 0.0F;
	Rows[4].Input.Strength = -0.0F;

	FStimulusConsumer Consumer = Bus.GetConsumer();
	FExpectedQueue Expected;
	constexpr FStimulusFrameId BytePressureFrame = 1;
	constexpr FStimulusFrameId ExactPrefixFrame = 2;
	for (FStimulusFrameId Frame = BytePressureFrame; Frame <= ExactPrefixFrame; ++Frame)
	{
		if (Frame == ExactPrefixFrame)
		{
			Rows.front().Bytes.resize(1);
		}
		Expected.push_back(Model(Rows, Config, Frame));
		if (Bus.BeginFrame(Frame, Frame * FrameDuration) != EStatus::Ok || !EmitFrame(Bus, Rows, Lanes)
			|| Bus.SealFrame() != EStatus::Ok || Bus.TryPublish() != EStatus::Ok || !CompareNext(Consumer, Expected))
		{
			return false;
		}
	}
	return true;
}

bool FStimulusBusReferenceTest::Run()
{
	constexpr std::array<FStimulusLaneId, 4> LaneCounts{1, 2, 4, 8};
	for (const FStimulusLaneId Lanes : LaneCounts)
	{
		if (!CheckReplay(Lanes))
		{
			std::fprintf(stderr, "Reference replay failed seed=%u lanes=%u\n", Seed, Lanes);
			return false;
		}
	}
	if (!CheckContracts() || !CheckCapacity() || !CheckAllFitBoundary() || !CheckRankedPrefixBoundary())
	{
		std::fputs("Stimulus reference contract or capacity fixture failed\n", stderr);
		return false;
	}
	return true;
}
} // namespace Nexus::StimulusBus::Tests

int main()
{
	return Nexus::StimulusBus::Tests::FStimulusBusReferenceTest::Run() ? 0 : 1;
}
