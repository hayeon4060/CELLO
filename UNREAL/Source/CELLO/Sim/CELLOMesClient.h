#pragma once

#include "CoreMinimal.h"
#include "CELLOSimTypes.h"

DECLARE_DELEGATE_TwoParams(FCELLOJsonResponseDelegate, bool /*bSuccess*/, const FString& /*ResponseBody*/);

/**
 * MES 백엔드(http://<시연 PC>:8080/api)와 HTTP JSON 통신을 담당한다.
 */
class FCELLOMesClient
{
public:
	explicit FCELLOMesClient(const FString& InBaseUrl = TEXT("http://localhost:8080/api"));

	void SetBaseUrl(const FString& InBaseUrl) { BaseUrl = InBaseUrl; }
	const FString& GetBaseUrl() const { return BaseUrl; }

	void GetCompare(const FString& CompareId, FCELLOJsonResponseDelegate OnComplete);
	void GetRunWorkOrders(const FString& RunId, FCELLOJsonResponseDelegate OnComplete);
	void GetRunLayout(const FString& RunId, FCELLOJsonResponseDelegate OnComplete);
	void PostRunActuals(const FString& RunId, int32 Seq, TConstArrayView<FCELLOSimEvent> Events, double SimTime, bool bPaused, float Speed, FCELLOJsonResponseDelegate OnComplete);

	void PostStart(const FString& RunId, FCELLOJsonResponseDelegate Callback);
	void PostComplete(const FString& RunId, int32 LastSeq, double EndTime, FCELLOJsonResponseDelegate Callback);

private:
	void SendGet(const FString& Path, FCELLOJsonResponseDelegate OnComplete);
	void SendPost(const FString& Path, const FString& Body, FCELLOJsonResponseDelegate OnComplete);

	FString BaseUrl;
};
