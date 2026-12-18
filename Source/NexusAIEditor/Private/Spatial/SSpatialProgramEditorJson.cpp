#include "SSpatialProgramEditor.h"

#include "Spatial/SpatialProgramEditorJson.h"

#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "IDesktopPlatform.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "NexusSpatialQueryJson"

namespace Nexus::Spatial::Editor
{
namespace
{
constexpr TCHAR DialogSettings[] = TEXT("NexusAI.SpatialQuery.JsonDialogs");
constexpr TCHAR ImportFolder[] = TEXT("LastImportFolder");
constexpr TCHAR ExportFolder[] = TEXT("LastExportFolder");
constexpr TCHAR ExportFilename[] = TEXT("LastExportFilename");

FString ChooseJsonFile(IDesktopPlatform& Desktop, const TSharedPtr<SWidget>& Parent, bool bExport, const FString& DefaultName = {})
{
	const TCHAR* Setting = bExport ? ExportFolder : ImportFolder;
	FString Directory;
	FString Filename = DefaultName;
	if (GConfig)
	{
		GConfig->GetString(DialogSettings, Setting, Directory, GEditorPerProjectIni);
		if (bExport)
		{
			FString PreviousName;
			if (GConfig->GetString(DialogSettings, ExportFilename, PreviousName, GEditorPerProjectIni)
				&& !PreviousName.IsEmpty())
			{
				Filename = FPaths::GetCleanFilename(PreviousName);
			}
		}
	}
	if (Directory.IsEmpty() || !IFileManager::Get().DirectoryExists(*Directory))
	{
		Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	}
	const void* WindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(Parent);
	const FString Filter = LOCTEXT("JsonFilter", "JSON files (*.json)|*.json").ToString();
	TArray<FString> Files;
	const bool bSelected = bExport
		? Desktop.SaveFileDialog(WindowHandle, LOCTEXT("SaveJsonDialog", "Export Spatial Query JSON").ToString(),
			Directory, Filename, Filter, EFileDialogFlags::None, Files)
		: Desktop.OpenFileDialog(WindowHandle, LOCTEXT("OpenJsonDialog", "Import Spatial Query JSON").ToString(),
			Directory, FString{}, Filter, EFileDialogFlags::None, Files);
	if (!bSelected || Files.IsEmpty() || Files[0].IsEmpty())
	{
		return {};
	}
	FString File = FPaths::ConvertRelativePathToFull(Files[0]);
	if (GConfig)
	{
		GConfig->SetString(DialogSettings, Setting, *FPaths::GetPath(File), GEditorPerProjectIni);
		if (bExport && FPaths::GetExtension(File).Equals(TEXT("json"), ESearchCase::IgnoreCase))
		{
			GConfig->SetString(DialogSettings, ExportFilename, *FPaths::GetCleanFilename(File), GEditorPerProjectIni);
		}
		GConfig->Flush(false, GEditorPerProjectIni);
	}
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
	if (Reader->TotalSize() < 0 || Reader->TotalSize() > FSpatialProgramEditorJson::MaxFileBytes)
	{
		return LOCTEXT("ImportSize", "The selected file exceeds the 16 MiB import limit.");
	}
	return FFileHelper::LoadFileToString(OutJson, *Reader) && !Reader->IsError()
		? FText::GetEmpty() : LOCTEXT("CannotReadJson", "The selected file could not be read.");
}

FText WriteJsonFile(const FString& File, const FString& Json)
{
	const FString Directory = FPaths::GetPath(File);
	const FString TemporaryFile = FPaths::CreateTempFilename(*Directory, TEXT("NexusSpatial-"), TEXT(".tmp"));
	IFileManager& Files = IFileManager::Get();
	const FText WriteError = LOCTEXT("ExportWriteFailed", "Could not save the JSON. Check the destination and write permissions.");
	if (!FFileHelper::SaveStringToFile(Json, *TemporaryFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Files.Delete(*TemporaryFile, false, false, true);
		return WriteError;
	}
	FString Backup;
	const bool bReplacing = Files.FileExists(*File);
	if (bReplacing)
	{
		// A replacement move can remove the destination before a failed rename.
		Backup = FPaths::CreateTempFilename(*Directory, TEXT("NexusSpatial-"), TEXT(".bak"));
		if (Files.Copy(*Backup, *File, false) != COPY_OK)
		{
			Files.Delete(*TemporaryFile, false, false, true);
			Files.Delete(*Backup, false, false, true);
			return LOCTEXT("ExportBackupFailed", "Could not safeguard the existing JSON. The file was left unchanged.");
		}
	}
	const bool bWritten = Files.Move(*File, *TemporaryFile, bReplacing, false, false, true);
	if (!bWritten)
	{
		Files.Delete(*TemporaryFile, false, false, true);
		if (!Backup.IsEmpty() && (Files.FileExists(*File) || !Files.Move(*File, *Backup, false, false, false, true)))
		{
			return FText::Format(LOCTEXT("ExportBackupKept", "Could not replace the JSON. Previous contents are backed up at {0}."),
				FText::FromString(Backup));
		}
	}
	if (!Backup.IsEmpty())
	{
		Files.Delete(*Backup, false, false, true);
	}
	return bWritten ? FText::GetEmpty() : WriteError;
}

void NotifySuccess(const FText& Message)
{
	FNotificationInfo Info(Message);
	Info.ExpireDuration = 4.0f;
	Info.bUseSuccessFailIcons = true;
	if (const TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info))
	{
		Notification->SetCompletionState(SNotificationItem::CS_Success);
	}
}

TSharedRef<SWidget> MakeLocation(const FText& Caption, const FText& Name, const FText& Location)
{
	return SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Field"))).Padding(10.0f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Label(Caption, false, TEXT("Muted"))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(STextBlock).Text(Name).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
				.ColorAndOpacity(FStyle::Color(TEXT("Text"))).OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText(Name)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock).Text(Location).ColorAndOpacity(FStyle::Color(TEXT("Muted")))
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis).ToolTipText(Location)
		]
	];
}

void AddComparisonRow(SGridPanel& Grid, int32 Row, const FText& Caption, const FText& Current, const FText& Incoming)
{
	const FText Values[] = {Caption, Current, Incoming};
	for (int32 Column = 0; Column < UE_ARRAY_COUNT(Values); ++Column)
	{
		Grid.AddSlot(Column, Row).Padding(10.0f, 4.0f).HAlign(Column == 0 ? HAlign_Left : HAlign_Right)
		[
			Label(Values[Column], Row == 0, Row == 0 ? TEXT("Muted") : TEXT("Text"))
		];
	}
}

TSharedRef<SWidget> MakeComparison(const UNexusSpatialQueryProgram& Current, const UNexusSpatialQueryProgram& Incoming)
{
	const TSharedRef<SGridPanel> Grid = SNew(SGridPanel).FillColumn(0, 1.0f).FillColumn(1, 0.8f).FillColumn(2, 0.8f);
	AddComparisonRow(*Grid, 0, LOCTEXT("Fields", "Query"), LOCTEXT("Current", "Current"), LOCTEXT("Incoming", "Incoming"));
	AddComparisonRow(*Grid, 1, LOCTEXT("QueryId", "Query ID"), FText::AsNumber(Current.QueryId), FText::AsNumber(Incoming.QueryId));
	AddComparisonRow(*Grid, 2, LOCTEXT("Revision", "Revision"), FText::AsNumber(Current.Revision), FText::AsNumber(Incoming.Revision));
	AddComparisonRow(*Grid, 3, LOCTEXT("Inputs", "Context inputs"), FText::AsNumber(Current.Inputs.Num()), FText::AsNumber(Incoming.Inputs.Num()));
	AddComparisonRow(*Grid, 4, LOCTEXT("Nodes", "Graph nodes"), FText::AsNumber(Current.AuthoringGraph.Nodes.Num()),
		FText::AsNumber(Incoming.AuthoringGraph.Nodes.Num()));
	AddComparisonRow(*Grid, 5, LOCTEXT("Links", "Connections"), FText::AsNumber(Current.AuthoringGraph.Links.Num()),
		FText::AsNumber(Incoming.AuthoringGraph.Links.Num()));
	AddComparisonRow(*Grid, 6, LOCTEXT("SavedTests", "Saved test cases"), FText::AsNumber(Current.TestCases.Num()), FText::AsNumber(Incoming.TestCases.Num()));
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[Label(LOCTEXT("Changes", "Changes to this asset"), true)]
		+ SVerticalBox::Slot().AutoHeight()
		[SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Field")))[Grid]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
		[Hint(LOCTEXT("ReplaceSummary", "Import replaces the query ID, revision, budgets, context inputs, graph and saved test cases. You can undo it in one step."))];
}

class SSpatialJsonReviewWindow final : public SWindow
{
public:
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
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
	const UNexusSpatialQueryProgram& Asset, const FSpatialProgramEditorJson& Review, const FText& ReadError)
{
	const UNexusSpatialQueryProgram* Candidate = Review.GetCandidate();
	const int32 Version = Review.GetSourceVersion();
	const bool bBlocked = !Candidate;
	const bool bHasWarnings = !Review.GetWarnings().IsEmpty();
	const FName Surface = bBlocked ? TEXT("ValidationPanel") : bHasWarnings ? TEXT("ImportWarningPanel") : TEXT("SuccessPanel");
	const FName Tone = bBlocked ? TEXT("Error") : bHasWarnings ? TEXT("Warning") : TEXT("Success");
	const FText Summary = bBlocked ? LOCTEXT("Blocked", "Import blocked")
		: bHasWarnings ? LOCTEXT("Warning", "Ready to import with warnings") : LOCTEXT("Ready", "Ready to import");
	const FText Detail = bBlocked ? (ReadError.IsEmpty() ? Review.GetError() : ReadError)
		: LOCTEXT("ReadyDetail", "The selected file passed schema and Spatial Query validation.");

	FReviewChoice Choice;
	const TSharedRef<SWindow> Window = SNew(SSpatialJsonReviewWindow)
		.Title(LOCTEXT("ReviewTitle", "Review Spatial Query import"))
		.ClientSize(FVector2D(730, 540)).MinWidth(480).MinHeight(320)
		.SupportsMaximize(false).SupportsMinimize(false);
	const TWeakPtr<SWindow> WeakWindow = Window;
	const TSharedRef<SVerticalBox> Body = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.25f).Padding(0, 0, 2, 0)
			[MakeLocation(LOCTEXT("SelectedFile", "Selected JSON"), FText::FromString(FPaths::GetCleanFilename(File)),
				FText::FromString(FPaths::GetPath(File)))]
			+ SHorizontalBox::Slot().FillWidth(1)
			[MakeLocation(LOCTEXT("Target", "Import into asset"), FText::FromString(Asset.GetName()), FText::FromString(Asset.GetPathName()))]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
		[
			SNew(SBorder).BorderImage(FStyle::Brush(Surface)).Padding(11)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)[Label(Summary, true, Tone)]
					+ SHorizontalBox::Slot().AutoWidth()
					[Label(Version > 0 ? FText::Format(LOCTEXT("VersionLabel", "Schema v{0}"), FText::AsNumber(Version)) : FText::GetEmpty(), false, Tone)]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[SNew(STextBlock).Text(Detail).ColorAndOpacity(FStyle::Color(TEXT("Text"))).AutoWrapText(true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(STextBlock).Text(FText::Format(LOCTEXT("JsonLocation", "JSON field: {0}"), FText::FromString(Review.GetErrorPath())))
					.Visibility(Review.GetErrorPath().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
					.ColorAndOpacity(FStyle::Color(TEXT("Muted"))).AutoWrapText(true)
				]
			]
		];

	if (bHasWarnings)
	{
		const TSharedRef<SVerticalBox> Warnings = SNew(SVerticalBox);
		Warnings->AddSlot().AutoHeight().Padding(0, 0, 0, 6)[Label(LOCTEXT("Warnings", "Warnings"), true, TEXT("Warning"))];
		for (const FText& Warning : Review.GetWarnings())
		{
			Warnings->AddSlot().AutoHeight().Padding(0, 2)
			[SNew(STextBlock).Text(Warning).AutoWrapText(true).ColorAndOpacity(FStyle::Color(TEXT("Text")))];
		}
		Body->AddSlot().AutoHeight().Padding(0, 12, 0, 0)
		[SNew(SBorder).BorderImage(FStyle::Brush(TEXT("ImportWarningPanel"))).Padding(10)[Warnings]];
	}
	if (Candidate)
	{
		Body->AddSlot().AutoHeight().Padding(0, 14, 0, 0)[MakeComparison(Asset, *Candidate)];
	}

	TSharedPtr<SButton> CancelButton;
	Window->SetContent(
		SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Panel"))).Padding(0)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot().Padding(17, 16)[Body]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).BorderImage(FStyle::Brush(TEXT("Chrome"))).Padding(FMargin(17, 12))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						Button(LOCTEXT("ChooseAnother", "Choose another file…"), FOnClicked::CreateLambda([&Choice, &Desktop, WeakWindow]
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
						}))
					]
					+ SHorizontalBox::Slot().FillWidth(1)[SNullWidget::NullWidget]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
					[
						SAssignNew(CancelButton, SButton).ButtonStyle(FStyle::Button())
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
						SNew(SButton).ButtonStyle(FStyle::PrimaryButton())
							.Text(LOCTEXT("Apply", "Import and replace"))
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

FReply SSpatialProgramEditor::ImportJson()
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop || !Asset.IsValid() || !FSlateApplication::IsInitialized())
	{
		ActionNotice = LOCTEXT("NoImportDialog", "The native file picker is unavailable.");
		return FReply::Handled();
	}
	const TSharedRef<SWidget> Parent = SharedThis(this);
	for (FString File = ChooseJsonFile(*Desktop, Parent, false); !File.IsEmpty() && Asset.IsValid();)
	{
		FString Json;
		const FText ReadError = ReadJsonFile(File, Json);
		const FSpatialProgramEditorJson Review = ReadError.IsEmpty() ? FSpatialProgramEditorJson::Decode(Json) : FSpatialProgramEditorJson{};
		const FReviewChoice Choice = ShowReview(*Desktop, Parent, File, *Asset.Get(), Review, ReadError);
		if (Choice.bApply)
		{
			if (UNexusSpatialQueryProgram* Target = Asset.Get(); Target && Review.ApplyTo(*Target))
			{
				if (NativeGraph)
				{
					Select(ESelection::Settings, 0);
					Refresh();
				}
				else
				{
					// The recovery view never constructed graph widgets or refresh timers.
					Construct(FArguments().Asset(Target).OnSave(OnSave));
				}
				NotifySuccess(LOCTEXT("Imported", "Spatial Query imported. Save the asset to keep the replacement."));
			}
			else
			{
				FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("ApplyFailed", "The Spatial Query import could not be applied. Review the file and try again."));
			}
			break;
		}
		File = Choice.NextFile;
	}
	return FReply::Handled();
}

FReply SSpatialProgramEditor::ExportJson()
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	const UNexusSpatialQueryProgram* Target = Asset.Get();
	if (!Desktop || !Target || !FSlateApplication::IsInitialized())
	{
		ActionNotice = LOCTEXT("NoExportDialog", "The native Save File dialog is unavailable.");
		return FReply::Handled();
	}
	FString Json;
	const FText EncodeError = FSpatialProgramEditorJson::Encode(*Target, Json);
	if (!EncodeError.IsEmpty())
	{
		FMessageDialog::Open(EAppMsgType::Ok, EncodeError);
		return FReply::Handled();
	}
	const TSharedRef<SWidget> Parent = SharedThis(this);
	const FString File = ChooseJsonFile(*Desktop, Parent, true, Target->GetName() + TEXT(".json"));
	if (File.IsEmpty())
	{
		return FReply::Handled();
	}
	if (!FPaths::GetExtension(File).Equals(TEXT("json"), ESearchCase::IgnoreCase))
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("ExportExtension", "Save the query with a .json extension."));
		return FReply::Handled();
	}
	const FText WriteError = WriteJsonFile(File, Json);
	if (WriteError.IsEmpty())
	{
		NotifySuccess(FText::Format(LOCTEXT("Exported", "Spatial Query exported to {0}."), FText::FromString(FPaths::GetCleanFilename(File))));
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, WriteError);
	}
	return FReply::Handled();
}
}

#undef LOCTEXT_NAMESPACE
