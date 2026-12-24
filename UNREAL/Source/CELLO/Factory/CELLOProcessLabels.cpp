#include "CELLOProcessLabels.h"

#include "Blueprint/WidgetLayoutLibrary.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// VARION 로고의 남색과 하늘색
	const FLinearColor LabelPanelColor(0.004f, 0.012f, 0.045f, 0.88f);
	const FLinearColor LabelAccentColor(0.09f, 0.55f, 1.f);
	const FLinearColor LabelOutlineColor(0.09f, 0.55f, 1.f, 0.55f);
	constexpr float LabelBadge = 40.f;
	// 위에서 공장 전체를 볼 때(1 cm = 약 0.116 px) 원래 크기. 멀면 작게 그려 뒤쪽 이름표끼리 겹치지 않게 한다.
	constexpr double LabelFullPixelsPerCm = 0.116;
	constexpr double LabelFarPower = 1.5;
	constexpr double LabelMinScale = 0.5;
	constexpr double LabelMaxScale = 1.15;
	constexpr double LabelGap = 4.0;        // 비켜 줄 때 두는 틈(px)
}

static FSlateFontInfo LabelFont(float Size)
{
	// 엔진 기본 글꼴은 게임 창에서 한글이 가늘다. 엔진에 든 나눔고딕이 있으면 쓰고, 없으면(패키지 빌드) 기본 글꼴로 보인다.
	static const FString Path = FPaths::EngineContentDir() / TEXT("Editor/Slate/Fonts/NanumGothicExtraBold.ttf");
	static const bool bFound = IFileManager::Get().FileExists(*Path);
	return bFound ? FSlateFontInfo(Path, Size) : FCoreStyle::GetDefaultFontStyle("Bold", Size);
}

void SCELLOProcessLabels::Construct(const FArguments& Args, UWorld* InWorld)
{
	World = InWorld;
	PanelBrush = FSlateRoundedBoxBrush(LabelPanelColor, 16.f, LabelOutlineColor, 1.5f);
	BadgeBrush = FSlateRoundedBoxBrush(LabelAccentColor, LabelBadge * 0.5f);
	SetVisibility(EVisibility::HitTestInvisible);
	SetCanTick(true);
	ChildSlot[SAssignNew(Overlay, SOverlay)];
}

void SCELLOProcessLabels::Add(const FString& Name, const FString& Code, const FVector& Spot)
{
	FSlateFontInfo CodeFont = LabelFont(11.f);
	CodeFont.LetterSpacing = 120;
	FLabel& Label = Labels.AddDefaulted_GetRef();
	Label.Spot = Spot;
	Overlay->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top)
	[
		SAssignNew(Label.Widget, SBorder).BorderImage(&PanelBrush).Padding(FMargin(12.f, 8.f, 20.f, 8.f)).Visibility(EVisibility::Hidden)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(LabelBadge).HeightOverride(LabelBadge)
				[
					SNew(SBorder).BorderImage(&BadgeBrush).Padding(0.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Text(FText::AsNumber(Labels.Num())).Font(LabelFont(18.f)).ColorAndOpacity(FLinearColor::White)
					]
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12.f, 0.f, 0.f, 0.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(Name)).Font(LabelFont(24.f)).ColorAndOpacity(FLinearColor::White)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(Code)).Font(CodeFont).ColorAndOpacity(LabelAccentColor)
				]
			]
		]
	];
}

void SCELLOProcessLabels::Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime)
{
	const APlayerController* Player = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
	const APlayerCameraManager* Camera = Player ? Player->PlayerCameraManager.Get() : nullptr;
	const FVector2D Screen(Geometry.GetLocalSize());
	struct FShown
	{
		SWidget* Widget = nullptr;
		FVector2D At = FVector2D::ZeroVector;
		double Depth = 0.0;
	};
	TArray<FShown, TInlineAllocator<8>> Shown;
	for (const FLabel& Label : Labels)
	{
		FVector2D At;
		const double Depth = Camera ? (Label.Spot - Camera->GetCameraLocation()) | Camera->GetCameraRotation().Vector() : 0.0;
		// 자리가 화면 밖이면 숨긴다.
		const bool bShow = Depth > 1.0 && !Label.Widget->GetDesiredSize().IsZero()
			&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Label.Spot, At, false)
			&& At.X > 0.0 && At.Y > 0.0 && At.X < Screen.X && At.Y < Screen.Y;
		Label.Widget->SetVisibility(bShow ? EVisibility::HitTestInvisible : EVisibility::Hidden);
		if (bShow)
		{
			Shown.Add({ Label.Widget.Get(), At, Depth });
		}
	}
	// 가까운 것부터 자리를 잡고, 뒤쪽 이름표가 겹치면 위로 비켜 준다.
	Shown.StableSort([](const FShown& A, const FShown& B) { return A.Depth < B.Depth; });
	TArray<FBox2D, TInlineAllocator<8>> Placed;
	for (const FShown& Item : Shown)
	{
		const FVector2D Size(Item.Widget->GetDesiredSize());
		const double PixelsPerCm = Screen.X * 0.5 / (Item.Depth * FMath::Tan(FMath::DegreesToRadians(Camera->GetFOVAngle() * 0.5)));
		const double Scale = FMath::Clamp(FMath::Pow(PixelsPerCm / LabelFullPixelsPerCm, LabelFarPower), LabelMinScale, LabelMaxScale);
		const FVector2D Half = Size * Scale * 0.5;
		FVector2D At = Item.At;
		for (const FBox2D& Box : Placed)
		{
			if (Box.Intersect(FBox2D(At - Half, At + Half)))
			{
				At.Y = Box.Min.Y - Half.Y - LabelGap;
			}
		}
		Placed.Add(FBox2D(At - Half, At + Half));
		Item.Widget->SetRenderTransformPivot(FVector2D(0.5, 0.5));
		Item.Widget->SetRenderTransform(FSlateRenderTransform(static_cast<float>(Scale), At - Size * 0.5));
	}
}
