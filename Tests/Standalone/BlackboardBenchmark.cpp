#include "BlackboardBenchmark.h"

#include <algorithm>
#include <cstdio>

namespace Nexus::Blackboard::Tests
{
bool FBlackboardBenchmark::Run()
{
	const FSchema Schema = MakeSchema();
	const FBlackboardLayoutDefinition Definition{EBlackboardKind::Agent, Schema};
	if (!Prepare(Definition))
	{
		return false;
	}
	std::puts("workload,boards,samples,operations_per_sample,stride_bytes,default_bytes,metadata_logical_bytes,"
			  "median_ns,p95_ns,checksum");
	if (!MeasurePreparation(Definition) || !MeasureLookup())
	{
		return false;
	}
	for (const std::size_t Count : BoardCounts)
	{
		if (!SetUpBoards(Count) || !MeasureInitialization() || !MeasureAccess(false) || !MeasureAccess(true))
		{
			std::fprintf(stderr, "Blackboard workload failed for %zu boards\n", Count);
			return false;
		}
	}
	return true;
}

FBlackboardBenchmark::FSchema FBlackboardBenchmark::MakeSchema()
{
	FSchema Schema{};
	for (std::size_t Index = 0; Index < IntegerKeys; ++Index)
	{
		Schema[Index] = {Names[Index], EBlackboardValueType::Int32, static_cast<std::int32_t>(Index), Producer};
	}
	for (std::size_t Index = IntegerKeys; Index < IntegerKeys + FloatKeys; ++Index)
	{
		Schema[Index] = {Names[Index], EBlackboardValueType::Float32, 1.0F, Producer};
	}
	for (std::size_t Index = IntegerKeys + FloatKeys; Index < Schema.size(); ++Index)
	{
		Schema[Index] = {Names[Index], EBlackboardValueType::Bool, true, Producer};
	}
	return Schema;
}

bool FBlackboardBenchmark::Prepare(const FBlackboardLayoutDefinition& Definition)
{
	if (Layout.Prepare(Definition).Error != EBlackboardLayoutError::None
		|| Layout.Resolve(ScoredKey, Key) != EBlackboardAccessError::None)
	{
		return false;
	}
	const FBlackboardKeyMetadata* const Metadata = Layout.FindKey(ScoredKey);
	const std::size_t Stride = Layout.GetStride();
	if (Metadata == nullptr || Metadata->Type != EBlackboardValueType::Int32 || Metadata->Writer != Producer
		|| Metadata->Size != sizeof(std::int32_t) || Metadata->Offset > Stride
		|| sizeof(std::int32_t) > Stride - Metadata->Offset)
	{
		return false;
	}
	Offset = Metadata->Offset;
	LogicalMetadataBytes = sizeof(Layout);
	for (const FBlackboardKeyMetadata& Item : Layout.GetKeys())
	{
		LogicalMetadataBytes += sizeof(Item) + sizeof(FBlackboardKeyId) + Item.Name.size() + 1;
	}
	return true;
}

bool FBlackboardBenchmark::MeasurePreparation(const FBlackboardLayoutDefinition& Definition) const
{
	FSamples Samples{};
	FChecksum Checksum = 0;
	for (double& Sample : Samples)
	{
		std::array<FBlackboardLayout, PreparationsPerSample> Prepared;
		const FClock::time_point Start = FClock::now();
		for (FBlackboardLayout& Candidate : Prepared)
		{
			if (Candidate.Prepare(Definition).Error != EBlackboardLayoutError::None)
			{
				return false;
			}
		}
		Sample = ElapsedPerOperation(Start, PreparationsPerSample);
		Checksum = 0;
		for (const FBlackboardLayout& Candidate : Prepared)
		{
			Checksum += Candidate.GetHash();
			if (Candidate.GetHash() != Layout.GetHash()
				|| !std::ranges::equal(Candidate.GetDefaultBytes(), Layout.GetDefaultBytes()))
			{
				return false;
			}
		}
	}
	Report("prepare", PreparationsPerSample, Samples, Checksum);
	return true;
}

bool FBlackboardBenchmark::MeasureLookup() const
{
	std::vector<std::byte> ProbeBytes(Layout.GetStride());
	FBlackboardBoard Probe;
	if (Probe.Initialize(Layout, ProbeBytes) != EBlackboardAccessError::None)
	{
		return false;
	}
	const FBlackboardView Reader = Probe.GetView();
	constexpr std::size_t LookupRounds = TargetVisits / IntegerKeys;
	FSamples Samples{};
	FChecksum Checksum = 0;
	std::array<TBlackboardKey<std::int32_t>, IntegerKeys> Keys{};
	for (double& Sample : Samples)
	{
		const FClock::time_point Start = FClock::now();
		for (std::size_t Round = 0; Round < LookupRounds; ++Round)
		{
			for (std::size_t Index = 0; Index < IntegerKeys; ++Index)
			{
				if (Layout.Resolve(Names[Index], Keys[Index]) != EBlackboardAccessError::None)
				{
					return false;
				}
			}
		}
		Sample = ElapsedPerOperation(Start, LookupRounds * IntegerKeys);
		Checksum = 0;
		for (std::size_t Index = 0; Index < IntegerKeys; ++Index)
		{
			std::int32_t Value = 0;
			if (Reader.Read(Keys[Index], Value) != EBlackboardAccessError::None
				|| Value != static_cast<std::int32_t>(Index))
			{
				return false;
			}
			Checksum += static_cast<FChecksum>(Value);
		}
	}
	Report("resolve_name", LookupRounds * IntegerKeys, Samples, Checksum);
	return true;
}

double FBlackboardBenchmark::ElapsedPerOperation(const FClock::time_point Start, const std::size_t Operations)
{
	return std::chrono::duration<double, std::nano>(FClock::now() - Start).count() / static_cast<double>(Operations);
}

void FBlackboardBenchmark::Report(
	const char* const Workload, const std::size_t Operations, FSamples& Samples, const FChecksum Checksum) const
{
	std::sort(Samples.begin(), Samples.end());
	std::printf("%s,%zu,%zu,%zu,%u,%zu,%zu,%.3f,%.3f,%llu\n", Workload, Slots.size(), Samples.size(), Operations,
		static_cast<unsigned>(Layout.GetStride()), Layout.GetDefaultBytes().size(), LogicalMetadataBytes,
		Samples[SampleCount / 2], Samples[P95Index], static_cast<unsigned long long>(Checksum));
}
}

int main()
{
	Nexus::Blackboard::Tests::FBlackboardBenchmark Benchmark;
	if (!Benchmark.Run())
	{
		std::fputs("Blackboard benchmark failed validation\n", stderr);
		return 1;
	}
	return 0;
}
