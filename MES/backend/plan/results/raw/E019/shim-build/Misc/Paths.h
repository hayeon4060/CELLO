#pragma once
#include "HAL/FileManager.h"
struct FPaths{ static FString Combine(const FString&a,const FString&b){return a+"/"+b;} template<class...R>static FString Combine(const FString&a,const FString&b,const FString&c,const R&...r){return Combine(Combine(a,b),c,r...);}
 static FString ProjectDir(){return getenv("PROJ");}static FString ProjectSavedDir(){return getenv("SAVED");}static FString ConvertRelativePathToFull(const FString&a){return a;}static bool FileExists(const FString&a){return IFileManager::Get().FileExists(*a);}
 static FString GetPath(const FString&a){return a.S.substr(0,a.S.rfind('/'));}static FString GetCleanFilename(const FString&a){auto p=a.S.rfind('/');return p==std::string::npos?a:FString(a.S.substr(p+1));}};
