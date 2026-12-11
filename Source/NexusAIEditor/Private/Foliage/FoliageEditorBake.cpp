#include "FoliageEditorBake.h"
#include "Foliage/Bake/FoliageBaker.h"
#include "Foliage/Bake/FoliageCook.h"
#include "FoliageEditorBakeOutput.h"
#include "FoliageEditorBakeRequest.h"
#include "FoliageEditorExtractor.h"
#include "FoliageEditorSampler.h"
#include "CoreGlobals.h"
#include "Engine/StaticMesh.h"
#include "Logging/LogMacros.h"
#include "Misc/Crc.h"
#include <cmath>

namespace Nexus::Foliage
{
bool FFoliageEditorBake::IsGeometryValid(
	const FFoliageEditorGeometry& Geometry, const FFoliageProfile& Profile) noexcept
{
	const FFoliageVector& Radius = Profile.RadiiMetres;
	constexpr double MinRadiusMetres = 0.0001;
	constexpr double MaxRadiusMetres = 10000.0;
	constexpr double MaxCentreCentimetres = 100000000.0;
	return !Geometry.Centre.ContainsNaN() && Geometry.Centre.GetAbsMax() <= MaxCentreCentimetres
		&& Radius.X >= MinRadiusMetres && Radius.X <= MaxRadiusMetres && Radius.Y >= MinRadiusMetres
		&& Radius.Y <= MaxRadiusMetres && Radius.Z >= MinRadiusMetres && Radius.Z <= MaxRadiusMetres
		&& std::abs(Profile.SplitHeightMetres) <= Radius.Z;
}

void FFoliageEditorBake::HashGeometrySettings(
	FFoliageEditorGeometry& Geometry, const FFoliageProfile& Profile, const bool bHasSplit) noexcept
{
	const double Settings[]{Geometry.Centre.X, Geometry.Centre.Y, Geometry.Centre.Z, Profile.RadiiMetres.X,
		Profile.RadiiMetres.Y, Profile.RadiiMetres.Z, Profile.SplitHeightMetres};
	FFoliageEditorExtractor::HashBytes(Geometry, Settings, sizeof(Settings));
	FFoliageEditorExtractor::HashBytes(Geometry, &Profile.SamplingVersion, sizeof(Profile.SamplingVersion));
	const std::uint8_t Split = bHasSplit ? 1 : 0;
	FFoliageEditorExtractor::HashBytes(Geometry, &Split, sizeof(Split));
}

EFoliageBuildStatus FFoliageEditorBake::Bake(const FFoliageEditorBakeRequest& R, FFoliageEditorBakeOutput& Output)
{
	if (!IsInGameThread() || R.Mesh == nullptr)
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	FFoliageEditorGeometry Geometry;
	Geometry.Centre = R.Mesh->GetBounds().Origin;

	TArray<FFoliageBakeSample> Fit;
	TArray<FFoliageBakeSample> Holdout;
	FFoliageProfile Profile = R.Authored;
	Profile.SamplingVersion = FFoliageEditorSampler::SamplingVersion;
	if (!IsGeometryValid(Geometry, Profile))
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	HashGeometrySettings(Geometry, Profile, R.bHasHeightSplit);
	const FMeshDescription* Mesh = R.Mesh->GetMeshDescription(0);
	if (Mesh != nullptr && !R.Opacity.IsEmpty())
	{
		const EFoliageBuildStatus Extracted = FFoliageEditorExtractor::Extract(*Mesh, R, Geometry);
		if (Extracted != EFoliageBuildStatus::Ready)
		{
			return Extracted;
		}
		FFoliageEditorSampler::Capture(Geometry, Profile, Fit, Holdout);
	}
	const FString Path = R.Mesh->GetPathName();
	Profile.SourceHash = (Geometry.Hash ^ static_cast<std::uint64_t>(FCrc::StrCrc32(*Path))) | 1ull;

	const FFoliageBakeInput Input{Profile, std::span(Fit.GetData(), static_cast<std::size_t>(Fit.Num())),
		std::span(Holdout.GetData(), static_cast<std::size_t>(Holdout.Num())), R.bHasHeightSplit, R.bHasAuthoredDefault,
		R.HoldoutTolerance};
	FFoliageEditorBakeOutput Pending;
	const EFoliageBuildStatus Fitted = FFoliageBaker::Fit(Input, Pending.Fit);
	if (Fitted != EFoliageBuildStatus::Ready)
	{
		return Fitted;
	}
	UE_LOG(LogTemp, Display,
		TEXT("NexusFoliage bake %s source=%016llx sampling=%u radii=(%.3f %.3f %.3f) "
			 "sigma=(%.5f %.5f) split=%.3f bias=%.5f mae=%.5f max=%.5f worst=%llu"),
		*Path, static_cast<unsigned long long>(Profile.SourceHash), Profile.SamplingVersion, Profile.RadiiMetres.X,
		Profile.RadiiMetres.Y, Profile.RadiiMetres.Z, Pending.Fit.Profile.SigmaLow, Pending.Fit.Profile.SigmaHigh,
		Profile.SplitHeightMetres, Pending.Fit.MeanBias, Pending.Fit.MeanAbsoluteError, Pending.Fit.MaxAbsoluteError,
		static_cast<unsigned long long>(Pending.Fit.WorstSample));
	if (Pending.Fit.bUsedAuthoredDefault)
	{
		UE_LOG(LogTemp, Warning, TEXT("NexusFoliage bake %s used authored foliage-class density"), *Path);
	}
	else if (!Pending.Fit.bMeetsTolerance)
	{
		return EFoliageBuildStatus::InvalidInput;
	}
	Pending.LocalCentreCentimetres = Geometry.Centre;
	FFoliageCookedData Data;
	if (!Data.Profiles.TryAssign(&Pending.Fit.Profile, &Pending.Fit.Profile + 1))
	{
		return EFoliageBuildStatus::Capacity;
	}
	const EFoliageBuildStatus Encoded = FFoliageCook::Encode(Data, {}, Pending.CookedProfile);
	if (Encoded == EFoliageBuildStatus::Ready)
	{
		Output = MoveTemp(Pending);
	}
	return Encoded;
}
}
