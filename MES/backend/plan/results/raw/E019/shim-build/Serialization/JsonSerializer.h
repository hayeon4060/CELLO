#pragma once
#include "Dom/JsonObject.h"
template<class T=char> struct TJsonReader{std::string S;}; template<class T=char> struct TJsonReaderFactory{static TJsonReader<> Create(const FString&s){return {s.S};}};
template<class T=char> struct TJsonWriter{FString*O;}; template<class T=char> struct TJsonWriterFactory{static TSharedRef<TJsonWriter<>> Create(FString*o){return std::make_shared<TJsonWriter<>>(TJsonWriter<>{o});}};
struct FJsonSerializer{
 struct Ps{const std::string&s;size_t i=0;bool ok=true;void w(){while(i<s.size()&&isspace((unsigned char)s[i]))i++;}
  std::string str(){std::string r;i++;while(i<s.size()&&s[i]!='"'){if(s[i]=='\\'){i++;char c=s[i++];if(c=='n')r+='\n';else if(c=='t')r+='\t';else if(c=='r')r+='\r';else if(c=='u'){unsigned u=std::stoul(s.substr(i,4),0,16);i+=4;if(u<0x80)r+=(char)u;else if(u<0x800){r+=(char)(0xC0|u>>6);r+=(char)(0x80|(u&63));}else{r+=(char)(0xE0|u>>12);r+=(char)(0x80|(u>>6&63));r+=(char)(0x80|(u&63));}}else r+=c;}else r+=s[i++];}if(i>=s.size())ok=false;i++;return r;}
  std::shared_ptr<FJsonValue> val(){w();auto v=std::make_shared<FJsonValue>();if(i>=s.size()){ok=false;return v;}char c=s[i];
   if(c=='{'){v->Type=EJson::Object;auto o=std::make_shared<FJsonObject>();v->O=o;i++;w();if(s[i]=='}'){i++;return v;}while(ok){w();if(i>=s.size()||s[i]!='"'){ok=false;break;}auto k=str();w();if(s[i]!=':'){ok=false;break;}i++;o->Values.Add(FString(k),TSharedPtr<FJsonValue>(val()));w();if(s[i]==','){i++;continue;}if(s[i]=='}'){i++;break;}ok=false;}}
   else if(c=='['){v->Type=EJson::Array;i++;w();if(s[i]==']'){i++;return v;}while(ok){v->A.Add(TSharedPtr<FJsonValue>(val()));w();if(s[i]==','){i++;continue;}if(s[i]==']'){i++;break;}ok=false;}}
   else if(c=='"'){v->Type=EJson::String;v->St=str();}
   else if(!s.compare(i,4,"true")){v->Type=EJson::Boolean;v->B=true;i+=4;}else if(!s.compare(i,5,"false")){v->Type=EJson::Boolean;i+=5;}else if(!s.compare(i,4,"null")){i+=4;}
   else{char*e;v->Type=EJson::Number;v->N=strtod(s.c_str()+i,&e);if(e==s.c_str()+i)ok=false;i=e-s.c_str();}return v;}};
 static bool Deserialize(const TJsonReader<>&r,TSharedPtr<FJsonObject>&o){Ps p{r.S};auto v=p.val();if(!p.ok||v->Type!=EJson::Object)return false;o=v->O;return true;}
 static void W(const FJsonValue&v,std::string&o){char b[64];switch(v.Type){case EJson::Object:Wo(*v.O,o);break;case EJson::Array:o+='[';for(int i=0;i<v.A.Num();i++){if(i)o+=',';W(*v.A[i],o);}o+=']';break;case EJson::String:o+='"'+v.St.S+'"';break;case EJson::Number:snprintf(b,64,"%.17g",v.N);o+=b;break;case EJson::Boolean:o+=v.B?"true":"false";break;default:o+="null";}}
 static void Wo(const FJsonObject&x,std::string&o){o+='{';bool f=true;for(auto&p:x.Values){if(!f)o+=',';f=false;o+='"'+p.Key.S+"\":";W(*p.Value,o);}o+='}';}
 static bool Serialize(const TSharedRef<FJsonObject>&x,const TSharedRef<TJsonWriter<>>&w){Wo(*x,w->O->S);return true;}};
