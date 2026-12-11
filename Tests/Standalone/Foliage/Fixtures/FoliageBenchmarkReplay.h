#pragma once

#include "Foliage/Data/Structs/TransmittancePoll.h"
#include "Foliage/Data/Structs/TransmittanceResult.h"
#include "Vision/Data/Structs/VisionTransition.h"
#include "Vision/Vision.h"
#include <bit>
#include <ostream>

namespace Nexus::Foliage::Tests
{
class FFoliageBenchmarkReplay
{
public:
	explicit FFoliageBenchmarkReplay(std::ostream& Output) noexcept
		: Output(Output)
	{
	}

	void WriteResult(const FTransmittanceResult& Result)
	{
		Write(Result.Sequence, Result.Revision, Result.Status, std::bit_cast<std::uint64_t>(Result.Transmittance),
			std::bit_cast<std::uint64_t>(Result.OpticalDepth), Result.Work.Cells, Result.Work.Intersections,
			Result.Work.FieldSamples);
	}

	void WriteVision(const Vision::FVision& Runtime, const Vision::EVisionStatus Status)
	{
		Write(Status, Runtime.GetObservations().size(), Runtime.GetTransitions().size());
		for (const Vision::FVisionObservation& Observation : Runtime.GetObservations())
		{
			WriteObservation(Observation);
		}
		for (const Vision::FVisionTransition& Transition : Runtime.GetTransitions())
		{
			WriteObservation(Transition.Observation);
			Write(Transition.Previous, Transition.ChangedUs);
		}
	}

	void WritePoll(const FFoliageSequence Ticket, const FTransmittancePoll& Result)
	{
		Write(Ticket, Result.Status, Result.Count);
	}

private:
	template <class... T> void Write(const T... Values)
	{
		const std::uint64_t Fields[]{static_cast<std::uint64_t>(Values)...};
		Output.write(reinterpret_cast<const char*>(Fields), sizeof(Fields));
	}

	void WriteObservation(const Vision::FVisionObservation& Observation)
	{
		Write(Observation.Id, Observation.Audience, Observation.Stage, Observation.LastVisibleUs,
			Observation.bHasFreshVisibility);
	}

	std::ostream& Output;
};
}
