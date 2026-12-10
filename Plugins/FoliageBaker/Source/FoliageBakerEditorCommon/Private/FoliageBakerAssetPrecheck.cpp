#include "FoliageBakerAssetPrecheck.h"

#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "ScopedTransaction.h"
#include "StaticMeshEditorSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FoliageBakerAssetPrecheck"

namespace
{
	// One requirement of the asset pre-check: how to tell that a mesh does not
	// meet it, and its one-click fix.
	struct FAssetCheck
	{
		FName Id;
		FText Problem;
		FText Fix;
		TFunction<bool(const UStaticMesh&)> HasIssue;
		TFunction<void(UStaticMesh&)> ApplyFix;
	};

	bool IsNaniteEnabled(const UStaticMesh& StaticMesh)
	{
		return StaticMesh.GetNaniteSettings().bEnabled;
	}

	void DisableNanite(UStaticMesh& StaticMesh)
	{
		const TObjectPtr<UStaticMeshEditorSubsystem> StaticMeshEditorSubsystem =
			GEditor
				? GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>()
				: nullptr;
		if (!StaticMeshEditorSubsystem)
		{
			return;
		}

		FMeshNaniteSettings NaniteSettings = StaticMesh.GetNaniteSettings();
		NaniteSettings.bEnabled = false;
		// The engine's own Nanite setter rebuilds the mesh and keeps an open
		// Static Mesh Editor valid. It takes the mesh as a raw pointer.
		StaticMeshEditorSubsystem->SetNaniteSettings(
			&StaticMesh,
			NaniteSettings,
			true);
	}

	// Every requirement the pre-check tests, in the order issues are listed.
	TArray<FAssetCheck> MakeAssetChecks()
	{
		TArray<FAssetCheck> Checks;
		FAssetCheck& NaniteCheck = Checks.AddDefaulted_GetRef();
		NaniteCheck.Id = FName(TEXT("NaniteEnabled"));
		NaniteCheck.Problem = LOCTEXT(
			"NaniteEnabledProblem",
			"Nanite is enabled on this Static Mesh. Foliage Baker requires Nanite to be disabled.");
		NaniteCheck.Fix = LOCTEXT(
			"NaniteEnabledFix",
			"Disable Nanite and rebuild the Static Mesh.");
		NaniteCheck.HasIssue = &IsNaniteEnabled;
		NaniteCheck.ApplyFix = &DisableNanite;
		return Checks;
	}

	bool IsSameIssue(
		const FFoliageBakerAssetIssue& First,
		const FFoliageBakerAssetIssue& Second)
	{
		return First.StaticMesh == Second.StaticMesh
			&& First.CheckId == Second.CheckId;
	}

	class SFoliageBakerAssetIssueDialog final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFoliageBakerAssetIssueDialog)
		{
		}
			SLATE_ARGUMENT(TArray<FFoliageBakerAssetIssue>, Issues)
			SLATE_ARGUMENT(TSharedPtr<SWindow>, ParentWindow)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			ParentWindow = InArgs._ParentWindow;

			TSharedRef<SVerticalBox> IssueList = SNew(SVerticalBox);
			for (const FFoliageBakerAssetIssue& Issue : InArgs._Issues)
			{
				IssueList->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 10.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
							.Text(FText::FromString(
								Issue.StaticMesh
									? Issue.StaticMesh->GetName()
									: FString()))
							.Font(FCoreStyle::GetDefaultFontStyle(
								TEXT("Bold"),
								10))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
							.Text(Issue.Problem)
							.AutoWrapText(true)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
							.Text(FText::Format(
								LOCTEXT("IssueFixLine", "Fix: {0}"),
								Issue.Fix))
							.AutoWrapText(true)
					]
				];
			}

			ChildSlot
			[
				SNew(SBorder)
					.Padding(20.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
								.Text(LOCTEXT("AssetIssuesHeading", "Asset pre-check found issues"))
								.Font(FCoreStyle::GetDefaultFontStyle(
									TEXT("Bold"),
									14))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 6.0f, 0.0f, 14.0f)
						[
							SNew(STextBlock)
								.Text(LOCTEXT("AssetIssuesPrompt", "These Static Meshes cannot be baked as they are. Fix All applies every listed fix, then the bake continues."))
								.AutoWrapText(true)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SBox)
								.MinDesiredWidth(560.0f)
								.MaxDesiredHeight(260.0f)
								[
									SNew(SScrollBox)
									+ SScrollBox::Slot()
									[
										IssueList
									]
								]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 10.0f)
						[
							SNew(SSeparator)
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.HAlign(HAlign_Right)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							[
								SNew(SButton)
									.ContentPadding(FMargin(14.0f, 5.0f))
									.Text(LOCTEXT("FixAllButton", "Fix All"))
									.ToolTipText(LOCTEXT("FixAllTooltip", "Apply every listed fix and continue with the bake. The Static Mesh assets are changed; save them to keep the fixes."))
									.OnClicked(
										this,
										&SFoliageBakerAssetIssueDialog::FixAll)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(8.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SButton)
									.ContentPadding(FMargin(14.0f, 5.0f))
									.Text(LOCTEXT("CancelButton", "Cancel"))
									.ToolTipText(LOCTEXT("CancelTooltip", "Change nothing and do not bake."))
									.OnClicked(
										this,
										&SFoliageBakerAssetIssueDialog::Close)
							]
						]
					]
			];
		}

		bool WasFixAllChosen() const
		{
			return bFixAllChosen;
		}

	private:
		FReply FixAll()
		{
			bFixAllChosen = true;
			return Close();
		}

		FReply Close()
		{
			if (const TSharedPtr<SWindow> Window = ParentWindow.Pin())
			{
				Window->RequestDestroyWindow();
			}
			return FReply::Handled();
		}

		TWeakPtr<SWindow> ParentWindow;
		bool bFixAllChosen = false;
	};

	// Shows the issues and asks whether to fix them. An unset result means
	// the user cancelled.
	TOptional<EFoliageBakerAssetIssueResponse> AskHowToRespond(
		const TArray<FFoliageBakerAssetIssue>& Issues)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return TOptional<EFoliageBakerAssetIssueResponse>();
		}

		const TSharedRef<SWindow> Window = SNew(SWindow)
			.Title(LOCTEXT("AssetIssuesWindowTitle", "Foliage Baker - Asset Pre-check"))
			.SizingRule(ESizingRule::Autosized)
			.SupportsMaximize(false)
			.SupportsMinimize(false);
		const TSharedRef<SFoliageBakerAssetIssueDialog> Dialog =
			SNew(SFoliageBakerAssetIssueDialog)
				.Issues(Issues)
				.ParentWindow(Window);
		Window->SetContent(Dialog);
		FSlateApplication::Get().AddModalWindow(
			Window,
			FSlateApplication::Get().GetActiveTopLevelWindow(),
			false);

		return Dialog->WasFixAllChosen()
			? TOptional<EFoliageBakerAssetIssueResponse>(
				EFoliageBakerAssetIssueResponse::Fix)
			: TOptional<EFoliageBakerAssetIssueResponse>();
	}
}

TArray<FFoliageBakerAssetIssue> FFoliageBakerAssetPrecheck::FindIssues(
	const TConstArrayView<TStrongObjectPtr<UStaticMesh>> StaticMeshes)
{
	const TArray<FAssetCheck> Checks = MakeAssetChecks();
	TArray<FFoliageBakerAssetIssue> Issues;
	for (const TStrongObjectPtr<UStaticMesh>& StaticMesh : StaticMeshes)
	{
		if (!StaticMesh)
		{
			continue;
		}
		for (const FAssetCheck& Check : Checks)
		{
			if (Check.HasIssue(*StaticMesh))
			{
				FFoliageBakerAssetIssue& Issue = Issues.AddDefaulted_GetRef();
				Issue.StaticMesh = StaticMesh;
				Issue.CheckId = Check.Id;
				Issue.Problem = Check.Problem;
				Issue.Fix = Check.Fix;
			}
		}
	}
	return Issues;
}

void FFoliageBakerAssetPrecheck::FixIssues(
	const TArray<FFoliageBakerAssetIssue>& Issues)
{
	if (Issues.IsEmpty())
	{
		return;
	}

	const TArray<FAssetCheck> Checks = MakeAssetChecks();
	const FScopedTransaction Transaction(LOCTEXT(
		"FixAssetIssuesTransaction",
		"Fix Foliage Baker Asset Issues"));
	for (const FFoliageBakerAssetIssue& Issue : Issues)
	{
		if (!Issue.StaticMesh)
		{
			continue;
		}
		for (const FAssetCheck& Check : Checks)
		{
			if (Check.Id == Issue.CheckId)
			{
				Check.ApplyFix(*Issue.StaticMesh);
			}
		}
	}
}

FFoliageBakerAssetPrecheckOutcome FFoliageBakerAssetPrecheck::RunBeforeBake(
	const TConstArrayView<TStrongObjectPtr<UStaticMesh>> StaticMeshes,
	const TOptional<EFoliageBakerAssetIssueResponse>& Response)
{
	FFoliageBakerAssetPrecheckOutcome Outcome;
	TArray<FFoliageBakerAssetIssue> Issues = FindIssues(StaticMeshes);
	if (Issues.IsEmpty())
	{
		return Outcome;
	}

	const TOptional<EFoliageBakerAssetIssueResponse> ChosenResponse =
		Response.IsSet() ? Response : AskHowToRespond(Issues);
	if (!ChosenResponse.IsSet())
	{
		Outcome.bCancelled = true;
		return Outcome;
	}
	if (ChosenResponse.GetValue()
		== EFoliageBakerAssetIssueResponse::LeaveUnfixed)
	{
		Outcome.RemainingIssues = MoveTemp(Issues);
		return Outcome;
	}

	FixIssues(Issues);
	Outcome.RemainingIssues = FindIssues(StaticMeshes);
	for (const FFoliageBakerAssetIssue& Issue : Issues)
	{
		const bool bStillPresent = Outcome.RemainingIssues.ContainsByPredicate(
			[&Issue](const FFoliageBakerAssetIssue& RemainingIssue)
			{
				return IsSameIssue(Issue, RemainingIssue);
			});
		if (!bStillPresent)
		{
			Outcome.FixedIssues.Add(Issue);
		}
	}
	return Outcome;
}

FString FFoliageBakerAssetPrecheck::DescribeIssues(
	const TArray<FFoliageBakerAssetIssue>& Issues,
	const UStaticMesh& StaticMesh)
{
	TArray<FString> Problems;
	for (const FFoliageBakerAssetIssue& Issue : Issues)
	{
		if (Issue.StaticMesh.Get() == &StaticMesh)
		{
			Problems.Add(Issue.Problem.ToString());
		}
	}
	return FString::Join(Problems, TEXT(" "));
}

#undef LOCTEXT_NAMESPACE
