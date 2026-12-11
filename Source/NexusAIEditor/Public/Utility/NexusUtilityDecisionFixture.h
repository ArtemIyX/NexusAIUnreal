#pragma once

#include "CoreMinimal.h"
#include "Utility/NexusUtilityFixtureChoice.h"
#include "Utility/NexusUtilityFixtureCooldown.h"
#include "Utility/NexusUtilityFixtureTarget.h"
#include "NexusUtilityDecisionFixture.generated.h"

USTRUCT()
struct NEXUSAIEDITOR_API FNexusUtilityDecisionFixture
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 Id = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	FName Name;

	// Omit a fact to exercise the profile's default or the missing-input path.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	TArray<FNexusUtilityFixtureFact> Facts;

	// A true flag with an empty target list is a completed empty frame.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	bool bHasTargetFrame = false;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	TArray<FNexusUtilityFixtureTarget> Targets;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int64 Tick = 0;

	// This fixed seed uses the same weighted selection policy exercised in play.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	int64 Seed = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	FNexusUtilityFixtureChoice Current;

	// Use a positive original generation for a targeted incumbent, even if the frame has a newer subject.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	int32 CurrentTargetGeneration = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	int64 EnteredTick = 0;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	TArray<FNexusUtilityFixtureCooldown> Cooldowns;

	UPROPERTY(EditAnywhere, Category = "Fixture")
	FNexusUtilityFixtureChoice ExpectedWinner;

	// Positive qualified ranking prefix. Ties at its boundary fail.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	TArray<FNexusUtilityFixtureChoice> ExpectedOrder;

	// Same-rank qualified positive scores use (leader minus follower) divided by follower.
	UPROPERTY(EditAnywhere, Category = "Fixture")
	double MinimumRelativeMargin = 0.0;
};
