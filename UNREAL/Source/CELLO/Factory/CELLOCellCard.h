// 셀 위에 서 있는 정보 카드. 왼쪽에 공정·차 id·차종, 오른쪽에 원형 진행도와 그 안에 이 공정을 마친 차의 옆모습을 보여 준다.
// 보통은 땅에 수직으로 서서 공장 남쪽을 보고, 카메라가 위에서 내려다보면 셀 천장 고리 위에 눕는다. 누워도 아래쪽은 남쪽이다.
#pragma once

#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "CELLOCellCard.generated.h"

class SBorder;
class SImage;
class SCELLOCardRing;
class STextBlock;
class UTexture2D;

UCLASS()
class UCELLOCellCard : public UWidgetComponent
{
	GENERATED_BODY()

public:
	/** 등록(RegisterComponent)하기 전에 한 번 부른다. */
	void Build();

	/** 바뀐 것이 있을 때만 다시 그린다. Progress는 0~1. Picture가 없으면 사진 자리를 비운다. */
	void SetContent(const FString& Process, const FString& VehicleId, const FString& CarName, const FString& Phase, float Progress, const FLinearColor& Color, UTexture2D* InPicture);

	/**
	 * 카드 자리와 방향을 정한다.
	 * @param Roof 셀 가운데, 셀에서 가장 높은 곳(표시판 위). 서 있을 때 이 위에 뜬다
	 * @param RingTop 천장 고리 윗면 높이. 누울 때 이 높이 바로 위에 놓인다
	 * @param RealSeconds 배속과 상관없는 프레임 시간
	 */
	void Place(const FVector& Roof, double RingTop, const FVector& CameraLocation, const FRotator& CameraRotation, double RealSeconds);

private:
	TSharedPtr<STextBlock> ProcessText;
	TSharedPtr<STextBlock> IdText;
	TSharedPtr<STextBlock> CarText;
	TSharedPtr<STextBlock> PhaseText;
	TSharedPtr<SBorder> PhaseBox;
	TSharedPtr<SCELLOCardRing> Ring;
	TSharedPtr<SImage> Image;

	FSlateBrush Background;
	FSlateBrush PhaseBrush;
	FSlateBrush DiscBrush;
	FSlateBrush PictureBrush;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> Picture;

	FString ShownText;
	int32 ShownPercent = -1;
	FLinearColor ShownColor = FLinearColor::Transparent;

	bool bFlat = false;
	/** 카메라가 북쪽에서 남쪽을 볼 때는 글자가 뒤집혀 보이지 않게 북쪽을 본다 */
	bool bFaceNorth = false;
	/** 0 = 서 있음, 1 = 천장에 누움 */
	double Flat = 0.0;
};
