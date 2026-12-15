#include "UtilityProfileDetails.h"

#include "SUtilityChoicePicker.h"
#include "PropertyHandle.h"
#include "UObject/UnrealType.h"
#include "Utility/NexusUtilityProfile.h"

#define LOCTEXT_NAMESPACE "NexusUtilityReferences"

namespace Nexus::Utility
{
namespace
{
enum class EReference
{
	Fallback,
	Bucket,
	Consideration,
	Condition,
	Personality
};

struct FReferencePickerText
{
	EUtilityEditorItemKind Kind = EUtilityEditorItemKind::None;
	FText Placeholder;
	FText EmptyMessage;
	FText Create;
};

FReferencePickerText ReferenceText(EReference Reference)
{
	switch (Reference)
	{
	case EReference::Fallback:
		return {EUtilityEditorItemKind::Option, LOCTEXT("ChooseOption", "Choose an option"),
			LOCTEXT("NoOptions", "Add an option before choosing a fallback."), LOCTEXT("CreateOption", "Add and assign an option")};
	case EReference::Bucket:
		return {EUtilityEditorItemKind::Bucket, LOCTEXT("ChooseBucket", "Choose a bucket"),
			LOCTEXT("NoBuckets", "Add a bucket before assigning this option."), LOCTEXT("CreateBucket", "Add and assign a bucket")};
	case EReference::Personality:
		return {EUtilityEditorItemKind::Fact, LOCTEXT("ChoosePersonality", "Choose a personality fact"),
			LOCTEXT("NoPersonality", "Add a personality fact to set a multiplier."), LOCTEXT("CreatePersonality", "Add and assign a personality fact")};
	default:
		return {EUtilityEditorItemKind::Fact, LOCTEXT("ChooseFact", "Choose a fact"),
			LOCTEXT("NoFacts", "Add a suitable fact before assigning this field."), LOCTEXT("CreateFact", "Add and assign a fact")};
	}
}

template <typename ItemType>
FText ReferenceLabel(const ItemType& Item)
{
	const FText Id = FText::AsNumber(Item.Id);
	return Item.Name.IsNone() ? FText::Format(LOCTEXT("UnnamedReference", "Untitled · #{0}"), Id)
		: FText::Format(LOCTEXT("NamedReference", "{0} · #{1}"), FText::FromName(Item.Name), Id);
}

template <typename ItemType, typename Explain>
void AppendReferences(const TArray<ItemType>& Authored, TArray<FUtilityPickerChoice>& Choices, Explain&& ExplainUnavailable)
{
	TMap<int32, int32> Counts;
	for (const ItemType& Item : Authored)
	{
		if (Item.Id > 0)
		{
			++Counts.FindOrAdd(Item.Id);
		}
	}
	for (const ItemType& Item : Authored)
	{
		if (Item.Id <= 0)
		{
			continue;
		}
		const int32 Count = Counts.FindRef(Item.Id);
		if (Count == 0)
		{
			continue;
		}
		Counts.Remove(Item.Id);
		FText Reason = Count > 1 ? LOCTEXT("DuplicateReference", "Change the duplicate IDs before assigning this item.")
			: ExplainUnavailable(Item);
		Choices.Add({Item.Id, ReferenceLabel(Item), MoveTemp(Reason), {}});
	}
}

TOptional<EReference> IdentifyReference(const FProperty& Property)
{
	const FName Name = Property.GetFName();
	if (Name == GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, FallbackOptionId))
	{
		return EReference::Fallback;
	}
	if (Name == GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, BucketId))
	{
		return EReference::Bucket;
	}
	if (Name == GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, PersonalityFactId))
	{
		return EReference::Personality;
	}
	if (Name == GET_MEMBER_NAME_CHECKED(FNexusUtilityConsideration, FactId))
	{
		return Property.GetOwnerStruct() == FNexusUtilityConsideration::StaticStruct() ? EReference::Consideration : EReference::Condition;
	}
	return {};
}

bool UsesTarget(const IPropertyHandle& Handle)
{
	for (TSharedPtr<IPropertyHandle> Parent = Handle.GetParentHandle(); Parent; Parent = Parent->GetParentHandle())
	{
		const FStructProperty* Struct = CastField<FStructProperty>(Parent->GetProperty());
		if (Struct && Struct->Struct == FNexusUtilityOption::StaticStruct())
		{
			const TSharedPtr<IPropertyHandle> Target = Parent->GetChildHandle(GET_MEMBER_NAME_CHECKED(FNexusUtilityOption, Target));
			uint8 Value = 0;
			return Target && Target->GetValue(Value) == FPropertyAccess::Success
				&& Value == static_cast<uint8>(ENexusUtilityTargetBinding::SanitizedTarget);
		}
	}
	return false;
}

FText ExplainFact(const FNexusUtilityFact& Fact, EReference Reference, bool bUsesTarget)
{
	if (Reference == EReference::Personality && Fact.Source != ENexusUtilityFactSource::Personality)
	{
		return LOCTEXT("NeedsPersonality", "Choose a fact whose source is Personality.");
	}
	if (Fact.Source == ENexusUtilityFactSource::SanitizedTarget && !bUsesTarget)
	{
		return LOCTEXT("NeedsTarget", "Set this option’s Target to Sanitized Target to use this fact.");
	}
	if (Reference == EReference::Consideration && (Fact.Type == ENexusUtilityFactType::Bool || Fact.bIsSafety))
	{
		return LOCTEXT("NeedsScoringFact", "Response curves require a numeric, non-safety fact.");
	}
	return FText::GetEmpty();
}

void GatherReferences(const UNexusUtilityProfile& Profile, const IPropertyHandle& Handle,
	EReference Reference, TArray<FUtilityPickerChoice>& Choices)
{
	switch (Reference)
	{
	case EReference::Fallback:
		AppendReferences(Profile.Options, Choices, [](const FNexusUtilityOption&) { return FText::GetEmpty(); });
		break;
	case EReference::Bucket:
		AppendReferences(Profile.Buckets, Choices, [](const FNexusUtilityBucket&) { return FText::GetEmpty(); });
		break;
	default:
		if (Reference == EReference::Personality)
		{
			Choices.Add({0, LOCTEXT("NoReference", "None"), {}, {}});
		}
		const bool bUsesTarget = UsesTarget(Handle);
		AppendReferences(Profile.Facts, Choices, [Reference, bUsesTarget](const FNexusUtilityFact& Fact)
		{
			return ExplainFact(Fact, Reference, bUsesTarget);
		});
		break;
	}
}

bool CanEdit(const IPropertyHandle& Handle)
{
	return Handle.IsValidHandle() && !Handle.IsEditConst();
}

TSharedRef<SWidget> MakeReferencePicker(const TSharedRef<IPropertyHandle>& Handle,
	EReference Reference, FOnUtilityPickerCreate Create)
{
	TArray<UObject*> Outers;
	Handle->GetOuterObjects(Outers);
	const TWeakObjectPtr<UNexusUtilityProfile> Profile(Outers.Num() == 1 ? Cast<UNexusUtilityProfile>(Outers[0]) : nullptr);
	const FReferencePickerText Text = ReferenceText(Reference);

	return SNew(SUtilityChoicePicker)
		.AccessibleText(Handle->GetPropertyDisplayName())
		.Placeholder(Text.Placeholder)
		.EmptyMessage(Text.EmptyMessage)
		.UnsetValue(TOptional<int64>{0})
		.IsEditable_Lambda([Handle, Profile] { return Profile.IsValid() && CanEdit(*Handle); })
		.CurrentValue_Lambda([Handle]() -> TOptional<int64>
		{
			int32 Value = 0;
			return Handle->IsValidHandle() && Handle->GetValue(Value) == FPropertyAccess::Success
				? TOptional<int64>{Value} : TOptional<int64>{};
		})
		.OnGatherChoices_Lambda([Handle, Profile, Reference](TArray<FUtilityPickerChoice>& Choices)
		{
			if (const UNexusUtilityProfile* Asset = Profile.Get(); Asset && Handle->IsValidHandle())
			{
				GatherReferences(*Asset, *Handle, Reference, Choices);
			}
		})
		.OnChosen_Lambda([Handle, Profile](int64 Value)
		{
			if (Profile.IsValid() && CanEdit(*Handle) && Value >= 0 && Value <= MAX_int32)
			{
				Handle->SetValue(static_cast<int32>(Value));
			}
		})
		.ActionText(Create.IsBound() ? Text.Create : FText::GetEmpty())
		.OnAction_Lambda([Handle, Kind = Text.Kind, Create = MoveTemp(Create)]
		{
			if (Create.IsBound() && CanEdit(*Handle))
			{
				Create.Execute(Kind, Handle);
			}
		});
}

const UEnum* FindByteEnum(const FProperty* Property)
{
	if (const FEnumProperty* Enum = CastField<FEnumProperty>(Property);
		Enum && CastField<FByteProperty>(Enum->GetUnderlyingProperty()))
	{
		return Enum->GetEnum();
	}
	if (const FByteProperty* Byte = CastField<FByteProperty>(Property))
	{
		return Byte->Enum;
	}
	return nullptr;
}

void GatherEnumChoices(IPropertyHandle& Handle, const UEnum& Enum, TArray<FUtilityPickerChoice>& Choices)
{
	TArray<FString> Names;
	TArray<FText> Descriptions;
	TArray<bool> Restricted;
	TArray<FText> Labels;
	Handle.GeneratePossibleValues(Names, Descriptions, Restricted, &Labels);
	for (int32 Index = 0; Index < Names.Num(); ++Index)
	{
		const int64 Value = Enum.GetValueByNameString(Names[Index]);
		if (Value == INDEX_NONE)
		{
			continue;
		}
		const FText Label = Labels.IsValidIndex(Index) ? Labels[Index] : Enum.GetDisplayNameTextByValue(Value);
		const FText Description = Descriptions.IsValidIndex(Index) ? Descriptions[Index] : FText::GetEmpty();
		const bool bRestricted = Restricted.IsValidIndex(Index) && Restricted[Index];
		const FText Reason = !bRestricted ? FText::GetEmpty()
			: Description.IsEmpty() ? LOCTEXT("RestrictedValue", "This value is unavailable for the current property.") : Description;
		Choices.Add({Value, Label, Reason, Description});
	}
}

TSharedRef<SWidget> MakeEnumPicker(const TSharedRef<IPropertyHandle>& Handle, const UEnum& Enum)
{
	const TWeakObjectPtr<const UEnum> WeakEnum(&Enum);
	return SNew(SUtilityChoicePicker)
		.AccessibleText(Handle->GetPropertyDisplayName())
		.EmptyMessage(LOCTEXT("NoEnumValues", "This field has no available values."))
		.IsEditable_Lambda([Handle] { return CanEdit(*Handle); })
		.CurrentValue_Lambda([Handle]() -> TOptional<int64>
		{
			uint8 Value = 0;
			return Handle->IsValidHandle() && Handle->GetValue(Value) == FPropertyAccess::Success
				? TOptional<int64>{Value} : TOptional<int64>{};
		})
		.OnGatherChoices_Lambda([Handle, WeakEnum](TArray<FUtilityPickerChoice>& Choices)
		{
			if (const UEnum* Definition = WeakEnum.Get(); Definition && Handle->IsValidHandle())
			{
				GatherEnumChoices(*Handle, *Definition, Choices);
			}
		})
		.OnChosen_Lambda([Handle](int64 Value)
		{
			if (CanEdit(*Handle) && Value >= 0 && Value <= MAX_uint8)
			{
				Handle->SetValue(static_cast<uint8>(Value));
			}
		});
}
}

TSharedRef<SWidget> FUtilityProfileDetails::MakeValue(const TSharedRef<IPropertyHandle>& Handle, FOnUtilityPickerCreate Create)
{
	if (const FProperty* Property = Handle->GetProperty())
	{
		if (const TOptional<EReference> Reference = IdentifyReference(*Property))
		{
			return MakeReferencePicker(Handle, Reference.GetValue(), MoveTemp(Create));
		}
		if (const UEnum* Enum = FindByteEnum(Property))
		{
			return MakeEnumPicker(Handle, *Enum);
		}
	}
	return Handle->CreatePropertyValueWidget(false);
}
}
#undef LOCTEXT_NAMESPACE
