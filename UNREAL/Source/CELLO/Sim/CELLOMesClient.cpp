#include "CELLOMesClient.h"
#include "CELLOSimExport.h"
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

void FCELLOMesClient::PostRunActuals(const FString& RunId, int32 Seq, TConstArrayView<FCELLOSimEvent> Events, double SimTime, bool bPaused, float Speed, FCELLOJsonResponseDelegate OnComplete)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();

	TSharedRef<FJsonObject> Clock = MakeShared<FJsonObject>();
	Clock->SetNumberField(TEXT("t"), SimTime);
	Clock->SetBoolField(TEXT("paused"), bPaused);
	Clock->SetNumberField(TEXT("speed"), Speed);
	Root->SetObjectField(TEXT("clock"), Clock);

	Root->SetNumberField(TEXT("seq"), Seq);
	Root->SetArrayField(TEXT("events"), CELLOSimExport::EventValues(Events));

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
	Req->SetTimeout(5.f);
	if (!Req->ProcessRequest())
	{
		Req->OnProcessRequestComplete().Unbind();
		OnComplete.ExecuteIfBound(false, FString());
	}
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
	Req->SetTimeout(5.f);
	if (!Req->ProcessRequest())
	{
		Req->OnProcessRequestComplete().Unbind();
		OnComplete.ExecuteIfBound(false, FString());
	}
}

void FCELLOMesClient::PostStart(const FString& RunId, FCELLOJsonResponseDelegate Callback)
{
	SendPost(FString::Printf(TEXT("/runs/%s/start"), *RunId), TEXT("{}"), Callback);
}

void FCELLOMesClient::PostComplete(const FString& RunId, int32 LastSeq, double EndTime, FCELLOJsonResponseDelegate Callback)
{
	const FString Body = FString::Printf(TEXT("{\"status\":\"completed\",\"endT\":%.6f,\"lastSeq\":%d}"), EndTime, LastSeq);
	SendPost(FString::Printf(TEXT("/runs/%s/complete"), *RunId), Body, Callback);
}
