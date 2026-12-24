// 셀 열마다 화면 위에 뜨는 공정 이름표(1 트림 ~ 5 검차). 화면 UI라 어느 시점에서 봐도 글자가 바로 서 있다.
#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SCompoundWidget.h"

class SOverlay;

class SCELLOProcessLabels : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCELLOProcessLabels) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, UWorld* InWorld);

	/**
	 * 이름표를 하나 더한다. 번호는 더한 순서대로 붙는다.
	 * @param Name 크게 보일 이름
	 * @param Code 셀 이름의 앞부분(TRIM-01의 TRIM). 셀 카드와 짝을 찾을 수 있게 작게 붙인다
	 * @param Spot 이름표가 따라다닐 공장 안의 자리
	 */
	void Add(const FString& Name, const FString& Code, const FVector& Spot);

	/** 카메라가 이번 프레임에 옮겨 간 뒤에 불려서, 화면을 끌어도 이름표가 밀리지 않는다. */
	virtual void Tick(const FGeometry& Geometry, const double CurrentTime, const float DeltaTime) override;

private:
	struct FLabel
	{
		TSharedPtr<SWidget> Widget;
		FVector Spot = FVector::ZeroVector;
	};
	TArray<FLabel> Labels;
	TSharedPtr<SOverlay> Overlay;
	TWeakObjectPtr<UWorld> World;
	FSlateBrush PanelBrush;
	FSlateBrush BadgeBrush;
};
