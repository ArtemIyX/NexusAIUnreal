#include "ConditionVMBenchmark.h"

#include <algorithm>
#include <cstdio>

namespace Nexus::ConditionVM::Tests
{
void FConditionVMBenchmark::Report(const FConditionVMBenchmarkWorkload& Workload, const FConditionProgram& Program,
	const std::size_t Mode, FSamples& Samples, const FChecksum Checksum)
{
	const bool bIsPreparation = Mode == PrepareMode;
	const bool bIsInterpretation = Mode == VmMode || Mode == TracedMode;
	const char* const Name = bIsPreparation ? "prepare" : Modes[Mode];
	const std::size_t Calls = bIsPreparation ? PreparationsPerSample : EvaluationsPerSample;
	const std::size_t Capacity = Mode == TracedMode ? TraceCapacity : 0;
	const unsigned Steps = bIsInterpretation ? Workload.ExpectedSteps : 0;
	std::sort(Samples.begin(), Samples.end());
	std::printf("%s,%s,%zu,%zu,%u,%u,%zu,%zu,%.3f,%.3f,%llu\n", Workload.Name, Name, Samples.size(), Calls,
		static_cast<unsigned>(Program.GetInstructionCount()), Steps, Capacity, Program.GetPreparedStorageBytes(),
		Samples[SampleCount / 2], Samples[P95Index], static_cast<unsigned long long>(Checksum));
}
}
