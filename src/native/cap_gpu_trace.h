#pragma once
#include <d3d11.h>
namespace CapGpuTrace {
#ifdef SIGMA_CAP_GPU_TRACE
void initialize(unsigned char*,const wchar_t*,void(*)(const char*));
void registerBuffers(unsigned,ID3D11Buffer*,ID3D11Buffer*,unsigned);
#else
inline void initialize(unsigned char*,const wchar_t*,void(*)(const char*)){}
inline void registerBuffers(unsigned,ID3D11Buffer*,ID3D11Buffer*,unsigned){}
#endif
}
