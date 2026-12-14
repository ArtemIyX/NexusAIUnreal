#pragma once

#include "CoreMinimal.h"
#include "Utility/Authoring/NexusUtilityConsideration.h"
#include "Utility/Authoring/NexusUtilityGateClause.h"
#include "Utility/Authoring/NexusUtilityGateMode.h"
#include "Utility/Authoring/NexusUtilityTargetBinding.h"
#include "NexusUtilityOption.generated.h"

USTRUCT()
struct NEXUSAI_API FNexusUtilityOption
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 Id = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	FName Name;

	UPROPERTY(EditAnywhere, Category = "Utility")
	FText Intent;

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 BucketId = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 HfsmStateId = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float Weight = 1.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float MinWeight = 0.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float MaxWeight = 1.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	bool bIsWeightLocked = false;

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 MinimumTicks = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 CooldownTicks = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float Inertia = 0.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilityTargetBinding Target = ENexusUtilityTargetBinding::None;

	// Zero disables the personality binding. Bound facts must be personality fractions.
	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 PersonalityFactId = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float MinPersonalityMultiplier = 1.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float MaxPersonalityMultiplier = 1.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilityGateMode EnterGate = ENexusUtilityGateMode::Always;

	UPROPERTY(EditAnywhere, Category = "Utility", meta = (EditCondition = "EnterGate != ENexusUtilityGateMode::Always"))
	TArray<FNexusUtilityGateClause> GateClauses;

	UPROPERTY(EditAnywhere, Category = "Utility")
	TArray<FNexusUtilityConsideration> Considerations;
};
