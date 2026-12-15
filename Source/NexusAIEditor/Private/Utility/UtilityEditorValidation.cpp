#include "Utility/UtilityEditorPresentation.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/Profile/UtilityProfileLimits.h"

namespace Nexus::Utility
{
namespace
{
using EItem = EUtilityEditorItemKind;

template <typename ItemType>
int32 FindUniqueId(const TArray<ItemType>& Items, uint32 Id)
{
	if (Id == 0 || Id > MAX_int32)
	{
		return INDEX_NONE;
	}
	int32 Match = INDEX_NONE;
	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		if (Items[Index].Id == static_cast<int32>(Id))
		{
			if (Match != INDEX_NONE)
			{
				return INDEX_NONE;
			}
			Match = Index;
		}
	}
	return Match;
}

FUtilityEditorDiagnostic SelectionDiagnostic(const UNexusUtilityProfile& Asset)
{
	if (Asset.ProfileId <= 0)
	{
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidProfileId", "Enter a positive profile ID."),
			EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, ProfileId)};
	}
	if (Asset.FallbackOptionId <= 0)
	{
		return {NSLOCTEXT("NexusUtilityValidation", "MissingFallback", "Choose a fallback option."),
			EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, FallbackOptionId)};
	}
	if (Asset.Selection != ENexusUtilitySelectionMode::Best && Asset.Selection != ENexusUtilitySelectionMode::WeightedTopN)
	{
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidSelectionMode", "Choose a valid selection mode."),
			EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Selection)};
	}
	if (Asset.Selection == ENexusUtilitySelectionMode::WeightedTopN
		&& (Asset.TopCount < 2 || Asset.TopCount > FUtilityProfileLimits::MaxOptions))
	{
		return {FText::Format(NSLOCTEXT("NexusUtilityValidation", "InvalidTopCount", "Set Top Count between 2 and {0}."),
			FText::AsNumber(static_cast<int32>(FUtilityProfileLimits::MaxOptions))),
			EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, TopCount)};
	}
	if (!(Asset.SwitchMargin >= 0.0F && Asset.SwitchMargin <= 1.0F))
	{
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidSwitchMargin", "Set Switch Margin between 0 and 1."),
			EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, SwitchMargin)};
	}
	if (Asset.Selection == ENexusUtilitySelectionMode::WeightedTopN
		&& !(Asset.TopWindow >= 0.0F && Asset.TopWindow <= 1.0F))
	{
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidTopWindow", "Set Top Window between 0 and 1."),
			EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, TopWindow)};
	}
	return {NSLOCTEXT("NexusUtilityValidation", "InvalidSelection", "Review the profile's selection settings."),
		EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Selection)};
}

FUtilityEditorDiagnostic OptionDiagnostic(const UNexusUtilityProfile& Asset, uint32 Id)
{
	const int32 Index = Id != 0 ? FindUniqueId(Asset.Options, Id) : Asset.Options.IndexOfByPredicate([](const FNexusUtilityOption& Option)
	{
		return Option.Id <= 0 || Option.BucketId <= 0 || Option.HfsmStateId <= 0
			|| Option.MinimumTicks < 0 || Option.CooldownTicks < 0 || Option.PersonalityFactId < 0;
	});
	if (Asset.Options.IsValidIndex(Index))
	{
		const FNexusUtilityOption& Option = Asset.Options[Index];
		if (Option.Id <= 0)
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidOptionId", "Enter a positive option ID."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Id)};
		}
		if (Option.BucketId <= 0 || !Asset.Buckets.ContainsByPredicate([&Option](const FNexusUtilityBucket& Bucket)
		{
			return Bucket.Id == Option.BucketId;
		}))
		{
			return {NSLOCTEXT("NexusUtilityValidation", "MissingBucket", "Choose a bucket that exists in this profile."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, BucketId)};
		}
		if (Option.HfsmStateId <= 0)
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidHfsmState", "Enter a positive HFSM state ID."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, HfsmStateId)};
		}
		if (Option.MinimumTicks < 0)
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidMinimumTicks", "Set Minimum Ticks to zero or more."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, MinimumTicks)};
		}
		if (Option.CooldownTicks < 0)
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidCooldownTicks", "Set Cooldown Ticks to zero or more."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, CooldownTicks)};
		}
		if (Option.PersonalityFactId < 0 || (Option.PersonalityFactId > 0
			&& !Asset.Facts.ContainsByPredicate([&Option](const FNexusUtilityFact& Fact)
			{
				return Fact.Id == Option.PersonalityFactId && Fact.Source == ENexusUtilityFactSource::Personality;
			})))
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidPersonalityId", "Choose a personality fact or clear the reference."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, PersonalityFactId)};
		}
		if (!(Option.MinWeight >= 0.0F && Option.MinWeight <= 1.0F))
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidMinWeight", "Set Min Weight between 0 and 1."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, MinWeight)};
		}
		if (!(Option.MaxWeight >= Option.MinWeight && Option.MaxWeight <= 1.0F))
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidMaxWeight", "Set Max Weight between Min Weight and 1."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, MaxWeight)};
		}
		if (!(Option.Weight >= Option.MinWeight && Option.Weight <= Option.MaxWeight))
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidWeight", "Set Weight between Min Weight and Max Weight."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Weight)};
		}
		if (!(Option.Inertia >= 0.0F && Option.Inertia <= 1.0F))
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidInertia", "Set Inertia between 0 and 1."),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Inertia)};
		}
	}
	return {NSLOCTEXT("NexusUtilityValidation", "InvalidOption", "Check option IDs, state IDs, bucket references, and scoring settings."),
		EItem::Option, Index, Index == INDEX_NONE ? GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options) : NAME_None};
}

FUtilityEditorDiagnostic CapacityDiagnostic(const UNexusUtilityProfile& Asset)
{
	using FLimits = FUtilityProfileLimits;
	if (Asset.Facts.Num() > FLimits::MaxFacts)
	{
		return {FText::Format(NSLOCTEXT("NexusUtilityValidation", "TooManyFacts", "Keep at most {0} facts."),
			FText::AsNumber(static_cast<int32>(FLimits::MaxFacts))),
			EItem::Fact, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts)};
	}
	if (Asset.Buckets.Num() > FLimits::MaxBuckets)
	{
		return {FText::Format(NSLOCTEXT("NexusUtilityValidation", "TooManyBuckets", "Keep at most {0} buckets."),
			FText::AsNumber(static_cast<int32>(FLimits::MaxBuckets))),
			EItem::Bucket, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets)};
	}
	if (Asset.Options.Num() > FLimits::MaxOptions)
	{
		return {FText::Format(NSLOCTEXT("NexusUtilityValidation", "TooManyOptions", "Keep at most {0} options."),
			FText::AsNumber(static_cast<int32>(FLimits::MaxOptions))),
			EItem::Option, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options)};
	}
	for (int32 Index = 0; Index < Asset.Options.Num(); ++Index)
	{
		const FNexusUtilityOption& Option = Asset.Options[Index];
		if (Option.GateClauses.Num() > FLimits::MaxGateClauses)
		{
			return {FText::Format(NSLOCTEXT("NexusUtilityValidation", "TooManyGateClauses", "Keep at most {0} gate clauses on this option."),
				FText::AsNumber(static_cast<int32>(FLimits::MaxGateClauses))),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, GateClauses)};
		}
		if (Option.Considerations.Num() > FLimits::MaxConsiderations)
		{
			return {FText::Format(NSLOCTEXT("NexusUtilityValidation", "TooManyConsiderations", "Keep at most {0} considerations on this option."),
				FText::AsNumber(static_cast<int32>(FLimits::MaxConsiderations))),
				EItem::Option, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Considerations)};
		}
	}
	return {NSLOCTEXT("NexusUtilityValidation", "CountLimit", "The profile exceeds a cooked-data limit. Reduce the size of the profile.")};
}
}

FUtilityEditorDiagnostic FUtilityEditorPresentation::DescribeValidation(
	const UNexusUtilityProfile& Asset, FUtilityProfileError Error)
{
	switch (Error.Status)
	{
	case EUtilityProfileStatus::Success:
		return {};
	case EUtilityProfileStatus::CountLimit:
		return CapacityDiagnostic(Asset);
	case EUtilityProfileStatus::InvalidSelection:
		return SelectionDiagnostic(Asset);
	case EUtilityProfileStatus::InvalidFact:
	{
		const int32 Index = Error.Id != 0 ? FindUniqueId(Asset.Facts, Error.Id) : Asset.Facts.IndexOfByPredicate([](const FNexusUtilityFact& Fact)
		{
			return Fact.Id <= 0;
		});
		if (Error.Id == 0 && Index != INDEX_NONE)
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidFactId", "Enter a positive fact ID."),
				EItem::Fact, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityFact, Id)};
		}
		if (Asset.Facts.IsValidIndex(Index))
		{
			const FNexusUtilityFact& Fact = Asset.Facts[Index];
			if (!(Fact.Minimum < Fact.Maximum))
			{
				return {NSLOCTEXT("NexusUtilityValidation", "InvalidFactRange", "Set Minimum below Maximum."),
					EItem::Fact, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityFact, Minimum)};
			}
			if (Fact.bHasDefault && !(Fact.DefaultValue >= Fact.Minimum && Fact.DefaultValue <= Fact.Maximum))
			{
				return {NSLOCTEXT("NexusUtilityValidation", "InvalidFactDefault", "Set Default Value within the fact's range."),
					EItem::Fact, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityFact, DefaultValue)};
			}
		}
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidFact", "Check fact IDs, types, sources, ranges, and default values."),
			EItem::Fact, Index, Index == INDEX_NONE ? GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts) : NAME_None};
	}
	case EUtilityProfileStatus::InvalidBucket:
	{
		const int32 Index = Error.Id != 0 ? FindUniqueId(Asset.Buckets, Error.Id) : Asset.Buckets.IndexOfByPredicate([](const FNexusUtilityBucket& Bucket)
		{
			return Bucket.Id <= 0 || Bucket.Rank < 0;
		});
		if (Error.Id == 0 && Index != INDEX_NONE)
		{
			return {NSLOCTEXT("NexusUtilityValidation", "InvalidBucketFields", "Use a positive bucket ID and a rank of zero or more."),
				EItem::Bucket, Index, Asset.Buckets[Index].Id <= 0 ? GET_MEMBER_NAME_CHECKED(FNexusUtilityBucket, Id)
					: GET_MEMBER_NAME_CHECKED(FNexusUtilityBucket, Rank)};
		}
		if (Asset.Buckets.IsValidIndex(Index))
		{
			const FNexusUtilityBucket& Bucket = Asset.Buckets[Index];
			if (!(Bucket.ActivationThreshold >= 0.0 && Bucket.ActivationThreshold <= 1.0))
			{
				return {NSLOCTEXT("NexusUtilityValidation", "InvalidBucketThreshold", "Set Activation Threshold between 0 and 1."),
					EItem::Bucket, Index, GET_MEMBER_NAME_CHECKED(FNexusUtilityBucket, ActivationThreshold)};
			}
		}
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidBucket", "Check that bucket IDs and ranks are unique and thresholds are between 0 and 1."),
			EItem::Bucket, Index, Index == INDEX_NONE ? GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets) : NAME_None};
	}
	case EUtilityProfileStatus::InvalidOption:
		return OptionDiagnostic(Asset, Error.Id);
	case EUtilityProfileStatus::InvalidFallback:
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidFallback", "Choose an unconditional fallback in its own lowest-ranked bucket with a zero threshold."),
			EItem::Profile, INDEX_NONE, GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, FallbackOptionId)};
	case EUtilityProfileStatus::InvalidGate:
	{
		const int32 Index = FindUniqueId(Asset.Options, Error.Id);
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidGate", "Check the gate mode, referenced facts, and comparison values."),
			EItem::Option, Index, Index == INDEX_NONE ? GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options)
				: GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, GateClauses)};
	}
	case EUtilityProfileStatus::InvalidConsideration:
	{
		const int32 Index = FindUniqueId(Asset.Options, Error.Id);
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidConsideration", "Check that each consideration uses a readable numeric fact, a valid input range, and a curve between 0 and 1."),
			EItem::Option, Index, Index == INDEX_NONE ? GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options)
				: GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Considerations)};
	}
	case EUtilityProfileStatus::AllocationFailure:
		return {NSLOCTEXT("NexusUtilityValidation", "AllocationFailure", "There was not enough memory to prepare the profile.")};
	case EUtilityProfileStatus::InvalidHeader:
	case EUtilityProfileStatus::InvalidLayout:
	case EUtilityProfileStatus::InvalidBytes:
		return {NSLOCTEXT("NexusUtilityValidation", "InvalidCookedData", "The cooked profile format or layout is invalid.")};
	}
	return {NSLOCTEXT("NexusUtilityValidation", "UnknownError", "The profile could not be validated.")};
}
}
