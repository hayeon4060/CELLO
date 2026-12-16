#include "CELLOMesClient.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FCELLOMesClient::FCELLOMesClient(const FString& InBaseUrl)
	: BaseUrl(InBaseUrl)
{
}

void FCELLOMesClient::GetCompare(const FString& CompareId, FCELLOJsonResponseDelegate OnComplete)
{
	SendGet(FString::Printf(TEXT("/compares/%s"), *CompareId), OnComplete);
}

void FCELLOMesClient::GetRunWorkOrders(const FString& RunId, FCELLOJsonResponseDelegate OnComplete)
{
	SendGet(FString::Printf(TEXT("/runs/%s/work-orders"), *RunId), OnComplete);
}

void FCELLOMesClient::GetRunLayout(const FString& RunId, FCELLOJsonResponseDelegate OnComplete)
{
	SendGet(FString::Printf(TEXT("/runs/%s/layout"), *RunId), OnComplete);
}

void FCELLOMesClient::PostRunActuals(const FString& RunId, const TArray<FCELLOSimEvent>& Events, double SimTime, bool bPaused, float Speed, FCELLOJsonResponseDelegate OnComplete)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();

	TSharedRef<FJsonObject> Clock = MakeShared<FJsonObject>();
	Clock->SetNumberField(TEXT("t"), SimTime);
	Clock->SetBoolField(TEXT("paused"), bPaused);
	Clock->SetNumberField(TEXT("speed"), Speed);
	Root->SetObjectField(TEXT("clock"), Clock);

	TArray<TSharedPtr<FJsonValue>> EventArray;
	for (const FCELLOSimEvent& Ev : Events)
	{
		TSharedRef<FJsonObject> EvObj = MakeShared<FJsonObject>();
		EvObj->SetNumberField(TEXT("t"), Ev.Time);
		EvObj->SetStringField(TEXT("kind"), Ev.Kind);
		if (!Ev.VehicleId.IsEmpty()) EvObj->SetStringField(TEXT("vehicleId"), Ev.VehicleId);
		if (!Ev.CellId.IsEmpty()) EvObj->SetStringField(TEXT("cellId"), Ev.CellId);
		if (!Ev.AgvId.IsEmpty()) EvObj->SetStringField(TEXT("agvId"), Ev.AgvId);
		if (!Ev.Route.IsEmpty()) EvObj->SetStringField(TEXT("route"), Ev.Route);
		if (Ev.Distance > 0.0) EvObj->SetNumberField(TEXT("distance"), Ev.Distance);
		EventArray.Add(MakeShared<FJsonValueObject>(EvObj));
	}
	Root->SetArrayField(TEXT("events"), EventArray);

	FString Body;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	FJsonSerializer::Serialize(Root, Writer);

	SendPost(FString::Printf(TEXT("/runs/%s/actuals"), *RunId), Body, OnComplete);
}

void FCELLOMesClient::SendGet(const FString& Path, FCELLOJsonResponseDelegate OnComplete)
{
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(BaseUrl + Path);
	Req->SetVerb(TEXT("GET"));
	Req->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr, FHttpResponsePtr Res, bool bOk)
	{
		const bool bSuccess = bOk && Res.IsValid() && EHttpResponseCodes::IsOk(Res->GetResponseCode());
		OnComplete.ExecuteIfBound(bSuccess, Res.IsValid() ? Res->GetContentAsString() : FString());
	});
	Req->ProcessRequest();
}

void FCELLOMesClient::SendPost(const FString& Path, const FString& Body, FCELLOJsonResponseDelegate OnComplete)
{
	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Req = FHttpModule::Get().CreateRequest();
	Req->SetURL(BaseUrl + Path);
	Req->SetVerb(TEXT("POST"));
	Req->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Req->SetContentAsString(Body);
	Req->OnProcessRequestComplete().BindLambda([OnComplete](FHttpRequestPtr, FHttpResponsePtr Res, bool bOk)
	{
		const bool bSuccess = bOk && Res.IsValid() && EHttpResponseCodes::IsOk(Res->GetResponseCode());
		OnComplete.ExecuteIfBound(bSuccess, Res.IsValid() ? Res->GetContentAsString() : FString());
	});
	Req->ProcessRequest();
}
