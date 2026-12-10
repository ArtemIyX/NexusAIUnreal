#include "HearingBenchmarkHistory.h"
#include "HearingBenchmarkVariant.h"
#include "HearingFixtureCategories.h"

#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Hearing.h"

#include <array>
#include <cstdio>

namespace Nexus::Hearing::Tests
{
class FHearingBenchmark
{
public:
	[[nodiscard]] static bool Run();

private:
	static constexpr double FineCellM = 4.0;
	static constexpr double MiddleCellM = 20.0;
	static constexpr double CoarseCellM = 100.0;
	using FVariants = std::array<FHearingBenchmarkVariant, 3>;
	[[nodiscard]] static bool RunCase(std::string_view Scene, double CellSizeM);
	[[nodiscard]] static bool PrepareVariants(FHearingBenchmarkHistory& History, double CellSizeM, FVariants& Variants);
	[[nodiscard]] static bool RunSamples(FHearingBenchmarkHistory& History, const FHearing& Hearing,
		FVariants& Variants, FHearingBenchmarkVariant* Fine);
};

bool FHearingBenchmark::PrepareVariants(FHearingBenchmarkHistory& History, const double CellSizeM, FVariants& Variants)
{
	const FHearingTerrainConfig Config = History.MakeTerrainConfig(CellSizeM);
	const std::vector<FHearingTerrainProfile> Profiles = History.MakeProfiles(Config);
	for (std::size_t Index = 0; Index < FHearingBenchmarkVariant::Samples; ++Index)
	{
		for (std::size_t Order = 0; Order < Variants.size(); ++Order)
		{
			FHearingBenchmarkVariant& Variant = Variants[(Index + Order) % Variants.size()];
			if (!Variant.Prepare(Config, Profiles, History.GetListeners(), Index))
			{
				return false;
			}
		}
	}
	return true;
}

bool FHearingBenchmark::RunSamples(FHearingBenchmarkHistory& History, const FHearing& Hearing, FVariants& Variants,
	FHearingBenchmarkVariant* const Fine)
{
	for (FHearingCount Index = 0; Index < FHearingBenchmarkVariant::Samples; ++Index)
	{
		History.FillSounds(Index);
		for (std::size_t Order = 0; Order < Variants.size(); ++Order)
		{
			FHearingBenchmarkVariant& Variant = Variants[(Index + Order) % Variants.size()];
			if (!Variant.Sample(Hearing, History.GetSounds(), Index))
			{
				return false;
			}
		}
		if (!Variants[1].Equals(Variants[0]) || !Variants[2].Equals(Variants[0]))
		{
			return false;
		}
		if (Fine != nullptr && !Fine->Sample(Hearing, History.GetSounds(), Index))
		{
			return false;
		}
		if (Fine != nullptr)
		{
			for (FHearingBenchmarkVariant& Variant : Variants)
			{
				Variant.CompareResolution(*Fine);
			}
		}
	}
	return true;
}

bool FHearingBenchmark::RunCase(const std::string_view Scene, const double CellSizeM)
{
	FHearingBenchmarkHistory History(Scene);
	FHearing Hearing;
	FHearingConfig Config;
	Config.TerrainPolicy = EHearingTerrainPolicy::FallbackToDistance;
	FVariants Variants{FHearingBenchmarkVariant(FHearingBenchmarkVariant::Scalar),
		FHearingBenchmarkVariant(FHearingBenchmarkVariant::Cached),
		FHearingBenchmarkVariant(FHearingBenchmarkVariant::Certified)};
	if (Hearing.Initialize(Config, FHearingFixtureCategories::Mixed) != EHearingStatus::Ok
		|| !PrepareVariants(History, CellSizeM, Variants))
	{
		return false;
	}
	FHearingBenchmarkVariant Fine(FHearingBenchmarkVariant::Scalar);
	const bool bNeedsFine = Scene == FHearingBenchmarkHistory::Ridges && CellSizeM != FineCellM;
	if (bNeedsFine)
	{
		const FHearingTerrainConfig FineConfig = History.MakeTerrainConfig(FineCellM);
		const std::vector<FHearingTerrainProfile> FineProfiles = History.MakeProfiles(FineConfig);
		if (!Fine.Prepare(FineConfig, FineProfiles, History.GetListeners(), 0))
		{
			return false;
		}
	}
	if (!RunSamples(History, Hearing, Variants, bNeedsFine ? &Fine : nullptr))
	{
		return false;
	}
	for (const FHearingBenchmarkVariant& Variant : Variants)
	{
		Variant.Report(Scene, CellSizeM);
	}
	return true;
}

bool FHearingBenchmark::Run()
{
	constexpr std::array<double, 3> Sizes{FineCellM, MiddleCellM, CoarseCellM};
	constexpr std::array<std::string_view, 3> Scenes{
		FHearingBenchmarkHistory::Plains, FHearingBenchmarkHistory::Ridges, FHearingBenchmarkHistory::Crowd};
	std::puts(
		"scene,cell_m,variant,stage,samples,mean_us,p50_us,p95_us,p99_us,max_us,listeners,sounds,eligible,evaluated,"
		"pair_budget_rejected,deferred,dropped,budget_rejected_frames,range_checks,buckets_checked,buckets_culled,"
		"category_lookups,dispatch_terrain_lookups,certified,blocked,missing,fallback,invalid,produced,range_rejected,"
		"stored_profiles,terrain_bytes,snapshot_bytes,work_bytes,output_bytes,lookup_checksum,checksum,"
		"threshold_disagreements_vs_4m,occlusion_disagreements_vs_4m,max_abs_error_db_vs_4m");
	for (const std::string_view Scene : Scenes)
	{
		for (const double Size : Sizes)
		{
			if (Scene == FHearingBenchmarkHistory::Crowd && Size != MiddleCellM)
			{
				continue;
			}
			if (!RunCase(Scene, Size))
			{
				std::fprintf(stderr, "Hearing benchmark failed %.*s (%.0f m cells)\n", static_cast<int>(Scene.size()),
					Scene.data(), Size);
				return false;
			}
		}
	}
	return true;
}
} // namespace Nexus::Hearing::Tests

int main()
{
	return Nexus::Hearing::Tests::FHearingBenchmark::Run() ? 0 : 1;
}
