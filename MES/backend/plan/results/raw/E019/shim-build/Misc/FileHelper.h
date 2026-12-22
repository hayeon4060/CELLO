#pragma once
#include "CoreMinimal.h"
#include <fstream>
#include <sstream>
struct FFileHelper{enum class EEncodingOptions{ForceUTF8WithoutBOM};static bool LoadFileToString(FString&o,const char*p){std::ifstream f(p,std::ios::binary);if(!f)return false;std::stringstream s;s<<f.rdbuf();o.S=s.str();if(!o.S.compare(0,3,"\xEF\xBB\xBF"))o.S.erase(0,3);return true;}static bool SaveStringToFile(const FString&s,const char*p,EEncodingOptions){std::ofstream(p,std::ios::binary)<<s.S;return true;}};
