#pragma once
#include "CoreMinimal.h"
#include <sys/stat.h>
struct IFileManager{static IFileManager&Get(){static IFileManager m;return m;}bool FileExists(const char*p){struct stat s;return !stat(p,&s)&&S_ISREG(s.st_mode);}};
