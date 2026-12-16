#include "Utility/UtilityEditorProfileJson.h"
#include "Utility/UtilityEditorPresentation.h"
#include "Utility/Profile/UtilityProfileLimits.h"
#include "Curves/CurveFloat.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "NexusUtilityProfileJson"

namespace Nexus::Utility
{
namespace
{
constexpr int32 LegacyVersion = 1;
constexpr int32 MaxCurveKeys = 256;
constexpr int32 MaxJsonNesting = 24;
constexpr TCHAR Format[] = TEXT("NexusAI.UtilityProfile");
constexpr TCHAR FormatKey[] = TEXT("format");
constexpr TCHAR VersionKey[] = TEXT("schemaVersion");
constexpr TCHAR FallbackKey[] = TEXT("fallbackOptionId");
constexpr TCHAR LegacyFallbackKey[] = TEXT("fallbackId");

const TArray<FProperty*>& ProfileProperties()
{
	using FProfile = UNexusUtilityProfile;
	static const TArray<FProperty*> Properties = []
	{
		TArray<FProperty*> Result;
		for (const FName Name : {
			GET_MEMBER_NAME_CHECKED(FProfile, ProfileId), GET_MEMBER_NAME_CHECKED(FProfile, FallbackOptionId),
			GET_MEMBER_NAME_CHECKED(FProfile, SwitchMargin), GET_MEMBER_NAME_CHECKED(FProfile, Selection),
			GET_MEMBER_NAME_CHECKED(FProfile, TopCount), GET_MEMBER_NAME_CHECKED(FProfile, TopWindow),
			GET_MEMBER_NAME_CHECKED(FProfile, Facts), GET_MEMBER_NAME_CHECKED(FProfile, Buckets),
			GET_MEMBER_NAME_CHECKED(FProfile, Options)})
		{
			FProperty* Property = FindFProperty<FProperty>(FProfile::StaticClass(), Name);
			checkf(Property, TEXT("Missing reflected Utility Profile field %s"), *Name.ToString());
			Result.Add(Property);
		}
		return Result;
	}();
	return Properties;
}

FString Key(const FProperty& Property)
{
	return FJsonObjectConverter::StandardizeCase(Property.GetAuthoredName());
}

int32 ArrayLimit(FName Property)
{
	using FLimits = FUtilityProfileLimits;
	if (Property == TEXT("Facts"))
	{
		return FLimits::MaxFacts;
	}
	if (Property == TEXT("Buckets"))
	{
		return FLimits::MaxBuckets;
	}
	if (Property == TEXT("Options"))
	{
		return FLimits::MaxOptions;
	}
	if (Property == TEXT("GateClauses"))
	{
		return FLimits::MaxGateClauses;
	}
	if (Property == TEXT("Considerations"))
	{
		return FLimits::MaxConsiderations;
	}
	if (Property == TEXT("Keys"))
	{
		return MaxCurveKeys;
	}
	return 0;
}

bool SkipProperty(const FProperty& Property)
{
	return Property.HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated);
}

TSharedPtr<FJsonValue> EncodeProperty(FProperty& Property, const void* Data);

TSharedPtr<FJsonValue> EncodeStruct(const UStruct& Type, const void* Data)
{
	const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	for (TFieldIterator<FProperty> It(&Type); It; ++It)
	{
		if (!SkipProperty(**It))
		{
			TSharedPtr<FJsonValue> Value = EncodeProperty(**It, It->ContainerPtrToValuePtr<void>(Data));
			if (!Value)
			{
				return {};
			}
			Object->SetField(Key(**It), MoveTemp(Value));
		}
	}
	return MakeShared<FJsonValueObject>(Object);
}

TSharedPtr<FJsonValue> EncodeProperty(FProperty& Property, const void* Data)
{
	if (const FArrayProperty* Array = CastField<FArrayProperty>(&Property))
	{
		FScriptArrayHelper Elements(Array, Data);
		if (Elements.Num() > ArrayLimit(Property.GetFName()))
		{
			return {};
		}
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Elements.Num());
		for (int32 Index = 0; Index < Elements.Num(); ++Index)
		{
			TSharedPtr<FJsonValue> Value = EncodeProperty(*Array->Inner, Elements.GetRawPtr(Index));
			if (!Value)
			{
				return {};
			}
			Values.Add(MoveTemp(Value));
		}
		return MakeShared<FJsonValueArray>(MoveTemp(Values));
	}
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Property))
	{
		if (Struct->Struct == FRuntimeFloatCurve::StaticStruct())
		{
			// Export the active curve by value so the JSON is portable across projects.
			const FRuntimeFloatCurve& Curve = *static_cast<const FRuntimeFloatCurve*>(Data);
			return EncodeStruct(*FRichCurve::StaticStruct(), Curve.GetRichCurveConst());
		}
		return EncodeStruct(*Struct->Struct, Data);
	}
	if (CastField<FObjectPropertyBase>(&Property))
	{
		return {};
	}
	if (const FNumericProperty* Number = CastField<FNumericProperty>(&Property);
		Number && Number->IsFloatingPoint() && !FMath::IsFinite(Number->GetFloatingPointPropertyValue(Data)))
	{
		return {};
	}
	return FJsonObjectConverter::UPropertyToJsonValue(&Property, Data, 0, 0, nullptr, nullptr,
		EJsonObjectConversionFlags::WriteTextAsComplexString);
}

struct FJsonProblem
{
	FText Message;
	FString Path;

	bool Fail(const FString& InPath, FText InMessage)
	{
		Path = InPath;
		Message = MoveTemp(InMessage);
		return false;
	}
};

bool DecodeProperty(const TSharedPtr<FJsonValue>& Value, FProperty& Property, void* Data, const FString& Path, FJsonProblem& Problem);

bool DecodeStruct(const FJsonObject& Object, const UStruct& Type, void* Data, const FString& Path, FJsonProblem& Problem)
{
	int32 Count = 0;
	for (TFieldIterator<FProperty> It(&Type); It; ++It)
	{
		if (!SkipProperty(**It))
		{
			++Count;
			const FString Name = Key(**It);
			if (!DecodeProperty(Object.TryGetField(Name), **It, It->ContainerPtrToValuePtr<void>(Data), Path + TEXT(".") + Name, Problem))
			{
				return false;
			}
		}
	}
	return Count == Object.Values.Num() || Problem.Fail(Path, LOCTEXT("UnknownFields", "Remove unrecognized fields from this object."));
}

bool DecodeProperty(const TSharedPtr<FJsonValue>& Value, FProperty& Property, void* Data, const FString& Path, FJsonProblem& Problem)
{
	if (!Value || Value->IsNull())
	{
		return Problem.Fail(Path, LOCTEXT("RequiredField", "This field is required and needs a value."));
	}
	if (const FArrayProperty* Array = CastField<FArrayProperty>(&Property))
	{
		const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
		if (!Value->TryGetArray(Items))
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedArray", "Use a JSON array here."));
		}
		const int32 Limit = ArrayLimit(Property.GetFName());
		if (Items->Num() > Limit)
		{
			return Problem.Fail(Path, FText::Format(LOCTEXT("TooManyEntries", "Keep at most {0} entries."), FText::AsNumber(Limit)));
		}
		FScriptArrayHelper Elements(Array, Data);
		Elements.Resize(Items->Num());
		for (int32 Index = 0; Index < Items->Num(); ++Index)
		{
			if (!DecodeProperty((*Items)[Index], *Array->Inner, Elements.GetRawPtr(Index),
				FString::Printf(TEXT("%s[%d]"), *Path, Index), Problem))
			{
				return false;
			}
		}
		return true;
	}
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Property))
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value->TryGetObject(Object) || !*Object)
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedObject", "Use a JSON object here."));
		}
		if (Struct->Struct == FRuntimeFloatCurve::StaticStruct())
		{
			FRuntimeFloatCurve& Curve = *static_cast<FRuntimeFloatCurve*>(Data);
			return DecodeStruct(**Object, *FRichCurve::StaticStruct(), &Curve.EditorCurveData, Path, Problem);
		}
		return DecodeStruct(**Object, *Struct->Struct, Data, Path, Problem);
	}

	const FNumericProperty* Number = CastField<FNumericProperty>(&Property);
	if (CastField<FEnumProperty>(&Property) || (Number && Number->GetIntPropertyEnum()))
	{
		if (Value->Type != EJson::String)
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedEnum", "Use the name of a supported value."));
		}
	}
	else if (Number)
	{
		double NumericValue = 0.0;
		if (Value->Type != EJson::Number || !Value->TryGetNumber(NumericValue) || !FMath::IsFinite(NumericValue)
			|| (Number->IsInteger() && (NumericValue < MIN_int32 || NumericValue > MAX_int32 || NumericValue != FMath::TruncToDouble(NumericValue)))
			|| (CastField<FFloatProperty>(&Property) && FMath::Abs(NumericValue) > MAX_flt))
		{
			return Problem.Fail(Path, Number->IsInteger() ? LOCTEXT("ExpectedInteger", "Use a whole number in the supported range.")
				: LOCTEXT("ExpectedNumber", "Use a finite number in the supported range."));
		}
	}
	else if (CastField<FBoolProperty>(&Property))
	{
		if (Value->Type != EJson::Boolean)
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedBoolean", "Use true or false here."));
		}
	}
	else if ((!CastField<FStrProperty>(&Property) && !CastField<FNameProperty>(&Property) && !CastField<FTextProperty>(&Property))
		|| Value->Type != EJson::String)
	{
		return Problem.Fail(Path, LOCTEXT("ExpectedText", "Use a supported text value here."));
	}

	FText ConversionError;
	return FJsonObjectConverter::JsonValueToUProperty(Value, &Property, Data, 0, 0, true, &ConversionError)
		|| Problem.Fail(Path, ConversionError.IsEmpty() ? LOCTEXT("InvalidValue", "This value is invalid.") : MoveTemp(ConversionError));
}

bool IsNestingWithinLimit(const FString& Json)
{
	int32 Depth = 0;
	bool bInString = false;
	bool bEscaped = false;
	for (const TCHAR Character : Json)
	{
		if (bInString)
		{
			if (bEscaped)
			{
				bEscaped = false;
			}
			else if (Character == TEXT('\\'))
			{
				bEscaped = true;
			}
			else if (Character == TEXT('"'))
			{
				bInString = false;
			}
		}
		else if (Character == TEXT('"'))
		{
			bInString = true;
		}
		else if (Character == TEXT('{') || Character == TEXT('['))
		{
			if (++Depth > MaxJsonNesting)
			{
				return false;
			}
		}
		else if (Character == TEXT('}') || Character == TEXT(']'))
		{
			if (Depth == 0)
			{
				// Leave syntax errors to the reader so they retain line and column information.
				return true;
			}
			--Depth;
		}
	}
	return true;
}

FText DiagnosticMessage(const UNexusUtilityProfile& Asset, const FUtilityEditorDiagnostic& Diagnostic)
{
	const int32 Index = Diagnostic.ItemIndex;
	FName Name;
	switch (Diagnostic.ItemKind)
	{
	case EUtilityEditorItemKind::Fact:
		Name = Asset.Facts.IsValidIndex(Index) ? Asset.Facts[Index].Name : NAME_None;
		break;
	case EUtilityEditorItemKind::Bucket:
		Name = Asset.Buckets.IsValidIndex(Index) ? Asset.Buckets[Index].Name : NAME_None;
		break;
	case EUtilityEditorItemKind::Option:
		Name = Asset.Options.IsValidIndex(Index) ? Asset.Options[Index].Name : NAME_None;
		break;
	default:
		break;
	}
	return Name.IsNone() ? Diagnostic.Message
		: FText::Format(LOCTEXT("DiagnosticWithItem", "{0} · {1}"), FText::FromName(Name), Diagnostic.Message);
}

FString DiagnosticPath(const FUtilityEditorDiagnostic& Diagnostic)
{
	FString Path = TEXT("$");
	switch (Diagnostic.ItemKind)
	{
	case EUtilityEditorItemKind::Fact: Path += TEXT(".facts"); break;
	case EUtilityEditorItemKind::Bucket: Path += TEXT(".buckets"); break;
	case EUtilityEditorItemKind::Option: Path += TEXT(".options"); break;
	default: break;
	}
	if (Diagnostic.ItemIndex != INDEX_NONE)
	{
		Path += FString::Printf(TEXT("[%d]"), Diagnostic.ItemIndex);
	}
	if (!Diagnostic.Property.IsNone() && (Diagnostic.ItemKind == EUtilityEditorItemKind::Profile || Diagnostic.ItemIndex != INDEX_NONE))
	{
		Path += TEXT(".") + FJsonObjectConverter::StandardizeCase(Diagnostic.Property.ToString());
	}
	if (Diagnostic.RuleIndex != INDEX_NONE)
	{
		Path += FString::Printf(TEXT("[%d].%s"), Diagnostic.RuleIndex, *FJsonObjectConverter::StandardizeCase(Diagnostic.RuleProperty.ToString()));
	}
	return Path;
}
}

FText FUtilityEditorProfileJson::Encode(const UNexusUtilityProfile& Asset, FString& OutJson)
{
	const TSharedRef<FJsonObject> Document = MakeShared<FJsonObject>();
	Document->SetStringField(FormatKey, Format);
	Document->SetNumberField(VersionKey, CurrentVersion);
	for (FProperty* Property : ProfileProperties())
	{
		const FString Name = Key(*Property);
		TSharedPtr<FJsonValue> Value = EncodeProperty(*Property, Property->ContainerPtrToValuePtr<void>(&Asset));
		if (!Value)
		{
			return FText::Format(LOCTEXT("ExportValueFailed", "Cannot export {0}. Check its values and entry limits."), FText::FromString(Name));
		}
		Document->SetField(Name, MoveTemp(Value));
	}
	FString Json;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
	if (!FJsonSerializer::Serialize(Document, Writer) || FTCHARToUTF8_Convert::ConvertedLength(*Json, Json.Len()) > MaxFileBytes)
	{
		return LOCTEXT("ExportSize", "The JSON could not be written within the 64 MiB limit.");
	}
	OutJson = MoveTemp(Json);
	return FText::GetEmpty();
}

FUtilityEditorProfileJson FUtilityEditorProfileJson::Decode(const FString& Json)
{
	FUtilityEditorProfileJson Review;
	if (Json.Len() > MaxFileBytes || !IsNestingWithinLimit(Json))
	{
		Review.Error = LOCTEXT("ImportStructureLimit", "The JSON document exceeds the size or nesting limit.");
		return Review;
	}
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	TSharedPtr<FJsonObject> Document;
	if (!FJsonSerializer::Deserialize(Reader, Document) || !Document)
	{
		Review.Error = FText::Format(LOCTEXT("MalformedJson", "Expected a JSON object. {0}"), FText::FromString(Reader->GetErrorMessage()));
		return Review;
	}

	FString FileFormat;
	if (!Document->TryGetStringField(FormatKey, FileFormat) || FileFormat != Format)
	{
		Review.Error = LOCTEXT("WrongFormat", "Select a NexusAI Utility Profile JSON file.");
		Review.ErrorPath = TEXT("$.format");
		return Review;
	}
	double Version = 0.0;
	const TSharedPtr<FJsonValue> VersionValue = Document->TryGetField(VersionKey);
	if (!VersionValue || VersionValue->Type != EJson::Number || !VersionValue->TryGetNumber(Version)
		|| Version <= 0.0 || Version > MAX_int32 || Version != FMath::TruncToDouble(Version))
	{
		Review.Error = LOCTEXT("InvalidVersion", "The file needs a positive whole-number schema version.");
		Review.ErrorPath = TEXT("$.schemaVersion");
		return Review;
	}

	Review.SourceVersion = static_cast<int32>(Version);
	if (Review.SourceVersion != LegacyVersion && Review.SourceVersion != CurrentVersion)
	{
		Review.Error = FText::Format(LOCTEXT("UnsupportedVersion", "This file uses schema v{0}. This editor supports versions {1} and {2}."),
			FText::AsNumber(Review.SourceVersion), FText::AsNumber(LegacyVersion), FText::AsNumber(CurrentVersion));
		Review.ErrorPath = TEXT("$.schemaVersion");
		return Review;
	}
	if (Review.SourceVersion == LegacyVersion)
	{
		const TSharedPtr<FJsonValue> Fallback = Document->TryGetField(LegacyFallbackKey);
		if (!Fallback || Document->HasField(FallbackKey))
		{
			Review.Error = LOCTEXT("LegacyFallbackRequired", "Schema v1 requires fallbackId. Export as v2 to use fallbackOptionId.");
			Review.ErrorPath = TEXT("$.fallbackId");
			return Review;
		}
		Document->SetField(FallbackKey, Fallback);
		Document->RemoveField(LegacyFallbackKey);
	}

	TStrongObjectPtr<UNexusUtilityProfile> Candidate(NewObject<UNexusUtilityProfile>(GetTransientPackage()));
	FJsonProblem Problem;
	for (FProperty* Property : ProfileProperties())
	{
		const FString Name = Key(*Property);
		if (!DecodeProperty(Document->TryGetField(Name), *Property, Property->ContainerPtrToValuePtr<void>(Candidate.Get()),
			TEXT("$.") + Name, Problem))
		{
			Review.Error = MoveTemp(Problem.Message);
			Review.ErrorPath = MoveTemp(Problem.Path);
			return Review;
		}
	}
	if (Document->Values.Num() != ProfileProperties().Num() + 2)
	{
		Review.Error = LOCTEXT("UnknownProfileFields", "Remove unrecognized fields from the profile document.");
		Review.ErrorPath = TEXT("$");
		return Review;
	}

	FUtilityRuntimeProfileLease Cooked;
	if (const FUtilityProfileError Error = Candidate->CookAuthoring(Cooked))
	{
		const FUtilityEditorDiagnostic Diagnostic = FUtilityEditorPresentation::DescribeValidation(*Candidate, Error);
		Review.Error = DiagnosticMessage(*Candidate, Diagnostic);
		Review.ErrorPath = DiagnosticPath(Diagnostic);
		return Review;
	}
	Review.Candidate = MoveTemp(Candidate);
	return Review;
}

bool FUtilityEditorProfileJson::ApplyTo(UNexusUtilityProfile& Asset) const
{
	if (!Candidate)
	{
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("ImportTransaction", "Import Utility Profile JSON"));
	Asset.Modify();
	Asset.PreEditChange(nullptr);
	for (const FProperty* Property : ProfileProperties())
	{
		Property->CopyCompleteValue(Property->ContainerPtrToValuePtr<void>(&Asset), Property->ContainerPtrToValuePtr<void>(Candidate.Get()));
	}
	FPropertyChangedEvent Event(nullptr, EPropertyChangeType::ValueSet);
	Asset.PostEditChangeProperty(Event);
	Asset.MarkPackageDirty();
	return true;
}
}

#undef LOCTEXT_NAMESPACE
