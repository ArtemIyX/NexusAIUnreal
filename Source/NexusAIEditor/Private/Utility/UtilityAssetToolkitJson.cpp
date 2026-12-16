#include "UtilityAssetToolkit.h"
#include "UtilityEditorStyle.h"
#include "Utility/UtilityEditorProfileJson.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IDesktopPlatform.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexusUtilityJsonEditor"

namespace Nexus::Utility
{
namespace
{
constexpr TCHAR DialogSettings[] = TEXT("NexusAI.UtilityProfile.JsonDialogs");
constexpr TCHAR ImportFolder[] = TEXT("LastImportFolder");
constexpr TCHAR ExportFolder[] = TEXT("LastExportFolder");

FString ChooseJsonFile(IDesktopPlatform& Desktop, const TSharedPtr<SWidget>& Parent, bool bExport, const FString& DefaultName = {})
{
	const TCHAR* Setting = bExport ? ExportFolder : ImportFolder;
	FString Directory;
	GConfig->GetString(DialogSettings, Setting, Directory, GEditorPerProjectIni);
	if (Directory.IsEmpty() || !IFileManager::Get().DirectoryExists(*Directory))
	{
		Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	}
	const void* WindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(Parent);
	const FString Filter = LOCTEXT("JsonFilter", "JSON files (*.json)|*.json").ToString();
	TArray<FString> Files;
	const bool bSelected = bExport
		? Desktop.SaveFileDialog(WindowHandle, LOCTEXT("SaveJsonDialog", "Export Utility Profile JSON").ToString(),
			Directory, DefaultName, Filter, EFileDialogFlags::None, Files)
		: Desktop.OpenFileDialog(WindowHandle, LOCTEXT("OpenJsonDialog", "Import Utility Profile JSON").ToString(),
			Directory, FString{}, Filter, EFileDialogFlags::None, Files);
	if (!bSelected || Files.IsEmpty() || Files[0].IsEmpty())
	{
		return {};
	}
	FString File = FPaths::ConvertRelativePathToFull(Files[0]);
	GConfig->SetString(DialogSettings, Setting, *FPaths::GetPath(File), GEditorPerProjectIni);
	GConfig->Flush(false, GEditorPerProjectIni);
	return File;
}

FText ReadJsonFile(const FString& File, FString& OutJson)
{
	if (!FPaths::GetExtension(File).Equals(TEXT("json"), ESearchCase::IgnoreCase))
	{
		return LOCTEXT("NotJsonExtension", "Choose a file with a .json extension.");
	}
	const TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*File, FILEREAD_Silent));
	if (!Reader)
	{
		return LOCTEXT("CannotOpenJson", "The selected file could not be opened. Check that it exists and is readable.");
	}
	if (Reader->TotalSize() > FUtilityEditorProfileJson::MaxFileBytes)
	{
		return LOCTEXT("ImportSize", "The selected file exceeds the 64 MiB import limit.");
	}
	return FFileHelper::LoadFileToString(OutJson, *Reader) && !Reader->IsError()
		? FText::GetEmpty() : LOCTEXT("CannotReadJson", "The selected file could not be read.");
}

FText WriteJsonFile(const FString& File, const FString& Json)
{
	const FString Directory = FPaths::GetPath(File);
	const FString TemporaryFile = FPaths::CreateTempFilename(*Directory, TEXT("NexusUtility-"), TEXT(".tmp"));
	IFileManager& Files = IFileManager::Get();
	const FText WriteError = LOCTEXT("ExportWriteFailed", "Could not save the JSON. Check the destination and write permissions.");
	if (!FFileHelper::SaveStringToFile(Json, *TemporaryFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Files.Delete(*TemporaryFile, false, false, true);
		return WriteError;
	}

	FString Backup;
	if (Files.FileExists(*File))
	{
		// IFileManager's replace move can remove the destination before a failed rename.
		Backup = FPaths::CreateTempFilename(*Directory, TEXT("NexusUtility-"), TEXT(".bak"));
		if (Files.Copy(*Backup, *File, false) != COPY_OK)
		{
			Files.Delete(*TemporaryFile, false, false, true);
			Files.Delete(*Backup, false, false, true);
			return LOCTEXT("ExportBackupFailed", "Could not safeguard the existing JSON. The file was left unchanged.");
		}
	}
	const bool bWritten = Files.Move(*File, *TemporaryFile, true, false, false, true);
	if (!bWritten)
	{
		Files.Delete(*TemporaryFile, false, false, true);
		if (!Backup.IsEmpty() && !Files.FileExists(*File) && !Files.Move(*File, *Backup, false, false, false, true))
		{
			return FText::Format(LOCTEXT("ExportBackupKept", "Could not replace the JSON. Its previous contents are backed up at {0}."),
				FText::FromString(Backup));
		}
	}
	if (!Backup.IsEmpty())
	{
		Files.Delete(*Backup, false, false, true);
	}
	return bWritten ? FText::GetEmpty() : WriteError;
}

template <typename Item>
int32 CountRemoved(const TArray<Item>& Current, const TArray<Item>& Incoming)
{
	TSet<int32> IncomingIds;
	IncomingIds.Reserve(Incoming.Num());
	for (const Item& Entry : Incoming)
	{
		IncomingIds.Add(Entry.Id);
	}
	int32 Count = 0;
	for (const Item& Entry : Current)
	{
		if (IncomingIds.Remove(Entry.Id) == 0)
		{
			++Count;
		}
	}
	return Count;
}

void AddChangeRow(SGridPanel& Grid, int32 Row, const FText& Label, int32 Current, int32 Incoming, int32 Removed)
{
	const FText Values[] = {Label, FText::AsNumber(Current), FText::AsNumber(Incoming), FText::AsNumber(Removed)};
	for (int32 Column = 0; Column < UE_ARRAY_COUNT(Values); ++Column)
	{
		Grid.AddSlot(Column, Row).Padding(10.0F, 4.0F).HAlign(Column == 0 ? HAlign_Left : HAlign_Right)
		[
			SNew(STextBlock).Text(Values[Column])
			.ColorAndOpacity(FUtilityEditorStyle::Color(Column == 3 && Removed > 0 ? TEXT("Warning") : TEXT("Text")))
		];
	}
}

TSharedRef<SWidget> MakeChanges(const UNexusUtilityProfile& Asset, const UNexusUtilityProfile& Candidate)
{
	const TSharedRef<SGridPanel> Grid = SNew(SGridPanel).FillColumn(0, 1.0F).FillColumn(1, 0.65F)
		.FillColumn(2, 0.65F).FillColumn(3, 0.65F);
	const FText Headers[] = {LOCTEXT("Entries", "Entries"), LOCTEXT("Current", "Current"),
		LOCTEXT("Incoming", "Incoming"), LOCTEXT("Removed", "Removed")};
	for (int32 Column = 0; Column < UE_ARRAY_COUNT(Headers); ++Column)
	{
		Grid->AddSlot(Column, 0).Padding(10.0F, 6.0F).HAlign(Column == 0 ? HAlign_Left : HAlign_Right)
		[
			SNew(STextBlock).Text(Headers[Column]).ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
		];
	}
	AddChangeRow(*Grid, 1, LOCTEXT("Facts", "Facts"), Asset.Facts.Num(), Candidate.Facts.Num(), CountRemoved(Asset.Facts, Candidate.Facts));
	AddChangeRow(*Grid, 2, LOCTEXT("Buckets", "Buckets"), Asset.Buckets.Num(), Candidate.Buckets.Num(), CountRemoved(Asset.Buckets, Candidate.Buckets));
	AddChangeRow(*Grid, 3, LOCTEXT("Options", "Options"), Asset.Options.Num(), Candidate.Options.Num(), CountRemoved(Asset.Options, Candidate.Options));

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 7.0F)
		[
			SNew(STextBlock).Text(LOCTEXT("Changes", "Changes to this asset")).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Field")))[Grid]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 7.0F, 0.0F, 0.0F)
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			.Text(LOCTEXT("ReplaceSummary", "Import replaces this asset’s profile settings, facts, buckets and options. You can undo it in one step."))
		];
}

TSharedRef<SWidget> MakeLocation(const FText& Caption, const FText& Name, const FText& Location)
{
	return SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Field"))).Padding(10.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(Caption).ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 3.0F, 0.0F, 3.0F)
			[
				SNew(STextBlock).Text(Name).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText(Name)
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(Location).ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText(Location)
			]
		];
}

class SUtilityJsonReviewWindow final : public SWindow
{
public:
	FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
	{
		if (Event.GetKey() == EKeys::Escape)
		{
			RequestDestroyWindow();
			return FReply::Handled();
		}
		return SWindow::OnPreviewKeyDown(Geometry, Event);
	}
};

struct FReviewChoice
{
	FString NextFile;
	bool bApply = false;
};

FReviewChoice ShowReview(IDesktopPlatform& Desktop, const TSharedPtr<SWidget>& Parent, const FString& File,
	const UNexusUtilityProfile& Asset, const FUtilityEditorProfileJson& Review, const FText& ReadError)
{
	const UNexusUtilityProfile* Candidate = Review.GetCandidate();
	const int32 Version = Review.GetSourceVersion();
	const bool bBlocked = !Candidate;
	const bool bUpgrade = !bBlocked && Version != FUtilityEditorProfileJson::CurrentVersion;
	const FText Summary = bBlocked ? LOCTEXT("Blocked", "Import blocked")
		: bUpgrade ? LOCTEXT("Upgradable", "Older schema · Ready after upgrade") : LOCTEXT("Ready", "Ready to import");
	const FText Detail = bBlocked ? (ReadError.IsEmpty() ? Review.GetError() : ReadError)
		: bUpgrade ? FText::Format(LOCTEXT("UpgradeDetail", "This file passed validation after conversion from v{0} to v{1}."),
			FText::AsNumber(Version), FText::AsNumber(FUtilityEditorProfileJson::CurrentVersion))
		: LOCTEXT("ReadyDetail", "The file passed schema and Utility Profile validation.");
	const FName Surface = bBlocked ? TEXT("ValidationPanel") : bUpgrade ? TEXT("ImportWarningPanel") : TEXT("SuccessPanel");
	const FName Tone = bBlocked ? TEXT("Error") : bUpgrade ? TEXT("Warning") : TEXT("Success");

	FReviewChoice Choice;
	const TSharedRef<SWindow> Window = SNew(SUtilityJsonReviewWindow)
		.Title(LOCTEXT("ReviewTitle", "Review Utility Profile import"))
		.ClientSize(FVector2D(690.0, 460.0)).MinWidth(480.0).MinHeight(300.0)
		.SupportsMaximize(false).SupportsMinimize(false);
	const TWeakPtr<SWindow> WeakWindow = Window;
	const TSharedRef<SVerticalBox> ReviewBody = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.25F).Padding(0.0F, 0.0F, 1.0F, 0.0F)
			[
				MakeLocation(LOCTEXT("SelectedFile", "Selected JSON"), FText::FromString(FPaths::GetCleanFilename(File)),
					FText::FromString(FPaths::GetPath(File)))
			]
			+ SHorizontalBox::Slot().FillWidth(1.0F)
			[
				MakeLocation(LOCTEXT("ImportTarget", "Import into"), FText::FromString(Asset.GetName()), FText::FromString(Asset.GetPathName()))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 13.0F, 0.0F, 0.0F)
		[
			SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(Surface)).Padding(11.0F)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0F)
					[
						SNew(STextBlock).Text(Summary).ColorAndOpacity(FUtilityEditorStyle::Color(Tone))
						.Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(STextBlock).ColorAndOpacity(FUtilityEditorStyle::Color(Tone))
						.Text(Version > 0 ? FText::Format(LOCTEXT("VersionLabel", "Schema v{0}"), FText::AsNumber(Version)) : FText::GetEmpty())
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 4.0F, 0.0F, 0.0F)
				[
					SNew(STextBlock).Text(Detail).AutoWrapText(true)
				]
			]
		];

	if (Candidate)
	{
		ReviewBody->AddSlot().AutoHeight().Padding(0.0F, 14.0F, 0.0F, 0.0F)[MakeChanges(Asset, *Candidate)];
	}
	if (bUpgrade || !Review.GetErrorPath().IsEmpty())
	{
		ReviewBody->AddSlot().AutoHeight().Padding(0.0F, 14.0F, 0.0F, 0.0F)
		[
			SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Field"))).Padding(10.0F)
			[
				SNew(STextBlock).AutoWrapText(true).Text(bUpgrade
					? LOCTEXT("MigrationDetails", "Upgrade renames fallbackId to fallbackOptionId and keeps the selected fallback. The source JSON file stays unchanged.")
					: FText::Format(LOCTEXT("JsonLocation", "JSON field · {0}"), FText::FromString(Review.GetErrorPath())))
			]
		];
	}

	TSharedPtr<SButton> CancelButton;
	Window->SetContent(
		SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Panel"))).Padding(0.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.0F)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot().Padding(17.0F, 16.0F)
				[
					ReviewBody
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Chrome"))).Padding(FMargin(17.0F, 12.0F))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
						.Text(LOCTEXT("ChooseAnother", "Choose another file…"))
						.OnClicked_Lambda([&Choice, &Desktop, WeakWindow]
						{
							if (const TSharedPtr<SWindow> Dialog = WeakWindow.Pin())
							{
								Choice.NextFile = ChooseJsonFile(Desktop, Dialog, false);
								if (!Choice.NextFile.IsEmpty())
								{
									Dialog->RequestDestroyWindow();
								}
							}
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot().FillWidth(1.0F)[SNullWidget::NullWidget]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 8.0F, 0.0F)
					[
						SAssignNew(CancelButton, SButton).ButtonStyle(FUtilityEditorStyle::Button())
						.Text(LOCTEXT("Cancel", "Cancel"))
						.OnClicked_Lambda([WeakWindow]
						{
							if (const TSharedPtr<SWindow> Dialog = WeakWindow.Pin())
							{
								Dialog->RequestDestroyWindow();
							}
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).ButtonStyle(FUtilityEditorStyle::PrimaryButton())
						.Text(bUpgrade ? LOCTEXT("UpgradeAndImport", "Upgrade and import") : LOCTEXT("ImportAndReplace", "Import and replace"))
						.IsEnabled(!bBlocked)
						.OnClicked_Lambda([&Choice, WeakWindow, bBlocked]
						{
							if (const TSharedPtr<SWindow> Dialog = WeakWindow.Pin(); Dialog && !bBlocked)
							{
								Choice.bApply = true;
								Dialog->RequestDestroyWindow();
							}
							return FReply::Handled();
						})
					]
				]
			]
		]);
	Window->SetWidgetToFocusOnActivate(CancelButton);
	FSlateApplication::Get().AddModalWindow(Window, Parent);
	return Choice;
}
}

FReply FUtilityAssetToolkit::ImportProfileJson()
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop || !FSlateApplication::IsInitialized())
	{
		SetStatus(LOCTEXT("NoImportDialog", "The native file picker is unavailable."), EStatusTone::Error);
		return FReply::Handled();
	}

	for (FString File = ChooseJsonFile(*Desktop, AuthoringBody, false); !File.IsEmpty() && Profile.IsValid();)
	{
		FString Json;
		const FText ReadError = ReadJsonFile(File, Json);
		const FUtilityEditorProfileJson Review = ReadError.IsEmpty() ? FUtilityEditorProfileJson::Decode(Json) : FUtilityEditorProfileJson{};
		const FReviewChoice Choice = ShowReview(*Desktop, AuthoringBody, File, *Profile.Get(), Review, ReadError);
		if (Choice.bApply)
		{
			if (UNexusUtilityProfile* Asset = Profile.Get())
			{
				const TGuardValue<bool> Guard(bCreatingReference, true);
				if (Review.ApplyTo(*Asset))
				{
					AuthoringGenerator.Reset();
					InvalidateAuthoring();
					RequestAuthoringForm();
					SetStatus(LOCTEXT("JsonImported", "Utility Profile imported. Save the asset to keep the replacement."), EStatusTone::Success);
				}
			}
			break;
		}
		File = Choice.NextFile;
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::ExportProfileJson()
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	const UNexusUtilityProfile* Asset = Profile.Get();
	if (!Desktop || !Asset || !FSlateApplication::IsInitialized())
	{
		SetStatus(LOCTEXT("NoExportDialog", "The native Save File dialog is unavailable."), EStatusTone::Error);
		return FReply::Handled();
	}

	FString File = ChooseJsonFile(*Desktop, AuthoringBody, true, Asset->GetName() + TEXT(".json"));
	if (File.IsEmpty())
	{
		return FReply::Handled();
	}
	if (!FPaths::GetExtension(File).Equals(TEXT("json"), ESearchCase::IgnoreCase))
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("ExportExtension", "Save the profile with a .json extension."));
		return FReply::Handled();
	}
	Asset = Profile.Get();
	if (!Asset)
	{
		return FReply::Handled();
	}
	FString Json;
	if (FText Error = FUtilityEditorProfileJson::Encode(*Asset, Json); !Error.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, Error);
		return FReply::Handled();
	}
	if (const FText Error = WriteJsonFile(File, Json); !Error.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, Error);
		return FReply::Handled();
	}
	SetStatus(FText::Format(LOCTEXT("JsonExported", "Exported {0}."), FText::FromString(FPaths::GetCleanFilename(File))), EStatusTone::Success);
	return FReply::Handled();
}
}

#undef LOCTEXT_NAMESPACE
