#include "TrainerDesktopHUD.h"
#include "TrainerDesktopController.h"
#include "TrainerHandsOn.h"
#include "TrainerProcedureManager.h"
#include "TrainerPartActor.h"
#include "TrainerLineFlow.h"
#include "TrainerAssemblyLine.h"
#include "TrainerPackingLine.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWeakWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Text/STextBlock.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "TrainerHud"

namespace TrainerHudStyle
{
	const FLinearColor CPanel(0.012f, 0.016f, 0.024f, 0.86f);
	const FLinearColor CPanelSoft(0.012f, 0.016f, 0.024f, 0.70f);
	const FLinearColor CAccent(1.0f, 0.62f, 0.05f);        // safety amber
	const FLinearColor CText(0.93f, 0.95f, 0.98f);
	const FLinearColor CTextDim(0.62f, 0.66f, 0.72f);
	const FLinearColor CTextFaint(0.42f, 0.45f, 0.50f);
	const FLinearColor CGood(0.25f, 0.85f, 0.40f);
	const FLinearColor CBad(0.95f, 0.22f, 0.16f);
	const FLinearColor CBlue(0.25f, 0.55f, 1.0f);
	const FLinearColor CKey(0.20f, 0.23f, 0.28f, 1.f);

	FSlateFontInfo Font(const TCHAR* Face, float Size) { return FCoreStyle::GetDefaultFontStyle(Face, Size); }
}

using namespace TrainerHudStyle;

/** The whole overlay. Rebuilds the list parts only when the scenario or step changes. */
class STrainerHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STrainerHud) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ATrainerDesktopHUD>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args)
	{
		Owner = Args._Owner;
		Round = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 10.f);
		RoundSmall = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 5.f);
		Dot = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 6.f);
		DotSmall = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 5.f);

		ChildSlot
		[
			SNew(SOverlay)
			.Visibility(EVisibility::HitTestInvisible)

			// ---- procedure card, top left
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(24.f, 22.f)
			[
				SNew(SBox).WidthOverride(430.f)
				[
					SNew(SBorder).BorderImage(Round.Get()).BorderBackgroundColor(CPanel).Padding(FMargin(20.f, 16.f, 20.f, 18.f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
							[
								SNew(SBox).WidthOverride(4.f).HeightOverride(14.f)
								[ SNew(SBorder).BorderImage(RoundSmall.Get()).BorderBackgroundColor(CAccent) ]
							]
							+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(LOCTEXT("Brand", "CONVEYOR FAULT TRAINER")).Font(Font(TEXT("Bold"), 10)).ColorAndOpacity(CAccent)
							]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[
								SNew(STextBlock).Text(this, &STrainerHud::GetTimerText).Font(Font(TEXT("Regular"), 10)).ColorAndOpacity(CTextDim)
							]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
						[
							SNew(STextBlock).Text(this, &STrainerHud::GetTitle).Font(Font(TEXT("Bold"), 17)).ColorAndOpacity(CText).AutoWrapText(true)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
						[
							SNew(STextBlock).Text(this, &STrainerHud::GetSubtitle).Font(Font(TEXT("Regular"), 11)).ColorAndOpacity(CTextDim).AutoWrapText(true)
						]
						// progress bar
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
						[
							SNew(SBox).Visibility(this, &STrainerHud::InFault).HeightOverride(6.f)
							[
								SAssignNew(ProgressRow, SHorizontalBox)
							]
						]
						// current step
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
						[
							SNew(SBorder).Visibility(this, &STrainerHud::StepCardVisible).BorderImage(Round.Get())
							.BorderBackgroundColor(this, &STrainerHud::GetStepCardColor).Padding(FMargin(14.f, 10.f))
							[
								SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight()
								[
									SNew(STextBlock).Text(this, &STrainerHud::GetStepLabel).Font(Font(TEXT("Bold"), 9)).ColorAndOpacity(this, &STrainerHud::GetStepLabelColor)
								]
								+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
								[
									SNew(STextBlock).Text(this, &STrainerHud::GetStepText).Font(Font(TEXT("Bold"), 14)).ColorAndOpacity(CText).AutoWrapText(true)
								]
								+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
								[
									SNew(STextBlock).Text(this, &STrainerHud::GetStepHint).Font(Font(TEXT("Regular"), 11)).ColorAndOpacity(CTextDim).AutoWrapText(true)
									.Visibility(this, &STrainerHud::HintVisible)
								]
							]
						]
						// list: scenarios in free play, checklist in a fault
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
						[
							SAssignNew(ListBox, SVerticalBox)
						]
					]
				]
			]

			// ---- line status, top right
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(24.f, 22.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
				[
					SNew(SBorder).BorderImage(Round.Get()).BorderBackgroundColor(CPanel).Padding(FMargin(14.f, 9.f, 16.f, 9.f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
						[
							SNew(SBox).WidthOverride(12.f).HeightOverride(12.f)
							[ SNew(SBorder).BorderImage(Dot.Get()).BorderBackgroundColor(this, &STrainerHud::GetStatusColor) ]
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(this, &STrainerHud::GetStatusText).Font(Font(TEXT("Bold"), 13)).ColorAndOpacity(CText)
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 6, 2, 0)
				[
					SNew(STextBlock).Text(this, &STrainerHud::GetStatusDetail).Font(Font(TEXT("Regular"), 10)).ColorAndOpacity(CTextDim)
					.Justification(ETextJustify::Right)
				]
			]

			// ---- crosshair
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(this, &STrainerHud::GetDotSize).HeightOverride(this, &STrainerHud::GetDotSize)
				[ SNew(SBorder).BorderImage(Dot.Get()).BorderBackgroundColor(this, &STrainerHud::GetDotColor) ]
			]

			// ---- look-at prompt, under the crosshair
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.f, 110.f, 0.f, 0.f)
			[
				SNew(SBorder).Visibility(this, &STrainerHud::PromptVisible).BorderImage(Round.Get()).BorderBackgroundColor(CPanelSoft)
				.Padding(FMargin(10.f, 8.f, 16.f, 8.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
					[
						SNew(SBorder).BorderImage(RoundSmall.Get()).BorderBackgroundColor(CAccent).Padding(FMargin(8.f, 2.f)).HAlign(HAlign_Center)
						[ SNew(STextBlock).Text(this, &STrainerHud::GetPromptKey).Font(Font(TEXT("Bold"), 13)).ColorAndOpacity(FLinearColor(0.05f, 0.04f, 0.02f)) ]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[ SNew(STextBlock).Text(this, &STrainerHud::GetPrompt).Font(Font(TEXT("Bold"), 13)).ColorAndOpacity(CText) ]
						+ SVerticalBox::Slot().AutoHeight()
						[ SNew(STextBlock).Text(this, &STrainerHud::GetPromptPart).Font(Font(TEXT("Regular"), 10)).ColorAndOpacity(CTextDim) ]
					]
				]
			]

			// ---- feedback toast
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, 78.f)
			[
				SNew(SBox).MaxDesiredWidth(720.f).Visibility(this, &STrainerHud::ToastVisible)
				[
					SNew(SBorder).BorderImage(Round.Get()).BorderBackgroundColor(this, &STrainerHud::GetToastBack)
					.ColorAndOpacity(this, &STrainerHud::GetToastFade).Padding(0.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SBox).WidthOverride(6.f)
							[ SNew(SBorder).BorderImage(RoundSmall.Get()).BorderBackgroundColor(this, &STrainerHud::GetToastColor) ]
						]
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(FMargin(14.f, 11.f, 18.f, 11.f))
						[
							SNew(STextBlock).Text(this, &STrainerHud::GetToast).Font(Font(TEXT("Regular"), 13)).ColorAndOpacity(CText).WrapTextAt(640.f)
						]
					]
				]
			]

			// ---- controls, bottom
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, 22.f)
			[
				SNew(SBorder).BorderImage(Round.Get()).BorderBackgroundColor(CPanelSoft).Padding(FMargin(14.f, 7.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth() [ Hint(TEXT("WASD"), TEXT("Move")) ]
					+ SHorizontalBox::Slot().AutoWidth() [ Hint(TEXT("Mouse"), TEXT("Look")) ]
					+ SHorizontalBox::Slot().AutoWidth() [ Hint(TEXT("E"), TEXT("Pick up / use / put down")) ]
					+ SHorizontalBox::Slot().AutoWidth() [ Hint(TEXT("Left mouse"), TEXT("Hold and drag: turn, wipe, swing")) ]
					+ SHorizontalBox::Slot().AutoWidth() [ Hint(TEXT("C / Ctrl"), TEXT("Crouch")) ]
					+ SHorizontalBox::Slot().AutoWidth() [ Hint(TEXT("1-5"), TEXT("Start a fault")) ]
					+ SHorizontalBox::Slot().AutoWidth() [ Hint(TEXT("0"), TEXT("Free play")) ]
				]
			]
		];
	}

	virtual void Tick(const FGeometry& G, const double Time, const float Dt) override
	{
		SCompoundWidget::Tick(G, Time, Dt);
		const ATrainerProcedureManager* M = Mgr();
		const int32 Sig = M ? (M->GetScenarioIndex() * 1000 + M->GetCurrentStep() * 10 + int32(M->GetPhase())) : -7;
		if (Sig != LastSig)
		{
			LastSig = Sig;
			RebuildLists();
		}
	}

private:
	TWeakObjectPtr<ATrainerDesktopHUD> Owner;
	TSharedPtr<FSlateRoundedBoxBrush> Round, RoundSmall, Dot, DotSmall;
	TSharedPtr<SVerticalBox> ListBox;
	TSharedPtr<SHorizontalBox> ProgressRow;
	int32 LastSig = -99;

	ATrainerProcedureManager* Mgr() const { return Owner.IsValid() ? Owner->GetManager() : nullptr; }
	ATrainerDesktopController* PC() const { return Owner.IsValid() ? Owner->GetTrainerController() : nullptr; }
	const FTrainerScenario* Scen() const { const ATrainerProcedureManager* M = Mgr(); return M ? M->GetScenario() : nullptr; }
	ETrainerPhase Phase() const { const ATrainerProcedureManager* M = Mgr(); return M ? M->GetPhase() : ETrainerPhase::Sandbox; }

	TSharedRef<SWidget> KeyCap(const FText& T, bool bAccent) const
	{
		return SNew(SBorder).BorderImage(RoundSmall.Get()).BorderBackgroundColor(bAccent ? CAccent : CKey).Padding(FMargin(8.f, 2.f)).HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(T).Font(Font(TEXT("Bold"), bAccent ? 13 : 10)).ColorAndOpacity(bAccent ? FLinearColor(0.05f, 0.04f, 0.02f) : CText)
			];
	}

	TSharedRef<SWidget> Hint(const TCHAR* K, const TCHAR* What) const
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0) [ KeyCap(FText::FromString(K), false) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 18, 0)
			[ SNew(STextBlock).Text(FText::FromString(What)).Font(Font(TEXT("Regular"), 10)).ColorAndOpacity(CTextDim) ];
	}

	TSharedRef<SWidget> Marker(const FLinearColor& C, float Size) const
	{
		return SNew(SBox).WidthOverride(Size).HeightOverride(Size).VAlign(VAlign_Center)
			[ SNew(SBorder).BorderImage(DotSmall.Get()).BorderBackgroundColor(C) ];
	}

	void RebuildLists()
	{
		if (!ListBox.IsValid())
		{
			return;
		}
		ListBox->ClearChildren();
		ProgressRow->ClearChildren();
		const ATrainerProcedureManager* M = Mgr();
		if (!M)
		{
			return;
		}
		const FTrainerScenario* S = M->GetScenario();
		if (!S)
		{
			for (int32 i = 0; i < M->Scenarios.Num(); ++i)
			{
				// "Fault 1: Photo eye fault (buffer zone 2)" -> title + where
				FString Full = M->Scenarios[i].Title, T, Where, L, R;
				T = Full.Split(TEXT(": "), &L, &R) ? R : Full;
				if (T.Split(TEXT(" ("), &L, &R))
				{
					T = L;
					Where = R;
					Where.RemoveFromEnd(TEXT(")"));
				}
				ListBox->AddSlot().AutoHeight().Padding(0, 3)
				[
					SNew(SBorder).BorderImage(Round.Get()).BorderBackgroundColor(FLinearColor(1, 1, 1, 0.04f)).Padding(FMargin(8.f, 6.f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
						[ SNew(SBox).WidthOverride(26.f) [ KeyCap(FText::AsNumber(i + 1), false) ] ]
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot().AutoHeight()
							[ SNew(STextBlock).Text(FText::FromString(T)).Font(Font(TEXT("Bold"), 12)).ColorAndOpacity(CText) ]
							+ SVerticalBox::Slot().AutoHeight()
							[ SNew(STextBlock).Text(FText::FromString(Where)).Font(Font(TEXT("Regular"), 10)).ColorAndOpacity(CTextDim) ]
						]
					]
				];
			}
			return;
		}

		const int32 N = S->Steps.Num();
		const bool bComplete = M->GetPhase() == ETrainerPhase::Complete;
		const int32 Cur = bComplete ? N : (M->GetPhase() == ETrainerPhase::Procedure ? M->GetCurrentStep() : 0);
		// Segmented progress bar: one segment per step.
		for (int32 i = 0; i < N; ++i)
		{
			const FLinearColor C = i < Cur ? CGood : (i == Cur && !bComplete ? CAccent : FLinearColor(1, 1, 1, 0.12f));
			ProgressRow->AddSlot().FillWidth(1.f).Padding(i ? 2.f : 0.f, 0.f, 0.f, 0.f)
			[ SNew(SBorder).BorderImage(RoundSmall.Get()).BorderBackgroundColor(C) ];
		}
		// The job in view: a couple of finished steps and what comes next.
		const int32 Rows = 9;
		const int32 FirstRow = FMath::Clamp(Cur - 2, 0, FMath::Max(0, N - Rows));
		for (int32 i = FirstRow; i < FMath::Min(N, FirstRow + Rows); ++i)
		{
			const bool bDone = i < Cur;
			const bool bNow = i == Cur && M->GetPhase() == ETrainerPhase::Procedure;
			const FLinearColor Mk = bDone ? CGood : (bNow ? CAccent : FLinearColor(1, 1, 1, 0.18f));
			const FLinearColor Tc = bDone ? CTextFaint : (bNow ? CText : CTextDim);
			ListBox->AddSlot().AutoHeight().Padding(0, 2)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2, 0, 10, 0) [ Marker(Mk, 10.f) ]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
				[
					SNew(SBox).WidthOverride(18.f)
					[ SNew(STextBlock).Text(FText::AsNumber(i + 1)).Font(Font(TEXT("Regular"), 10)).ColorAndOpacity(CTextFaint) ]
				]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(FText::FromString(S->Steps[i].Text)).Font(Font(bNow ? TEXT("Bold") : TEXT("Regular"), 11))
					.ColorAndOpacity(Tc).AutoWrapText(true)
				]
			];
		}
	}

	// ---- card text
	FText GetTitle() const
	{
		const FTrainerScenario* S = Scen();
		if (!S)
		{
			return LOCTEXT("Free", "Free play");
		}
		FString L, R;
		return FText::FromString(S->Title.Split(TEXT(": "), &L, &R) ? R : S->Title);
	}
	FText GetSubtitle() const
	{
		const FTrainerScenario* S = Scen();
		if (!S)
		{
			const ATrainerProcedureManager* M = Mgr();
			if (M && !M->IsLineRunning())
			{
				return LOCTEXT("FreeStopped", "The line is stopped. Release any E-stop, switch the isolators ON and press START on the cabinet.");
			}
			return LOCTEXT("FreeRun", "The line is running. Walk round it, look at any part and press E. Pick a fault to practise:");
		}
		return FText::FromString(S->Symptom);
	}
	FText GetTimerText() const
	{
		const ATrainerProcedureManager* M = Mgr();
		if (!M || (M->GetPhase() != ETrainerPhase::Procedure && M->GetPhase() != ETrainerPhase::Complete))
		{
			return FText::GetEmpty();
		}
		const int32 Sec = FMath::FloorToInt(M->GetElapsedSeconds());
		return FText::FromString(FString::Printf(TEXT("%d:%02d"), Sec / 60, Sec % 60));
	}
	EVisibility InFault() const { return Scen() ? EVisibility::Visible : EVisibility::Collapsed; }
	EVisibility StepCardVisible() const { return Scen() ? EVisibility::Visible : EVisibility::Collapsed; }
	FSlateColor GetStepCardColor() const
	{
		switch (Phase())
		{
		case ETrainerPhase::Complete:     return FLinearColor(0.10f, 0.45f, 0.18f, 0.55f);
		case ETrainerPhase::FaultRunning: return FLinearColor(0.55f, 0.30f, 0.02f, 0.45f);
		default:                          return FLinearColor(1.f, 0.62f, 0.05f, 0.14f);
		}
	}
	FText GetStepLabel() const
	{
		const ATrainerProcedureManager* M = Mgr();
		const FTrainerScenario* S = Scen();
		if (!M || !S)
		{
			return FText::GetEmpty();
		}
		switch (M->GetPhase())
		{
		case ETrainerPhase::FaultRunning: return LOCTEXT("Watch", "SOMETHING IS WRONG");
		case ETrainerPhase::Complete:     return LOCTEXT("Fixed", "FIXED  -  LINE RUNNING");
		default: return FText::FromString(FString::Printf(TEXT("STEP %d OF %d"), M->GetCurrentStep() + 1, S->Steps.Num()));
		}
	}
	FSlateColor GetStepLabelColor() const { return Phase() == ETrainerPhase::Complete ? CGood : CAccent; }
	FText GetStepText() const
	{
		const ATrainerProcedureManager* M = Mgr();
		const FTrainerScenario* S = Scen();
		if (!M || !S)
		{
			return FText::GetEmpty();
		}
		if (M->GetPhase() == ETrainerPhase::FaultRunning)
		{
			return LOCTEXT("WatchT", "Watch the line - it is about to trip.");
		}
		if (M->GetPhase() == ETrainerPhase::Complete)
		{
			const int32 Sec = FMath::FloorToInt(M->GetElapsedSeconds());
			return FText::FromString(FString::Printf(TEXT("Done in %d:%02d with %d wrong-order attempt%s."), Sec / 60, Sec % 60,
				M->GetWrongOrderCount(), M->GetWrongOrderCount() == 1 ? TEXT("") : TEXT("s")));
		}
		return S->Steps.IsValidIndex(M->GetCurrentStep()) ? FText::FromString(S->Steps[M->GetCurrentStep()].Text) : FText::GetEmpty();
	}
	FText GetStepHint() const
	{
		const ATrainerProcedureManager* M = Mgr();
		const FTrainerScenario* S = Scen();
		if (!M || !S)
		{
			return FText::GetEmpty();
		}
		if (M->GetPhase() == ETrainerPhase::Complete)
		{
			return LOCTEXT("Again", "Press 0 for free play, or 1-5 for another fault.");
		}
		if (M->GetPhase() == ETrainerPhase::FaultRunning)
		{
			return FText::GetEmpty();
		}
		FString T = S->Steps.IsValidIndex(M->GetCurrentStep()) ? S->Steps[M->GetCurrentStep()].Hint : FString();
		const FString Now = M->GetHandsOn() ? M->GetHandsOn()->GetHint() : FString();
		if (!Now.IsEmpty())
		{
			T += (T.IsEmpty() ? TEXT("") : TEXT("\n")) + FString(TEXT("> ")) + Now;
		}
		return FText::FromString(T);
	}
	EVisibility HintVisible() const { return GetStepHint().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; }

	// ---- status
	FSlateColor GetStatusColor() const
	{
		const ATrainerProcedureManager* M = Mgr();
		if (!M)
		{
			return CTextFaint;
		}
		if (M->GetPhase() == ETrainerPhase::Procedure)
		{
			const bool bBlink = FMath::Fmod(FPlatformTime::Seconds(), 1.0) < 0.55;
			return bBlink ? CBad : FLinearColor(0.35f, 0.08f, 0.06f);
		}
		if (M->GetPhase() == ETrainerPhase::FaultRunning)
		{
			return CAccent;
		}
		return M->IsLineRunning() ? CGood : CBad;
	}
	FText GetStatusText() const
	{
		const ATrainerProcedureManager* M = Mgr();
		if (!M)
		{
			return LOCTEXT("NoMgr", "NO TRAINER IN MAP");
		}
		switch (M->GetPhase())
		{
		case ETrainerPhase::Procedure:    return LOCTEXT("Tripped", "LINE TRIPPED");
		case ETrainerPhase::FaultRunning: return LOCTEXT("Running", "LINE RUNNING");
		default: return M->IsLineRunning() ? LOCTEXT("Running", "LINE RUNNING") : LOCTEXT("Stopped", "LINE STOPPED");
		}
	}
	FText GetStatusDetail() const
	{
		TArray<FString> Bits;
		const ATrainerProcedureManager* M = Mgr();
		if (M && (M->GetPhase() == ETrainerPhase::Procedure || M->GetPhase() == ETrainerPhase::Complete))
		{
			Bits.Add(FString::Printf(TEXT("Wrong order: %d"), M->GetWrongOrderCount()));
		}
		if (const ATrainerLineFlow* F = Owner.IsValid() ? Owner->GetFlow() : nullptr)
		{
			Bits.Add(FString::Printf(TEXT("Pallets finished: %d"), F->GetFinishedCount()));
		}
		if (Owner.IsValid() && Owner->GetWorld())
		{
			for (TActorIterator<ATrainerAssemblyLine> It(Owner->GetWorld()); It; ++It)
			{
				Bits.Add(FString::Printf(TEXT("Motors built: %d"), It->GetMotorsBuilt()));
				break;
			}
			for (TActorIterator<ATrainerPackingLine> It(Owner->GetWorld()); It; ++It)
			{
				Bits.Add(FString::Printf(TEXT("Boxes packed: %d  shipped: %d"), It->GetBoxesPacked(), It->GetBoxesShipped()));
				break;
			}
		}
		if (const ATrainerDesktopController* C = PC())
		{
			if (M && M->GetHandsOn())
			{
				Bits.Add(M->GetHandsOn()->GetSafetyGearText());
			}
			if (C->IsCrouching())
			{
				Bits.Add(TEXT("Crouching"));
			}
		}
		return FText::FromString(FString::Join(Bits, TEXT("   |   ")));
	}

	// ---- crosshair + prompt
	const ATrainerPartActor* FocusPart() const
	{
		const ATrainerDesktopController* C = PC();
		return C ? Cast<ATrainerPartActor>(C->GetFocus()) : nullptr;
	}
	bool WorkPrompt(FString& T, FString& D, bool& bMouse) const
	{
		const ATrainerProcedureManager* M = Mgr();
		return M && M->GetHandsOn() && M->GetHandsOn()->GetDesktopPrompt(FocusPart(), T, D, bMouse);
	}
	bool HasPrompt() const { FString T, D; bool b; return FocusPart() || WorkPrompt(T, D, b); }
	FText GetPromptKey() const { FString T, D; bool b = false; return WorkPrompt(T, D, b) && b ? LOCTEXT("LMB", "LEFT MOUSE") : LOCTEXT("E", "E"); }
	FOptionalSize GetDotSize() const { return HasPrompt() ? 10.f : 6.f; }
	FSlateColor GetDotColor() const { return HasPrompt() ? CAccent : FLinearColor(1, 1, 1, 0.75f); }
	EVisibility PromptVisible() const { return HasPrompt() ? EVisibility::Visible : EVisibility::Collapsed; }
	FText GetPrompt() const { FString T, D; bool b; if (WorkPrompt(T, D, b)) { return FText::FromString(T); } const ATrainerPartActor* P = FocusPart(); return P ? FText::FromString(P->GetNextPrompt()) : FText::GetEmpty(); }
	FText GetPromptPart() const { FString T, D; bool b; if (WorkPrompt(T, D, b)) { return FText::FromString(D); } const ATrainerPartActor* P = FocusPart(); return P ? FText::FromString(P->DisplayName) : FText::GetEmpty(); }

	// ---- toast
	void Msg(FString& T, FLinearColor& C, float& Age) const
	{
		T.Reset();
		Age = 1000.f;
		if (const ATrainerProcedureManager* M = Mgr())
		{
			M->GetLastMessage(T, C, Age);
		}
	}
	float Life() const { return Owner.IsValid() ? Owner->MessageSeconds : 7.f; }
	EVisibility ToastVisible() const
	{
		FString T; FLinearColor C; float Age;
		Msg(T, C, Age);
		return (!T.IsEmpty() && Age < Life()) ? EVisibility::Visible : EVisibility::Collapsed;
	}
	FText GetToast() const { FString T; FLinearColor C; float Age; Msg(T, C, Age); return FText::FromString(T); }
	FSlateColor GetToastColor() const { FString T; FLinearColor C = CText; float Age; Msg(T, C, Age); return C; }
	FSlateColor GetToastBack() const
	{
		FString T; FLinearColor C = CText; float Age;
		Msg(T, C, Age);
		// Tint the panel a little with the message colour (orange for warnings, green for good news).
		return FLinearColor(CPanel.R + C.R * 0.06f, CPanel.G + C.G * 0.06f, CPanel.B + C.B * 0.06f, 0.90f);
	}
	FLinearColor GetToastFade() const
	{
		FString T; FLinearColor C; float Age;
		Msg(T, C, Age);
		const float In = FMath::Clamp(Age / 0.15f, 0.f, 1.f);
		const float Out = FMath::Clamp((Life() - Age) / 0.8f, 0.f, 1.f);
		return FLinearColor(1, 1, 1, FMath::Min(In, Out));
	}
};

ATrainerDesktopController* ATrainerDesktopHUD::GetTrainerController() const
{
	return Cast<ATrainerDesktopController>(GetOwningPlayerController());
}

ATrainerProcedureManager* ATrainerDesktopHUD::GetManager() const
{
	const ATrainerDesktopController* PC = GetTrainerController();
	return PC ? PC->GetManager() : nullptr;
}

ATrainerLineFlow* ATrainerDesktopHUD::GetFlow() const
{
	if (!Flow.IsValid() && GetWorld())
	{
		for (TActorIterator<ATrainerLineFlow> It(GetWorld()); It; ++It)
		{
			Flow = *It;
			break;
		}
	}
	return Flow.Get();
}

void ATrainerDesktopHUD::BeginPlay()
{
	Super::BeginPlay();
	UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!VC)
	{
		return;
	}
	Hud = SNew(STrainerHud).Owner(this);
	Root = SNew(SWeakWidget).PossiblyNullContent(Hud);
	VC->AddViewportWidgetContent(Root.ToSharedRef(), 10);
}

void ATrainerDesktopHUD::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Root.IsValid())
	{
		if (UGameViewportClient* VC = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
		{
			VC->RemoveViewportWidgetContent(Root.ToSharedRef());
		}
	}
	Root.Reset();
	Hud.Reset();
	Super::EndPlay(Reason);
}

#undef LOCTEXT_NAMESPACE
