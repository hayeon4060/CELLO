#include "CELLOCellCard.h"

#include "Brushes/SlateColorBrush.h"
#include "Engine/Texture2D.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// 카드 그림 크기(px). 서 있을 때 1 px = StandScale cm
	const FVector2D CardSize(860.0, 420.0);
	constexpr float RingBox = 356.f;          // 원형 진행도가 들어가는 칸
	constexpr float RingWidth = 28.f;
	const FVector2D PictureSize(276.0, 138.0); // 고리 안쪽 원(지름 약 296)에 들어가는 크기. 사진 모서리는 비어 있다
	constexpr double StandScale = 0.82;       // 가로 약 7 m
	constexpr double FlatScale = 0.65;        // 고리 안쪽 빈 자리(9.8 x 6.3 m)에 어느 방향으로 돌아도 들어가는 크기(대각선 6.2 m). 고리의 상태 색을 가리지 않는다
	constexpr float Glow = 3.5f;
	// 멀리서도 읽히게, 이 거리(cm)보다 멀면 거리에 맞춰 키운다(최대 FarGrow배)
	constexpr double FarStart = 2600.0;
	constexpr double FarGrow = 1.4;
	constexpr double StandGap = 70.0;         // 천장에서 카드 아래 끝까지(cm)
	constexpr double FlatGap = 8.0;           // 누웠을 때 고리 윗면에서 띄우는 높이(cm). 높이 띄우면 비스듬히 볼 때 고리를 가린다
	constexpr double FlatAbove = 60.0;        // 카메라가 이 각도(도)보다 가파르게 내려다보면 눕힌다
	constexpr double FlatBelow = 54.0;        // 이 각도 아래로 내려오면 다시 세운다(경계에서 떨지 않게 차이를 둔다)
	constexpr double FlipSpeed = 3.5;         // 눕고 서는 빠르기(1/초)
}

/** 반투명한 판 뒤로 밝은 공장이 비쳐도 읽히게 글자에 검은 테두리를 두른다. */
static FSlateFontInfo CardFont(int32 Size)
{
	FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", Size);
	Font.OutlineSettings = FFontOutlineSettings(3, FLinearColor(0.f, 0.f, 0.f, 1.f));
	return Font;
}

/** 가운데가 뚫린 원형 진행도. 12시에서 시작해 시계 방향으로 찬다. */
class SCELLOCardRing : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCELLOCardRing) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&) {}

	void Set(float InPercent, const FLinearColor& InColor)
	{
		Percent = InPercent;
		Color = InColor;
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(RingBox, RingBox); }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
		int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FVector2f Size(Geometry.GetLocalSize());
		const FVector2f Center = Size * 0.5f;
		const float Radius = (FMath::Min(Size.X, Size.Y) - RingWidth) * 0.5f - 2.f;
		const auto Arc = [&](float Portion, const FLinearColor& Tint, int32 Layer)
		{
			if (Portion <= 0.f)
			{
				return;
			}
			const int32 Steps = FMath::Max(2, FMath::CeilToInt32(120.f * Portion));
			TArray<FVector2f> Points;
			Points.Reserve(Steps + 1);
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				// 화면은 y가 아래로 자라므로 (sin, -cos)가 12시에서 시계 방향이다.
				const float Angle = UE_TWO_PI * Portion * Step / Steps;
				Points.Add(Center + FVector2f(FMath::Sin(Angle), -FMath::Cos(Angle)) * Radius);
			}
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Tint, true, RingWidth);
		};
		Arc(1.f, FLinearColor(0.f, 0.f, 0.f, 0.45f), LayerId);
		Arc(Percent, Color, LayerId + 1);
		return LayerId + 1;
	}

private:
	float Percent = 0.f;
	FLinearColor Color = FLinearColor::White;
};

void UCELLOCellCard::Build()
{
	SetWidgetSpace(EWidgetSpace::World);
	SetDrawSize(CardSize);
	SetPivot(FVector2D(0.5, 0.5));
	// 반투명한 회색 판. 어두운 판에서는 차 사진이 묻혀 보이지 않았고, 비치지 않는 판은 위에서 볼 때 셀 안을 가렸다.
	SetBlendMode(EWidgetBlendMode::Transparent);
	SetTwoSided(true);
	SetBackgroundColor(FLinearColor::Transparent);
	// 공장 조명이 밝아 화면 노출이 낮다. 그대로 두면 흰 글자가 회색으로 보여서 밝기를 올린다.
	SetTintColorAndOpacity(FLinearColor(Glow, Glow, Glow, 1.f));
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	bReceivesDecals = false;
	// 내용이 바뀔 때만 다시 그린다(카드 12장을 매 프레임 그리지 않는다).
	SetManuallyRedraw(true);

	Background = FSlateColorBrush(FLinearColor(0.2f, 0.21f, 0.23f, 0.8f));
	PictureBrush = FSlateNoResource();
	PictureBrush.ImageSize = PictureSize;

	const FSlateColor Soft(FLinearColor::White);
	SetSlateWidget(
		SNew(SBorder).BorderImage(&Background).Padding(FMargin(34.f, 28.f, 28.f, 28.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SAssignNew(ProcessText, STextBlock).Font(CardFont(32)).ColorAndOpacity(Soft)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 16.f, 0.f, 0.f)
				[
					SAssignNew(IdText, STextBlock).Font(CardFont(38)).ColorAndOpacity(FLinearColor::White)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 16.f, 0.f, 0.f)
				[
					SAssignNew(CarText, STextBlock).Font(CardFont(32)).ColorAndOpacity(FLinearColor::White)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 22.f, 0.f, 0.f)
				[
					SAssignNew(PhaseText, STextBlock).Font(CardFont(32)).ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(RingBox).HeightOverride(RingBox)
				[
					SNew(SOverlay)
					+ SOverlay::Slot()
					[
						SAssignNew(Ring, SCELLOCardRing)
					]
					+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(PictureSize.X).HeightOverride(PictureSize.Y)
						[
							SAssignNew(Image, SImage).Image(&PictureBrush)
						]
					]
				]
			]
		]);
}

void UCELLOCellCard::SetContent(const FString& Process, const FString& VehicleId, const FString& CarName, const FString& Phase, float Progress, const FLinearColor& Color, UTexture2D* InPicture)
{
	const int32 NewPercent = FMath::Clamp(FMath::FloorToInt32(Progress * 100.f), 0, 100);
	const FString Text = Process + TEXT("|") + VehicleId + TEXT("|") + CarName + TEXT("|") + Phase;
	if (Text == ShownText && NewPercent == ShownPercent && Color == ShownColor && InPicture == Picture)
	{
		return;
	}
	ShownText = Text;
	ShownPercent = NewPercent;
	ShownColor = Color;
	if (!ProcessText.IsValid())
	{
		return;
	}
	ProcessText->SetText(FText::FromString(Process));
	IdText->SetText(FText::FromString(VehicleId));
	CarText->SetText(FText::FromString(CarName));
	PhaseText->SetText(FText::FromString(FString::Printf(TEXT("%s %d%%"), *Phase, NewPercent)));
	Ring->Set(NewPercent / 100.f, Color);
	if (InPicture != Picture)
	{
		Picture = InPicture;
		if (Picture)
		{
			PictureBrush = FSlateBrush();
			PictureBrush.SetResourceObject(Picture);
		}
		else
		{
			PictureBrush = FSlateNoResource();
		}
		PictureBrush.ImageSize = PictureSize;
		Image->SetImage(&PictureBrush);
	}
	RequestRedraw();
}

void UCELLOCellCard::Place(const FVector& Roof, double RingTop, const FVector& CameraLocation, const FRotator& CameraRotation, double RealSeconds)
{
	// 카메라가 내려다보는 각도로 정한다. 카드마다 따로 재면 위에서 볼 때 화면 가장자리 카드만 서 있게 된다.
	const double Elevation = -CameraRotation.Pitch;
	bFlat = bFlat ? Elevation > FlatBelow : Elevation > FlatAbove;
	Flat = FMath::FInterpConstantTo(Flat, bFlat ? 1.0 : 0.0, RealSeconds, FlipSpeed);
	// 부드럽게 시작하고 끝낸다.
	const double Alpha = FMath::SmoothStep(0.0, 1.0, Flat);

	const double Stand = StandScale * FMath::Clamp(FVector::Dist(CameraLocation, Roof) / FarStart, 1.0, FarGrow);
	const FVector StandLocation = Roof + FVector(0.0, 0.0, StandGap + CardSize.Y * Stand * 0.5);
	// 땅에 수직으로 서서 공장 남쪽(+Y)을 본다. 카메라가 남쪽을 향해 보고 있으면(카드 뒤쪽) 글자가 뒤집혀 보이므로 돌려 세운다.
	const double LookY = CameraRotation.Vector().Y;
	bFaceNorth = bFaceNorth ? LookY > -0.15 : LookY > 0.15;
	const FQuat StandRotation = FRotator(0.0, bFaceNorth ? -90.0 : 90.0, 0.0).Quaternion();

	// 누우면 글자 위쪽이 화면 위쪽을 향하게 돌린다.
	FVector Top = CameraRotation.Quaternion().GetUpVector();
	Top.Z = 0.0;
	if (!Top.Normalize())
	{
		Top = CameraRotation.Quaternion().GetForwardVector().GetSafeNormal2D();
	}
	const FVector FlatLocation(Roof.X, Roof.Y, RingTop + FlatGap);
	const FQuat FlatRotation = FRotationMatrix::MakeFromXZ(FVector::UpVector, Top.IsNearlyZero() ? FVector::ForwardVector : Top).ToQuat();

	SetWorldLocationAndRotation(FMath::Lerp(StandLocation, FlatLocation, Alpha), FQuat::Slerp(StandRotation, FlatRotation, Alpha));
	SetWorldScale3D(FVector(FMath::Lerp(Stand, FlatScale, Alpha)));
}
