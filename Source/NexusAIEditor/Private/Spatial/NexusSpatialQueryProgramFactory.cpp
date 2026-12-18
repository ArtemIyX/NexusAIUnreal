#include "NexusSpatialQueryProgramFactory.h"
#include "NexusAIAssetCategory.h"
#include "AssetToolsModule.h"
#include "Misc/FeedbackContext.h"
#include "Serialization/Archive.h"
#include "Spatial/NexusSpatialQueryProgram.h"

#include <array>

using namespace Nexus::Spatial;

UNexusSpatialQueryProgramFactory::UNexusSpatialQueryProgramFactory()
{
	SupportedClass = UNexusSpatialQueryProgram::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

FText UNexusSpatialQueryProgramFactory::GetDisplayName() const
{
	return NSLOCTEXT("NexusSpatial", "SpatialQueryProgramAssetType", "Custom Spatial Query");
}

uint32 UNexusSpatialQueryProgramFactory::GetMenuCategories() const
{
	const FName Category = GetNexusAIAssetCategories()[0].GetCategory();
	return FAssetToolsModule::GetModule().Get().FindAdvancedAssetCategory(Category);
}

UObject* UNexusSpatialQueryProgramFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
	UObject*, FFeedbackContext* Warn)
{
	if (!Class || !Class->IsChildOf(SupportedClass))
	{
		return nullptr;
	}
	UNexusSpatialQueryProgram* Asset = NewObject<UNexusSpatialQueryProgram>(Parent, Class, Name, Flags | RF_Transactional);
	Asset->Inputs = {{1, TEXT("Origin"), ENexusSpatialProgramInputKind::Point},
		{2, TEXT("Objective"), ENexusSpatialProgramInputKind::Point}};
	FNexusSpatialProgramBranch& Branch = Asset->Branches.AddDefaulted_GetRef();
	Branch.Label = TEXT("Rank nearby points");

	FNexusSpatialProgramStage Ring;
	Ring.Id = 1;
	Ring.Label = TEXT("Ring around origin");
	Ring.Kind = ENexusSpatialProgramStageKind::GenerateRing;
	Ring.InputId = 1;
	Ring.Distance = 5.0;
	Branch.Stages.Add(Ring);

	FNexusSpatialProgramStage Measure;
	Measure.Id = 2;
	Measure.Label = TEXT("Distance to objective");
	Measure.Kind = ENexusSpatialProgramStageKind::MeasureDistance;
	Measure.InputId = 2;
	Branch.Stages.Add(Measure);

	FNexusSpatialProgramStage Score;
	Score.Id = 3;
	Score.Label = TEXT("Prefer closer points");
	Score.Kind = ENexusSpatialProgramStageKind::Score;
	Score.Maximum = 25.0;
	Score.bPreferLowerValues = true;
	Branch.Stages.Add(Score);
	FText MigrationError;
	if (!Asset->EnsureAuthoringGraph(MigrationError) && Warn)
	{
		Warn->Logf(TEXT("Could not initialize the Custom Spatial Query graph: %s"), *MigrationError.ToString());
	}
	return Asset;
}

UNexusSpatialQueryProgramExporter::UNexusSpatialQueryProgramExporter()
{
	SupportedClass = UNexusSpatialQueryProgram::StaticClass();
	bText = false;
	FormatExtension.Add(TEXT("nspq"));
	FormatDescription.Add(TEXT("Nexus Cooked Spatial Query Program"));
}

bool UNexusSpatialQueryProgramExporter::ExportBinary(UObject* Object, const TCHAR*, FArchive& Ar, FFeedbackContext* Warn,
	int32, uint32)
{
	const UNexusSpatialQueryProgram* Asset = Cast<UNexusSpatialQueryProgram>(Object);
	if (!Asset)
	{
		return false;
	}
	FSpatialProgramLease Candidate;
	if (const FSpatialProgramDiagnostic Diagnostic = Asset->CookAuthoring(Candidate); Diagnostic.Status != ESpatialStatus::Ready)
	{
		if (Warn)
		{
			Warn->Logf(TEXT("%s cannot export its spatial query program (status %u, stage ID %u)."),
				*Asset->GetPathName(), static_cast<unsigned>(Diagnostic.Status), Diagnostic.StageId);
		}
		return false;
	}
	const auto Bytes = Candidate->GetBytes();
	if (Bytes.empty() || Bytes.size() > FSpatialProgramLimits::MaxBytes)
	{
		return false;
	}
	std::array<std::byte, FSpatialProgramLimits::MaxBytes> Copy;
	FMemory::Memcpy(Copy.data(), Bytes.data(), Bytes.size());
	Ar.Serialize(Copy.data(), Bytes.size());
	return !Ar.IsError();
}
