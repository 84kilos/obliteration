#pragma once
namespace Finisher {
using Logger=void(*)(const char*);
bool install(unsigned char* image,const wchar_t* directory,Logger logger);
bool afterSetAction(void* actor);
bool beforeSetAction(void* actor);
}
