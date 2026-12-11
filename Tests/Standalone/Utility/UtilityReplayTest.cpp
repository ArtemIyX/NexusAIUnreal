#include "UtilityWorkloadAgent.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "Utility/Data/Structs/UtilityScheduledInput.h"
#include "Utility/Prepared/UtilityEvaluationSchedule.h"
#include "Utility/Prepared/UtilityPreparedProfile.h"
#include "Utility/UtilityEvaluator.h"

#include <bit>
#include <cstdio>
#include <limits>
#include <vector>

namespace Nexus::Utility::Tests
{
class FUtilityReplay
{
public:
	void Add(std::uint64_t Value)
	{
		for (std::size_t Index = 0; Index < sizeof(Value); ++Index)
		{
			Bytes.push_back(static_cast<std::uint8_t>(Value & 0xFF));
			Value >>= std::numeric_limits<std::uint8_t>::digits;
		}
	}

	void AddResult(const FUtilityResult& Result)
	{
		Add(static_cast<std::uint64_t>(Result.Status));
		Add(Result.Selection.has_value());
		if (Result.Selection)
		{
			AddKey(Result.Selection->Key);
			Add(Result.Selection->Rank);
			Add(static_cast<std::uint64_t>(Result.Selection->Reason));
			Add(std::bit_cast<std::uint64_t>(Result.Selection->AdjustedScore));
		}
		Add(Result.Failure.has_value());
		if (Result.Failure)
		{
			Add(static_cast<std::uint64_t>(Result.Failure->Reason));
			AddIndex(Result.Failure->Index);
			AddIndex(Result.Failure->ConsiderationIndex);
			AddIndex(Result.Failure->CurveSampleIndex);
		}
	}

	void AddDiagnostics(std::span<const FUtilityCandidateDiagnostic> Diagnostics)
	{
		for (const FUtilityCandidateDiagnostic& Diagnostic : Diagnostics)
		{
			AddKey(Diagnostic.Key);
			Add(static_cast<std::uint64_t>(Diagnostic.Disposition));
			Add(Diagnostic.Scores.has_value());
			if (Diagnostic.Scores)
			{
				Add(std::bit_cast<std::uint64_t>(Diagnostic.Scores->Base));
				Add(std::bit_cast<std::uint64_t>(Diagnostic.Scores->Adjusted));
			}
		}
	}

	void Append(const FUtilityReplay& Replay)
	{
		Bytes.insert(Bytes.end(), Replay.Bytes.begin(), Replay.Bytes.end());
	}

	[[nodiscard]] bool Save(const char* Path) const;
	[[nodiscard]] bool operator==(const FUtilityReplay&) const = default;

private:
	void AddKey(const FUtilityCandidateKey& Key)
	{
		Add(Key.OptionId);
		Add(Key.SubjectId);
	}

	void AddIndex(const std::optional<FUtilityIndex>& Index)
	{
		Add(Index.has_value());
		if (Index)
		{
			Add(*Index);
		}
	}

	std::vector<std::uint8_t> Bytes;
};

bool FUtilityReplay::Save(const char* Path) const
{
	std::FILE* File = nullptr;
#if defined(_MSC_VER)
	if (fopen_s(&File, Path, "wb") != 0)
	{
		return false;
	}
#else
	File = std::fopen(Path, "wb");
	if (!File)
	{
		return false;
	}
#endif
	const bool bWroteBytes = std::fwrite(Bytes.data(), 1, Bytes.size(), File) == Bytes.size();
	return std::fclose(File) == 0 && bWroteBytes;
}

class FUtilityReplayTest
{
public:
	[[nodiscard]] static bool Run(FUtilityReplay& Replay);

private:
	static constexpr FUtilityIndex AgentCount = 7;

	[[nodiscard]] static bool CheckReplay(FUtilityReplay& Replay, bool bUseCurve);
	[[nodiscard]] static bool CheckScheduling(FUtilityReplay& Replay, const FUtilityPreparedProfile& Profile,
		const std::array<FUtilityPreparedInput, AgentCount>& Inputs);
	[[nodiscard]] static bool CheckAllocationFree(const FUtilityPreparedProfile& Profile,
		const FUtilityWorkloadProfile& Workload, std::array<FUtilityWorkloadAgent, AgentCount>& Agents);
	[[nodiscard]] static bool CheckInvalidInputs(FUtilityReplay& Replay, const FUtilityPreparedProfile& Profile,
		const std::array<FUtilityPreparedInput, AgentCount>& Inputs);
};

bool FUtilityReplayTest::Run(FUtilityReplay& Replay)
{
	// Replay format 1 encodes only field values, never object layout or addresses.
	Replay.Add(1);
	return Nexus::Attention::Tests::FAttentionAllocationProbe::Calibrate()
		&& CheckReplay(Replay, false) && CheckReplay(Replay, true);
}

bool FUtilityReplayTest::CheckReplay(FUtilityReplay& Replay, bool bUseCurve)
{
	const FUtilityWorkloadProfile Workload(bUseCurve);
	std::array<FUtilityWorkloadAgent, AgentCount> Agents;
	std::array<FUtilityPreparedInput, AgentCount> Inputs;
	for (FUtilityIndex Index = 0; Index < AgentCount; ++Index)
	{
		Agents[Index].Initialize(Workload, Index, true);
		Inputs[Index] = Agents[Index].Prepared(true);
	}

	FUtilityPreparedProfile Profile;
	if (Profile.Prepare(Agents.front().Direct(Workload, false)))
	{
		return false;
	}
	std::array<FUtilityResult, AgentCount> BatchResults;
	if (!Profile.EvaluateBatch(Inputs, BatchResults))
	{
		return false;
	}

	for (FUtilityIndex Index = 0; Index < AgentCount; ++Index)
	{
		FUtilityWorkloadAgent& Agent = Agents[Index];
		FUtilityReplay Batch;
		Batch.AddResult(BatchResults[Index]);
		Batch.AddDiagnostics(Agent.ReadDiagnostics());

		FUtilityReplay Direct;
		Direct.AddResult(FUtilityEvaluator::Evaluate(Agent.Direct(Workload, true)));
		Direct.AddDiagnostics(Agent.ReadDiagnostics());

		FUtilityReplay Scalar;
		Scalar.AddResult(Profile.Evaluate(Inputs[Index]));
		Scalar.AddDiagnostics(Agent.ReadDiagnostics());
		if (Batch != Direct || Scalar != Direct)
		{
			std::fprintf(stderr, "Replay parity failed for agent %zu, curves %d\n", Index, bUseCurve);
			return false;
		}
		Replay.Append(Direct);
		Replay.Append(Scalar);
		Replay.Append(Batch);
	}

	if (!BatchResults.front().Selection || BatchResults.front().Selection->Key != FUtilityCandidateKey{1, 0}
		|| BatchResults.front().Selection->AdjustedScore != 5.0 / 7.0)
	{
		std::fprintf(stderr, "Inclusive 5/7 boundary did not select the top bucket\n");
		return false;
	}
	return CheckScheduling(Replay, Profile, Inputs) && CheckInvalidInputs(Replay, Profile, Inputs)
		&& CheckAllocationFree(Profile, Workload, Agents);
}

bool FUtilityReplayTest::CheckScheduling(FUtilityReplay& Replay, const FUtilityPreparedProfile& Profile,
	const std::array<FUtilityPreparedInput, AgentCount>& Inputs)
{
	constexpr FUtilityTick StartTick = 10;
	constexpr FUtilityTick Interval = 8;
	FUtilityEvaluationSchedule Schedule(StartTick, Interval, 5);
	FUtilityEvaluationSchedule ScalarSchedule = Schedule;
	constexpr std::array<FUtilityEvaluationTiming, 7> Timings{{
		{10, true, false}, {11, true, true}, {11, true, false}, {12, false, false},
		{12, true, false}, {9, true, false}, {17, true, false}
	}};
	constexpr std::array<bool, Timings.size()> ExpectedDue{false, true, false, true, false, true, true};
	for (FUtilityIndex Index = 0; Index < Timings.size(); ++Index)
	{
		const std::array<FUtilityScheduledInput, 2> Packet{{
			{Inputs[0], Timings[Index], &Schedule},
			{Inputs[1], Timings[Index], nullptr}
		}};
		std::array<std::optional<FUtilityResult>, Packet.size()> Results;
		const std::optional<FUtilityResult> Scalar = Profile.EvaluateIfDue(Inputs[0], ScalarSchedule, Timings[Index]);
		if (!Profile.EvaluateBatchIfDue(Packet, Results) || Scalar.has_value() != ExpectedDue[Index]
			|| Results[0].has_value() != ExpectedDue[Index] || !Results[1])
		{
			std::fprintf(stderr, "Schedule replay failed at step %zu\n", Index);
			return false;
		}
		Replay.Add(Results[0].has_value());
		if (Results[0])
		{
			FUtilityReplay ScalarRecord;
			FUtilityReplay BatchRecord;
			ScalarRecord.AddResult(*Scalar);
			BatchRecord.AddResult(*Results[0]);
			if (ScalarRecord != BatchRecord)
			{
				return false;
			}
			Replay.Append(BatchRecord);
		}
		Replay.AddResult(*Results[1]);
	}

	constexpr FUtilityTick LatestTick = std::numeric_limits<FUtilityTick>::max();
	FUtilityEvaluationSchedule Saturating(LatestTick - 1, Interval, Interval - 1);
	return !Saturating.IsDue({LatestTick - 1, true, false})
		&& Profile.EvaluateIfDue(Inputs[0], Saturating, {LatestTick, true, false}).has_value()
		&& !Saturating.IsDue({LatestTick, true, false});
}

bool FUtilityReplayTest::CheckInvalidInputs(FUtilityReplay& Replay, const FUtilityPreparedProfile& Profile,
	const std::array<FUtilityPreparedInput, AgentCount>& Inputs)
{
	std::array<FUtilityPreparedInput, 2> Packet{Inputs[0], Inputs[1]};
	std::array<FUtilityResult, Packet.size()> Results{};
	Packet[0].Values = {};
	FUtilityReplay OriginalDiagnostics;
	OriginalDiagnostics.AddDiagnostics(Inputs[0].Diagnostics);
	if (Profile.EvaluateBatch(Packet, std::span{Results}.first(1))
		|| Results[0].Status != EUtilityResultStatus::NoChoice || !Profile.EvaluateBatch(Packet, Results)
		|| !Results[0].Failure || Results[0].Failure->Reason != EUtilityValidationReason::PreparedValueCount
		|| Results[1].Status != EUtilityResultStatus::Selected)
	{
		return false;
	}
	FUtilityReplay FinalDiagnostics;
	FinalDiagnostics.AddDiagnostics(Inputs[0].Diagnostics);
	Replay.AddResult(Results[0]);
	Replay.AddResult(Results[1]);
	return OriginalDiagnostics == FinalDiagnostics;
}

bool FUtilityReplayTest::CheckAllocationFree(const FUtilityPreparedProfile& Profile,
	const FUtilityWorkloadProfile& Workload, std::array<FUtilityWorkloadAgent, AgentCount>& Agents)
{
	using FAllocationProbe = Nexus::Attention::Tests::FAttentionAllocationProbe;
	for (const bool bUseDiagnostics : {false, true})
	{
		std::array<FUtilityPreparedInput, AgentCount> Inputs;
		std::array<FUtilityScheduledInput, AgentCount> Scheduled;
		std::array<FUtilityResult, AgentCount> Results;
		std::array<std::optional<FUtilityResult>, AgentCount> ScheduledResults;
		for (FUtilityIndex Index = 0; Index < AgentCount; ++Index)
		{
			Inputs[Index] = Agents[Index].Prepared(bUseDiagnostics);
			Scheduled[Index].Input = Inputs[Index];
		}

		constexpr FUtilityIndex Repetitions = 32;
		const std::size_t Before = FAllocationProbe::GetCount();
		const std::size_t BeforeFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		for (FUtilityIndex Repeat = 0; Repeat < Repetitions; ++Repeat)
		{
			for (FUtilityIndex Index = 0; Index < AgentCount; ++Index)
			{
				if (!FUtilityEvaluator::Evaluate(Agents[Index].Direct(Workload, bUseDiagnostics)).Selection
					|| !Profile.Evaluate(Inputs[Index]).Selection)
				{
					return false;
				}
			}
			if (!Profile.EvaluateBatch(Inputs, Results) || !Profile.EvaluateBatchIfDue(Scheduled, ScheduledResults))
			{
				return false;
			}
		}
		if (FAllocationProbe::GetCount() != Before
			|| RuntimeSupport::FFallibleAllocation::AllocationAttempts() != BeforeFallible)
		{
			std::fprintf(stderr, "Steady-state evaluation allocated\n");
			return false;
		}
	}
	return true;
}
}

int main(int ArgumentCount, char* Arguments[])
{
	Nexus::Utility::Tests::FUtilityReplay Replay;
	if (!Nexus::Utility::Tests::FUtilityReplayTest::Run(Replay) || (ArgumentCount == 2 && !Replay.Save(Arguments[1])))
	{
		std::fprintf(stderr, "Utility replay failed\n");
		return 1;
	}
	std::puts("Utility deterministic replay and warmed allocation checks passed");
	return 0;
}
