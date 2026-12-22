#pragma once
#include "CoreMinimal.h"
enum class EJson{None,Null,String,Number,Boolean,Array,Object};
struct FJsonObject;
struct FJsonValue{EJson Type=EJson::Null;double N=0;FString St;bool B=false;TArray<TSharedPtr<FJsonValue>> A;TSharedPtr<FJsonObject> O;
 double AsNumber()const{return N;}FString AsString()const{return St;}const TArray<TSharedPtr<FJsonValue>>&AsArray()const{return A;}const TSharedPtr<FJsonObject>&AsObject()const{return O;}};
struct FJsonValueObject:FJsonValue{FJsonValueObject(TSharedPtr<FJsonObject> o){Type=EJson::Object;O=o;}};
struct FJsonObject{TMap<FString,TSharedPtr<FJsonValue>> Values;
 const FJsonValue*G(const char*f,EJson t)const{auto*v=Values.Find(f);return v&&(*v)->Type==t?v->Get():nullptr;}
 const FJsonValue&C(const char*f,EJson t)const{auto*v=G(f,t);static FJsonValue Z;if(!v){fprintf(stderr,"없는 필드 %s ",f);return Z;}return *v;}
 bool HasField(const char*f)const{return Values.Contains(f);} template<EJson T>bool HasTypedField(const char*f)const{return G(f,T);}
 double GetNumberField(const char*f)const{return C(f,EJson::Number).N;}FString GetStringField(const char*f)const{return C(f,EJson::String).St;}const TArray<TSharedPtr<FJsonValue>>&GetArrayField(const char*f)const{return C(f,EJson::Array).A;}const TSharedPtr<FJsonObject>&GetObjectField(const char*f)const{return C(f,EJson::Object).O;}
 bool TryGetNumberField(const char*f,double&o)const{auto*v=G(f,EJson::Number);if(v)o=v->N;return v;}bool TryGetStringField(const char*f,FString&o)const{auto*v=G(f,EJson::String);if(v)o=v->St;return v;}
 bool TryGetArrayField(const char*f,const TArray<TSharedPtr<FJsonValue>>*&o)const{auto*v=G(f,EJson::Array);if(v)o=&v->A;return v;}bool TryGetObjectField(const char*f,const TSharedPtr<FJsonObject>*&o)const{auto*v=G(f,EJson::Object);if(v)o=&v->O;return v;}
 bool TryGetStringArrayField(const char*f,TArray<FString>&o)const{auto*v=G(f,EJson::Array);if(!v)return false;o.Reset();for(auto&x:v->A)o.Add(x->St);return true;}
 TSharedPtr<FJsonValue> N(EJson t){auto v=std::make_shared<FJsonValue>();v->Type=t;return v;}
 void SetNumberField(const char*f,double d){auto v=N(EJson::Number);v->N=d;Values.Add(f,v);}void SetStringField(const char*f,const FString&s){auto v=N(EJson::String);v->St=s;Values.Add(f,v);}void SetArrayField(const char*f,const TArray<TSharedPtr<FJsonValue>>&a){auto v=N(EJson::Array);v->A=a;Values.Add(f,v);}};
