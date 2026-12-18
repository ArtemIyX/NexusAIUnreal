#include "Spatial/SpatialProgramEditorJson.h"

#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "Spatial/SpatialProgramEditorModel.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "NexusSpatialProgramJson"

namespace Nexus::Spatial::Editor
{
namespace
{
constexpr TCHAR Format[] = TEXT("NexusAI.SpatialQueryProgram");
constexpr TCHAR FormatKey[] = TEXT("format");
constexpr TCHAR VersionKey[] = TEXT("schemaVersion");
constexpr int32 MaxNesting = 24;
constexpr int32 MaxSavedCases = 16;
constexpr double MaxExactJsonInteger = 9007199254740991.0;
using FLimits = FSpatialProgramLimits;

// Parse into ordinary editor authoring data, before constructing a candidate UObject.
struct FAuthoring
{
	int64 QueryId = 1;
	int64 Revision = 1;
	TArray<FNexusSpatialProgramInput> Inputs;
	TArray<FNexusSpatialProgramBranch> Branches;
	FNexusSpatialQueryGraph AuthoringGraph;
	int32 CandidateLimit = 128;
	int32 ResultLimit = 3;
	int32 RayLimit = 128;
	int32 SearchNodeLimit = 2048;
	TArray<FNexusSpatialProgramTestCase> TestCases;
};

template<typename T, typename TVisitor>
bool VisitAuthoring(T& Asset, TVisitor&& Visit)
{
	return Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, QueryId), Asset.QueryId)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Revision), Asset.Revision)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Inputs), Asset.Inputs)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, Branches), Asset.Branches)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph), Asset.AuthoringGraph)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, CandidateLimit), Asset.CandidateLimit)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, ResultLimit), Asset.ResultLimit)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, RayLimit), Asset.RayLimit)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, SearchNodeLimit), Asset.SearchNodeLimit)
		&& Visit(GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, TestCases), Asset.TestCases);
}

FString Key(const FProperty& Property)
{
	return FJsonObjectConverter::StandardizeCase(Property.GetAuthoredName());
}

int32 ArrayLimit(FName Property)
{
	if (Property == TEXT("Inputs")) { return static_cast<int32>(FLimits::MaxInputs); }
	if (Property == TEXT("Branches")) { return static_cast<int32>(FLimits::MaxBranches); }
	if (Property == TEXT("Stages")) { return static_cast<int32>(FLimits::MaxStages); }
	if (Property == TEXT("Nodes")) { return static_cast<int32>(4 * FLimits::MaxStages); }
	if (Property == TEXT("Links")) { return static_cast<int32>(6 * FLimits::MaxStages); }
	if (Property == TEXT("Points")) { return static_cast<int32>(FLimits::MaxPointSet); }
	if (Property == TEXT("TestCases")) { return MaxSavedCases; }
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
		if (Struct->Struct == TBaseStructure<FGuid>::Get())
		{
			return MakeShared<FJsonValueString>(static_cast<const FGuid*>(Data)->ToString(EGuidFormats::DigitsWithHyphensLower));
		}
		return EncodeStruct(*Struct->Struct, Data);
	}
	if (const FInt64Property* Integer = CastField<FInt64Property>(&Property))
	{
		// JSON numeric tokens are interpreted as doubles by many readers.
		return MakeShared<FJsonValueString>(LexToString(Integer->GetPropertyValue(Data)));
	}
	if (const FNumericProperty* Number = CastField<FNumericProperty>(&Property);
		Number && Number->IsFloatingPoint() && !FMath::IsFinite(Number->GetFloatingPointPropertyValue(Data)))
	{
		return {};
	}
	if (CastField<FObjectPropertyBase>(&Property))
	{
		return {};
	}
	return FJsonObjectConverter::UPropertyToJsonValue(&Property, Data, 0, 0, nullptr, nullptr);
}

struct FJsonProblem
{
	FText Message;
	FString Path;
	bool bLegacySchema = false;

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
		if (Problem.bLegacySchema && &Type == FNexusSpatialGraphNode::StaticStruct() &&
			(It->GetFName() == GET_MEMBER_NAME_CHECKED(FNexusSpatialGraphNode, OutputName) ||
				It->GetFName() == GET_MEMBER_NAME_CHECKED(FNexusSpatialGraphNode, ScalarMode)))
		{
			// These fields did not exist in schema v1; retain their migration defaults.
			continue;
		}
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

bool DecodeInt64(const FJsonValue& Value, int64& Out)
{
	if (Value.Type == EJson::String)
	{
		FString String;
		return Value.TryGetString(String) && String.Len() <= 20 && LexTryParseString(Out, *String) && String == LexToString(Out);
	}
	double Number = 0.0;
	if (Value.Type != EJson::Number || !Value.TryGetNumber(Number) || !FMath::IsFinite(Number)
		|| FMath::Abs(Number) > MaxExactJsonInteger || Number != FMath::TruncToDouble(Number))
	{
		return false;
	}
	Out = static_cast<int64>(Number);
	return true;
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
		if (Value->Type != EJson::Array || !Value->TryGetArray(Items) || !Items)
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
			if (!DecodeProperty((*Items)[Index], *Array->Inner, Elements.GetRawPtr(Index), FString::Printf(TEXT("%s[%d]"), *Path, Index), Problem))
			{
				return false;
			}
		}
		return true;
	}
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Property))
	{
		if (Struct->Struct == TBaseStructure<FGuid>::Get())
		{
			FString Guid;
			return (Value->Type == EJson::String && Value->TryGetString(Guid)
				&& FGuid::ParseExact(Guid, EGuidFormats::DigitsWithHyphens, *static_cast<FGuid*>(Data)))
				|| Problem.Fail(Path, LOCTEXT("ExpectedGuid", "Use a GUID in hyphenated format."));
		}
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (Value->Type != EJson::Object || !Value->TryGetObject(Object) || !Object || !*Object)
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedObject", "Use a JSON object here."));
		}
		return DecodeStruct(**Object, *Struct->Struct, Data, Path, Problem);
	}
	if (const FInt64Property* Integer = CastField<FInt64Property>(&Property))
	{
		int64 Parsed = 0;
		if (!DecodeInt64(*Value, Parsed))
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedInt64", "Use a decimal integer string, or a whole number within the exact JSON integer range."));
		}
		Integer->SetPropertyValue(Data, Parsed);
		return true;
	}
	const FNumericProperty* Number = CastField<FNumericProperty>(&Property);
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property))
	{
		FString Name;
		const UEnum* Enum = EnumProperty->GetEnum();
		if (Value->Type == EJson::String && Value->TryGetString(Name) && Enum && !Name.EndsWith(TEXT("_MAX")))
		{
			for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
			{
				const int64 Integer = Enum->GetValueByIndex(Index);
				if (Name == Enum->GetAuthoredNameStringByValue(Integer))
				{
					EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(Data, Integer);
					return true;
				}
			}
		}
		return Problem.Fail(Path, LOCTEXT("ExpectedEnum", "Use the name of a supported value."));
	}
	else if (Number)
	{
		double Numeric = 0.0;
		if (Value->Type != EJson::Number || !Value->TryGetNumber(Numeric) || !FMath::IsFinite(Numeric)
			|| (Number->IsInteger() && (Numeric < MIN_int32 || Numeric > MAX_int32 || Numeric != FMath::TruncToDouble(Numeric)))
			|| (CastField<FFloatProperty>(&Property) && FMath::Abs(Numeric) > MAX_flt))
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedNumber", "Use a finite number in the supported range."));
		}
	}
	else if (CastField<FBoolProperty>(&Property))
	{
		if (Value->Type != EJson::Boolean)
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedBoolean", "Use true or false here."));
		}
	}
	else if (CastField<FNameProperty>(&Property))
	{
		FString Name;
		if (Value->Type != EJson::String || !Value->TryGetString(Name) || Name.Len() >= NAME_SIZE || FCString::Strlen(*Name) != Name.Len())
		{
			return Problem.Fail(Path, LOCTEXT("ExpectedName", "Use a supported name within the editor name length limit."));
		}
	}
	else
	{
		return Problem.Fail(Path, LOCTEXT("UnsupportedField", "This property type is unsupported."));
	}
	FText ConversionError;
	return FJsonObjectConverter::JsonValueToUProperty(Value, &Property, Data, 0, 0, true, &ConversionError)
		|| Problem.Fail(Path, ConversionError.IsEmpty() ? LOCTEXT("InvalidValue", "This value is invalid.") : MoveTemp(ConversionError));
}

bool WithinNestingLimit(const FString& Json)
{
	int32 Depth = 0;
	bool bInString = false;
	bool bEscaped = false;
	for (const TCHAR Character : Json)
	{
		if (bInString)
		{
			if (bEscaped) { bEscaped = false; }
			else if (Character == TEXT('\\')) { bEscaped = true; }
			else if (Character == TEXT('"')) { bInString = false; }
		}
		else if (Character == TEXT('"')) { bInString = true; }
		else if (Character == TEXT('{') || Character == TEXT('['))
		{
			if (++Depth > MaxNesting) { return false; }
		}
		else if (Character == TEXT('}') || Character == TEXT(']'))
		{
			if (Depth == 0)
			{
				return false;
			}
			--Depth;
		}
	}
	return true;
}

template<typename T>
void CopyAuthoring(const T& Source, UNexusSpatialQueryProgram& Destination)
{
	Destination.QueryId = Source.QueryId;
	Destination.Revision = Source.Revision;
	Destination.Inputs = Source.Inputs;
	Destination.Branches = Source.Branches;
	Destination.AuthoringGraph = Source.AuthoringGraph;
	Destination.CandidateLimit = Source.CandidateLimit;
	Destination.ResultLimit = Source.ResultLimit;
	Destination.RayLimit = Source.RayLimit;
	Destination.SearchNodeLimit = Source.SearchNodeLimit;
	Destination.TestCases = Source.TestCases;
}

bool ValidateFixtures(const FAuthoring& Asset, FJsonProblem& Problem)
{
	for (int32 Index = 0; Index < Asset.TestCases.Num(); ++Index)
	{
		const FNexusSpatialProgramTestCase& Fixture = Asset.TestCases[Index];
		const FString Path = FString::Printf(TEXT("$.testCases[%d]"), Index);
		if (Fixture.Tolerance < 0.0)
		{
			return Problem.Fail(Path + TEXT(".tolerance"), LOCTEXT("NegativeTolerance", "Fixture tolerance cannot be negative."));
		}
		if (Fixture.Inputs.Num() != Asset.Inputs.Num())
		{
			return Problem.Fail(Path + TEXT(".inputs"), LOCTEXT("FixtureBindings", "Provide exactly one binding for each declared context input."));
		}
		TSet<int64> Seen;
		for (int32 BindingIndex = 0; BindingIndex < Fixture.Inputs.Num(); ++BindingIndex)
		{
			const FNexusSpatialProgramTestInput& Binding = Fixture.Inputs[BindingIndex];
			const FNexusSpatialProgramInput* Input = Asset.Inputs.FindByPredicate([&Binding](const FNexusSpatialProgramInput& Entry)
			{
				return Entry.Id == Binding.InputId && Entry.Kind == Binding.Kind;
			});
			if (!Input || Seen.Contains(Binding.InputId))
			{
				return Problem.Fail(FString::Printf(TEXT("%s.inputs[%d]"), *Path, BindingIndex),
					LOCTEXT("FixtureInput", "This binding must match a unique declared context input ID and type."));
			}
			Seen.Add(Binding.InputId);
		}
	}
	return true;
}

}

FText FSpatialProgramEditorJson::Encode(const UNexusSpatialQueryProgram& Asset, FString& OutJson)
{
	const TSharedRef<FJsonObject> Document = MakeShared<FJsonObject>();
	Document->SetStringField(FormatKey, Format);
	Document->SetNumberField(VersionKey, CurrentVersion);
	FNexusSpatialQueryGraph Graph;
	if (Asset.AuthoringGraph.Nodes.Num() > ArrayLimit(TEXT("Nodes")) ||
		Asset.AuthoringGraph.Links.Num() > ArrayLimit(TEXT("Links")))
	{
		return LOCTEXT("ExportGraphLimit", "The graph exceeds its node or connection limit.");
	}
	Graph = Asset.AuthoringGraph;
	NormalizeSpatialGraphAuthoringMetadata(Graph);
	FText Error;
	if (!VisitAuthoring(Asset, [&](FName Name, const auto& Data)
	{
		FProperty* Property = FindFProperty<FProperty>(UNexusSpatialQueryProgram::StaticClass(), Name);
		const void* EncodeData = Name == GET_MEMBER_NAME_CHECKED(UNexusSpatialQueryProgram, AuthoringGraph)
			? static_cast<const void*>(&Graph) : static_cast<const void*>(&Data);
		TSharedPtr<FJsonValue> Value = Property ? EncodeProperty(*Property, EncodeData) : nullptr;
		if (!Value)
		{
			Error = FText::Format(LOCTEXT("ExportValue", "Cannot export {0}. Check its values and entry limits."), FText::FromName(Name));
			return false;
		}
		Document->SetField(Key(*Property), MoveTemp(Value));
		return true;
	}))
	{
		return Error;
	}
	FString Json;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
	if (!FJsonSerializer::Serialize(Document, Writer) || FTCHARToUTF8_Convert::ConvertedLength(*Json, Json.Len()) > MaxFileBytes)
	{
		return LOCTEXT("ExportSize", "The JSON could not be written within the 16 MiB limit.");
	}
	OutJson = MoveTemp(Json);
	return FText::GetEmpty();
}

FSpatialProgramEditorJson FSpatialProgramEditorJson::Decode(const FString& Json)
{
	FSpatialProgramEditorJson Review;
	if (Json.Len() > MaxFileBytes || FTCHARToUTF8_Convert::ConvertedLength(*Json, Json.Len()) > MaxFileBytes || !WithinNestingLimit(Json))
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
		Review.Error = LOCTEXT("WrongFormat", "Select a NexusAI Custom Spatial Query JSON file.");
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
	constexpr int32 LegacyVersion = 1;
	if (Review.SourceVersion != LegacyVersion && Review.SourceVersion != CurrentVersion)
	{
		Review.Error = FText::Format(LOCTEXT("UnsupportedVersion", "The file uses schema v{0}. This editor supports schemas v1 and v{1}."), FText::AsNumber(Review.SourceVersion), FText::AsNumber(CurrentVersion));
		Review.ErrorPath = TEXT("$.schemaVersion");
		return Review;
	}

	FAuthoring Source;
	FJsonProblem Problem;
	Problem.bLegacySchema = Review.SourceVersion == LegacyVersion;
	int32 FieldCount = 2;
	const bool bDecoded = VisitAuthoring(Source, [&](FName Name, auto& Data)
	{
		++FieldCount;
		FProperty* Property = FindFProperty<FProperty>(UNexusSpatialQueryProgram::StaticClass(), Name);
		if (!Property)
		{
			return Problem.Fail(TEXT("$"), LOCTEXT("MissingReflection", "The editor cannot read a required authoring property."));
		}
		const FString Field = Key(*Property);
		return DecodeProperty(Document->TryGetField(Field), *Property, &Data, TEXT("$.") + Field, Problem);
	});
	if (!bDecoded || FieldCount != Document->Values.Num())
	{
		Review.Error = bDecoded ? LOCTEXT("ExtraDocumentFields", "Remove unrecognized fields from the JSON document.") : MoveTemp(Problem.Message);
		Review.ErrorPath = bDecoded ? TEXT("$") : MoveTemp(Problem.Path);
		return Review;
	}
	if (Source.AuthoringGraph.Version < 0 || Source.AuthoringGraph.Version > FNexusSpatialQueryGraph::CurrentVersion
		|| Source.AuthoringGraph.LayoutVersion < 0 || Source.AuthoringGraph.LayoutVersion > FNexusSpatialQueryGraph::CurrentLayoutVersion)
	{
		Review.Error = LOCTEXT("UnsupportedGraph", "The authoring graph or layout version is unsupported.");
		Review.ErrorPath = TEXT("$.authoringGraph");
		return Review;
	}
	if ((Source.AuthoringGraph.Version == 0 && (!Source.AuthoringGraph.Nodes.IsEmpty() || !Source.AuthoringGraph.Links.IsEmpty()))
		|| (Source.AuthoringGraph.Version != 0 && !Source.Branches.IsEmpty()))
	{
		Review.Error = LOCTEXT("AmbiguousAuthoring", "The document combines incompatible graph and legacy stage data.");
		Review.ErrorPath = TEXT("$.authoringGraph");
		return Review;
	}
	constexpr int32 MaxLayoutCoordinate = 1000000;
	constexpr int32 MaxLayoutSize = 100000;
	if (Source.QueryId <= 0 || Source.Revision <= 0 || Source.CandidateLimit <= 0 || Source.CandidateLimit > static_cast<int32>(FLimits::MaxCandidates)
		|| Source.ResultLimit <= 0 || Source.ResultLimit > static_cast<int32>(FLimits::MaxResults)
		|| Source.RayLimit <= 0 || Source.RayLimit > static_cast<int32>(FLimits::MaxRays)
		|| Source.SearchNodeLimit <= 0 || Source.SearchNodeLimit > static_cast<int32>(FLimits::MaxSearchNodes))
	{
		Review.Error = LOCTEXT("ProgramBounds", "Query ID, revision or execution budgets are outside their supported ranges.");
		Review.ErrorPath = TEXT("$");
		return Review;
	}
	for (int32 Index = 0; Index < Source.AuthoringGraph.Nodes.Num(); ++Index)
	{
		const FNexusSpatialGraphNode& Node = Source.AuthoringGraph.Nodes[Index];
		if (!Problem.bLegacySchema)
		{
			if (IsSpatialGraphMeasurement(Node) && Node.OutputName.IsNone())
			{
				Review.Error = LOCTEXT("ImportOutputNameRequired", "A measurement needs an output name.");
				Review.ErrorPath = FString::Printf(TEXT("$.authoringGraph.nodes[%d].outputName"), Index);
				return Review;
			}
			if (IsSpatialGraphScalarStage(Node) && Node.ScalarMode == ENexusSpatialScalarBindingMode::Legacy)
			{
				Review.Error = LOCTEXT("ImportScalarModeRequired", "Choose Constant, Input, or Constant + Input for this parameter.");
				Review.ErrorPath = FString::Printf(TEXT("$.authoringGraph.nodes[%d].scalarMode"), Index);
				return Review;
			}
		}
		if (Node.Position.X < -MaxLayoutCoordinate || Node.Position.X > MaxLayoutCoordinate
			|| Node.Position.Y < -MaxLayoutCoordinate || Node.Position.Y > MaxLayoutCoordinate
			|| Node.Size.X <= 0 || Node.Size.X > MaxLayoutSize || Node.Size.Y <= 0 || Node.Size.Y > MaxLayoutSize)
		{
			Review.Error = LOCTEXT("LayoutBounds", "Node position or size is outside the supported graph layout range.");
			Review.ErrorPath = FString::Printf(TEXT("$.authoringGraph.nodes[%d]"), Index);
			return Review;
		}
	}
	if (!ValidateFixtures(Source, Problem))
	{
		Review.Error = MoveTemp(Problem.Message);
		Review.ErrorPath = MoveTemp(Problem.Path);
		return Review;
	}
	TStrongObjectPtr<UNexusSpatialQueryProgram> Candidate(NewObject<UNexusSpatialQueryProgram>(GetTransientPackage()));
	CopyAuthoring(Source, *Candidate);
	if (Candidate->AuthoringGraph.Version == 0)
	{
		if (!Candidate->EnsureAuthoringGraph(Review.Error))
		{
			Review.ErrorPath = TEXT("$.branches");
			return Review;
		}
		Review.Warnings.Add(LOCTEXT("LegacyAuthoring", "Legacy ordered branches were converted into the current graph representation."));
	}
	if (Problem.bLegacySchema)
	{
		NormalizeSpatialGraphAuthoringMetadata(Candidate->AuthoringGraph);
		Review.Warnings.Add(LOCTEXT("LegacyNamedBindings", "Schema v1 bindings were migrated to named measurement outputs and scalar parameter modes."));
	}
	if (Candidate->AuthoringGraph.LayoutVersion == 0)
	{
		LayoutSpatialGraphVertically(Candidate->AuthoringGraph);
		Review.Warnings.Add(LOCTEXT("LegacyLayout", "The older graph layout was converted to vertical arrangement."));
	}
	const TArray<FProgramIssue> Issues = ValidateProgram(*Candidate);
	if (!Issues.IsEmpty())
	{
		const FProgramIssue& Issue = Issues[0];
		Review.Error = Issue.Message;
		Review.ErrorPath = Issue.GraphNodeId.IsValid()
			? FString::Printf(TEXT("$.authoringGraph.nodes (node %s)"), *Issue.GraphNodeId.ToString())
			: TEXT("$");
		return Review;
	}
	if (Candidate->RecookAuthoring().Status != ESpatialStatus::Ready)
	{
		Review.Error = LOCTEXT("CookFailed", "The query could not be cooked into a valid runtime revision.");
		Review.ErrorPath = TEXT("$.authoringGraph");
		return Review;
	}
	if (!Candidate->TestCases.IsEmpty())
	{
		Review.Warnings.Add(LOCTEXT("FixturesUnchecked", "Fixture bindings were checked. Test expectations have not been executed."));
	}
	Review.Candidate = MoveTemp(Candidate);
	return Review;
}

bool FSpatialProgramEditorJson::ApplyTo(UNexusSpatialQueryProgram& Asset) const
{
	if (!Candidate)
	{
		return false;
	}
	const FSpatialProgramLease Revision = Candidate->AcquireRevision();
	if (!Revision)
	{
		return false;
	}
	const auto Bytes = Revision->GetBytes();
	FScopedTransaction Transaction(LOCTEXT("ImportTransaction", "Import Custom Spatial Query JSON"));
	Asset.Modify(false);
	// Installation is fallible and preserves the previous revision on failure.
	if (Asset.InstallCooked({reinterpret_cast<const uint8*>(Bytes.data()), static_cast<int32>(Bytes.size())}).Status != ESpatialStatus::Ready)
	{
		Transaction.Cancel();
		return false;
	}
	Asset.PreEditChange(nullptr);
	CopyAuthoring(*Candidate, Asset);
	Asset.TestResults.Reset();
	FPropertyChangedEvent Event(nullptr, EPropertyChangeType::ValueSet);
	Asset.PostEditChangeProperty(Event);
	Asset.MarkPackageDirty();
	return true;
}
}

#undef LOCTEXT_NAMESPACE
