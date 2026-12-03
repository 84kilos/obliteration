// Opt-in, bounded GPU evidence on the engine's actual deferred render worker.
// Observe real Map/Unmap bytes and real draw bindings; never bind/replace state,
// invoke a new draw, execute a command list, assign output, or inject Frida.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11_1.h>
#include <array>
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include "MinHook.h"
#include "cap_gpu_trace.h"

namespace CapGpuTrace {
namespace {
struct Cap {ID3D11Buffer* vb=nullptr;ID3D11Buffer* ib=nullptr;unsigned indices=0;};
struct Pending {const void* data=nullptr;unsigned bytes=0;DWORD thread=0;};
struct Snapshot {std::vector<unsigned char> bytes;uint64_t tick=0,serial=0;};
std::array<Cap,14> caps{};
std::unordered_map<ID3D11Resource*,Pending> pending;
std::unordered_map<ID3D11Resource*,Snapshot> snapshots;
std::mutex lock;
void(*logLine)(const char*)=nullptr;
unsigned char* base=nullptr;
ID3D11DeviceContext* worker=nullptr;
unsigned char* nativeWorker=nullptr;
std::atomic<bool> armed{false};
std::atomic<unsigned> draws{0};
uint64_t endTick=0,updates=0;
bool requested=false,attempted=false;
using Map=HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,ID3D11Resource*,UINT,D3D11_MAP,UINT,D3D11_MAPPED_SUBRESOURCE*);
using Unmap=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,ID3D11Resource*,UINT);
using Draw=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,UINT,UINT,INT);
Map originalMap=nullptr;Unmap originalUnmap=nullptr;Draw originalDraw=nullptr;

bool readable(const void* value,size_t length){
    auto p=static_cast<const unsigned char*>(value);
    while(length){
        MEMORY_BASIC_INFORMATION m{};
        if(!p||!VirtualQuery(p,&m,sizeof(m))||m.State!=MEM_COMMIT||(m.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return false;
        auto end=static_cast<const unsigned char*>(m.BaseAddress)+m.RegionSize;
        if(end<=p)return false;
        size_t n=std::min(length,static_cast<size_t>(end-p));p+=n;length-=n;
    }
    return true;
}
bool capturing(ID3D11DeviceContext* context){
    return armed.load(std::memory_order_relaxed)&&context==worker&&draws.load(std::memory_order_relaxed)<64&&GetTickCount64()<endTick;
}
void boundary(){
    if(armed.exchange(false)&&logLine)logLine("Cap GPU trace stopped on an observer exception; original calls retained.");
}
HRESULT STDMETHODCALLTYPE map(ID3D11DeviceContext* c,ID3D11Resource* resource,UINT sub,D3D11_MAP type,UINT flags,D3D11_MAPPED_SUBRESOURCE* output){
    const auto result=originalMap(c,resource,sub,type,flags,output);
    if(SUCCEEDED(result)&&output&&output->pData&&sub==0&&capturing(c))try{
        ID3D11Buffer* buffer=nullptr;
        if(SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Buffer),reinterpret_cast<void**>(&buffer)))){
            D3D11_BUFFER_DESC desc{};buffer->GetDesc(&desc);buffer->Release();
            if((desc.BindFlags&D3D11_BIND_CONSTANT_BUFFER)&&desc.ByteWidth>0&&desc.ByteWidth<=65536){
                std::lock_guard<std::mutex> guard(lock);
                if(pending.size()<64||pending.count(resource))pending[resource]={output->pData,desc.ByteWidth,GetCurrentThreadId()};
            }
        }
    }catch(...){boundary();}
    return result;
}
void STDMETHODCALLTYPE unmap(ID3D11DeviceContext* c,ID3D11Resource* resource,UINT sub){
    if(sub==0&&capturing(c))try{
        std::lock_guard<std::mutex> guard(lock);
        auto found=pending.find(resource);
        if(found!=pending.end()){
            const auto p=found->second;
            if(p.thread==GetCurrentThreadId()&&(snapshots.size()<64||snapshots.count(resource))){
                // Valid mapped memory, observed immediately BEFORE its actual Unmap.
                auto first=static_cast<const unsigned char*>(p.data);
                auto& s=snapshots[resource];s.bytes.assign(first,first+p.bytes);s.tick=GetTickCount64();s.serial=++updates;
            }
            pending.erase(found);
        }
    }catch(...){boundary();}
    originalUnmap(c,resource,sub);
}
std::string hex(const unsigned char* bytes,size_t count){
    constexpr char digits[]="0123456789abcdef";std::string out(count*2,'0');
    for(size_t i=0;i<count;++i){out[2*i]=digits[bytes[i]>>4];out[2*i+1]=digits[bytes[i]&15];}
    return out;
}
void constants(ID3D11DeviceContext* c,ID3D11DeviceContext1* extended,unsigned sequence,unsigned kind,bool vertex,UINT slot,UINT required){
    ID3D11Buffer* buffer=nullptr;UINT first=0,count=0;
    if(extended){
        if(vertex)extended->VSGetConstantBuffers1(slot,1,&buffer,&first,&count);
        else extended->PSGetConstantBuffers1(slot,1,&buffer,&first,&count);
    }else{
        if(vertex)c->VSGetConstantBuffers(slot,1,&buffer);else c->PSGetConstantBuffers(slot,1,&buffer);
    }
    Snapshot snapshot;
    if(buffer){std::lock_guard<std::mutex> guard(lock);auto found=snapshots.find(buffer);if(found!=snapshots.end())snapshot=found->second;}
    const size_t start=static_cast<size_t>(first)*16;
    size_t bytes=start<snapshot.bytes.size()?std::min(static_cast<size_t>(required)*16,snapshot.bytes.size()-start):0;
    if(extended)bytes=std::min(bytes,static_cast<size_t>(count)*16);
    char prefix[512];snprintf(prefix,sizeof(prefix),"Cap GPU constants: sequence=%u kind=%u stage=%s slot=%u buffer=%p offset_query=%u first_constant=%u bound_constants=%u snapshot_serial=%llu updated_tick=%llu captured_bytes=%zu data=",
        sequence,kind,vertex?"VS":"PS",slot,static_cast<void*>(buffer),extended?1:0,first,count,
        static_cast<unsigned long long>(snapshot.serial),static_cast<unsigned long long>(snapshot.tick),bytes);
    const auto line=std::string(prefix)+(bytes?hex(snapshot.bytes.data()+start,bytes):"unavailable");
    if(buffer)buffer->Release();
    logLine(line.c_str());
}
void samplers(ID3D11DeviceContext* c,unsigned sequence,unsigned kind){
    // Actual body PS213 also consumes shadow sampler6. Original fragment
    // PS238 consumes0..3. Query their union without assigning a shader ID.
    for(unsigned slot:{0u,1u,2u,3u,6u}){
        ID3D11SamplerState* state=nullptr;c->PSGetSamplers(slot,1,&state);
        char line[768];
        if(state){
            D3D11_SAMPLER_DESC d{};state->GetDesc(&d);
            snprintf(line,sizeof(line),"Cap GPU sampler: sequence=%u kind=%u stage=PS slot=%u state=%p bound=1 filter=%u address_u=%u address_v=%u address_w=%u mip_bias=%.9g max_anisotropy=%u comparison=%u border=(%.9g,%.9g,%.9g,%.9g) min_lod=%.9g max_lod=%.9g",
                sequence,kind,slot,static_cast<void*>(state),unsigned(d.Filter),
                unsigned(d.AddressU),unsigned(d.AddressV),unsigned(d.AddressW),d.MipLODBias,
                d.MaxAnisotropy,unsigned(d.ComparisonFunc),d.BorderColor[0],d.BorderColor[1],
                d.BorderColor[2],d.BorderColor[3],d.MinLOD,d.MaxLOD);
            state->Release();
        }else{
            snprintf(line,sizeof(line),"Cap GPU sampler: sequence=%u kind=%u stage=PS slot=%u state=%p bound=0 description=unavailable",
                sequence,kind,slot,static_cast<void*>(state));
        }
        logLine(line);
    }
}
void vertexInput(ID3D11DeviceContext* c,unsigned sequence,unsigned kind){
    ID3D11InputLayout* layout=nullptr;c->IAGetInputLayout(&layout);
    const bool ownerValid=readable(nativeWorker,0x4b4);
    unsigned nativeClass=0;unsigned char* descriptor=nullptr;
    if(ownerValid){
        memcpy(&nativeClass,nativeWorker+0x4b0,4);
        memcpy(&descriptor,nativeWorker+0x2b0,sizeof(descriptor));
    }
    const bool descriptorValid=ownerValid&&readable(descriptor,0x28);
    unsigned stride=0,flag=0;
    if(descriptorValid){memcpy(&stride,descriptor+0x20,4);memcpy(&flag,descriptor+0x24,4);}
    char line[640];snprintf(line,sizeof(line),"Cap GPU vertex input: sequence=%u kind=%u layout=%p native_owner=%p native_class_available=%u native_class0=%u native_vb=%p native_vb_available=%u native_vb_stride=%u native_vb_flag24=%u; native cache/metadata observation, not a queried input-layout declaration",
        sequence,kind,static_cast<void*>(layout),static_cast<void*>(nativeWorker),ownerValid?1:0,nativeClass,
        static_cast<void*>(descriptor),descriptorValid?1:0,stride,flag);
    if(layout)layout->Release();
    logLine(line);
}
void pipeline(ID3D11DeviceContext* c,unsigned sequence,unsigned kind){
    ID3D11RasterizerState* rs=nullptr;ID3D11DepthStencilState* ds=nullptr;ID3D11BlendState* bs=nullptr;
    D3D11_RASTERIZER_DESC raster{};D3D11_DEPTH_STENCIL_DESC depth{};D3D11_BLEND_DESC blend{};
    UINT stencil=0,mask=0;float factors[4]{};
    c->RSGetState(&rs);c->OMGetDepthStencilState(&ds,&stencil);c->OMGetBlendState(&bs,factors,&mask);
    if(rs)rs->GetDesc(&raster);
    if(ds)ds->GetDesc(&depth);
    if(bs)bs->GetDesc(&blend);
    ID3D11RenderTargetView* targets[8]{};ID3D11DepthStencilView* depthView=nullptr;c->OMGetRenderTargets(8,targets,&depthView);
    unsigned targetCount=0;for(auto target:targets)if(target)++targetCount;
    UINT viewCount=16;D3D11_VIEWPORT views[16]{};c->RSGetViewports(&viewCount,views);
    char line[1024];snprintf(line,sizeof(line),"Cap GPU pipeline: sequence=%u kind=%u color_targets=%u rt0=%p depth_view=%p viewports=%u viewport0=(%.3f,%.3f,%.3f,%.3f,%.3f,%.3f) rs_bound=%u cull=%u front_ccw=%u depth_bias=%d slope_bias=%.6f depth_clip=%u ds_bound=%u depth_enable=%u depth_write=%u depth_func=%u stencil=%u bs_bound=%u blend_enable=%u write_mask=%u sample_mask=%u; null state descriptions unknown here",
        sequence,kind,targetCount,static_cast<void*>(targets[0]),static_cast<void*>(depthView),viewCount,
        views[0].TopLeftX,views[0].TopLeftY,views[0].Width,views[0].Height,views[0].MinDepth,views[0].MaxDepth,
        rs?1:0,unsigned(raster.CullMode),raster.FrontCounterClockwise?1:0,raster.DepthBias,raster.SlopeScaledDepthBias,raster.DepthClipEnable?1:0,
        ds?1:0,depth.DepthEnable?1:0,unsigned(depth.DepthWriteMask),unsigned(depth.DepthFunc),stencil,
        bs?1:0,blend.RenderTarget[0].BlendEnable?1:0,unsigned(blend.RenderTarget[0].RenderTargetWriteMask),mask);
    if(rs)rs->Release();
    if(ds)ds->Release();
    if(bs)bs->Release();
    for(auto target:targets)if(target)target->Release();
    if(depthView)depthView->Release();
    logLine(line);
    // These states can reject a correctly submitted cap even when its VB/IB,
    // transforms and frustum are valid. Query only; never change the pass.
    D3D11_PRIMITIVE_TOPOLOGY topology{};c->IAGetPrimitiveTopology(&topology);
    UINT rectangleCount=16;D3D11_RECT rectangles[16]{};c->RSGetScissorRects(&rectangleCount,rectangles);
    snprintf(line,sizeof(line),"Cap GPU rejection: sequence=%u kind=%u topology=%u rs_bound=%u scissor_enable=%u scissor_rects=%u ds_bound=%u stencil_enable=%u stencil_read_mask=%u stencil_write_mask=%u front_fail=%u front_depth_fail=%u front_pass=%u front_func=%u back_fail=%u back_depth_fail=%u back_pass=%u back_func=%u bs_bound=%u alpha_to_coverage=%u independent_blend=%u src_blend=%u dst_blend=%u blend_op=%u src_alpha=%u dst_alpha=%u alpha_op=%u blend_factors=(%.9g,%.9g,%.9g,%.9g); null state descriptions unknown here",
        sequence,kind,unsigned(topology),rs?1:0,raster.ScissorEnable?1:0,rectangleCount,
        ds?1:0,depth.StencilEnable?1:0,unsigned(depth.StencilReadMask),unsigned(depth.StencilWriteMask),
        unsigned(depth.FrontFace.StencilFailOp),unsigned(depth.FrontFace.StencilDepthFailOp),unsigned(depth.FrontFace.StencilPassOp),unsigned(depth.FrontFace.StencilFunc),
        unsigned(depth.BackFace.StencilFailOp),unsigned(depth.BackFace.StencilDepthFailOp),unsigned(depth.BackFace.StencilPassOp),unsigned(depth.BackFace.StencilFunc),
        bs?1:0,blend.AlphaToCoverageEnable?1:0,blend.IndependentBlendEnable?1:0,
        unsigned(blend.RenderTarget[0].SrcBlend),unsigned(blend.RenderTarget[0].DestBlend),unsigned(blend.RenderTarget[0].BlendOp),
        unsigned(blend.RenderTarget[0].SrcBlendAlpha),unsigned(blend.RenderTarget[0].DestBlendAlpha),unsigned(blend.RenderTarget[0].BlendOpAlpha),
        factors[0],factors[1],factors[2],factors[3]);
    logLine(line);
    for(UINT slot=0;slot<std::min(viewCount,16u);++slot){
        const auto& v=views[slot];snprintf(line,sizeof(line),"Cap GPU viewport: sequence=%u kind=%u slot=%u rect=(%.9g,%.9g,%.9g,%.9g,%.9g,%.9g)",
            sequence,kind,slot,v.TopLeftX,v.TopLeftY,v.Width,v.Height,v.MinDepth,v.MaxDepth);logLine(line);
    }
    for(UINT slot=0;slot<std::min(rectangleCount,16u);++slot){
        const auto& r=rectangles[slot];snprintf(line,sizeof(line),"Cap GPU scissor: sequence=%u kind=%u slot=%u rect=(%ld,%ld,%ld,%ld)",
            sequence,kind,slot,r.left,r.top,r.right,r.bottom);logLine(line);
    }
    for(unsigned slot:{0u,1u,2u,3u,6u}){
        ID3D11ShaderResourceView* resourceView=nullptr;c->PSGetShaderResources(slot,1,&resourceView);
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};D3D11_TEXTURE2D_DESC texture{};ID3D11Resource* resource=nullptr;ID3D11Texture2D* tex=nullptr;
        if(resourceView){
            resourceView->GetDesc(&view);resourceView->GetResource(&resource);
            if(resource&&SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(&tex))))tex->GetDesc(&texture);
        }
        snprintf(line,sizeof(line),"Cap GPU texture: sequence=%u kind=%u slot=%u view=%p resource=%p srv_format=%u srv_dimension=%u texture2d=%u width=%u height=%u mips=%u; identity/dimensions only, not texture byte proof",
            sequence,kind,slot,static_cast<void*>(resourceView),static_cast<void*>(resource),unsigned(view.Format),unsigned(view.ViewDimension),tex?1:0,texture.Width,texture.Height,texture.MipLevels);
        if(tex)tex->Release();
        if(resource)resource->Release();
        if(resourceView)resourceView->Release();
        logLine(line);
    }
    samplers(c,sequence,kind);
}
void STDMETHODCALLTYPE draw(ID3D11DeviceContext* c,UINT count,UINT start,INT vertex){
    if(capturing(c))try{
        bool possible=false;{
            std::lock_guard<std::mutex> guard(lock);
            for(const auto& cap:caps)if(cap.ib&&cap.indices==count){possible=true;break;}
        }
        if(possible){
            ID3D11Buffer* ib=nullptr;DXGI_FORMAT format{};UINT offset=0;c->IAGetIndexBuffer(&ib,&format,&offset);
            unsigned kind=14;Cap expected{};{
                std::lock_guard<std::mutex> guard(lock);
                for(unsigned i=0;i<caps.size();++i)if(ib&&caps[i].ib==ib){kind=i;expected=caps[i];break;}
            }
            if(ib)ib->Release();
            if(kind<14){
                const auto sequence=draws.fetch_add(1);
                if(sequence<64){
                    ID3D11Buffer* vb=nullptr;UINT stride=0,vbOffset=0;c->IAGetVertexBuffers(0,1,&vb,&stride,&vbOffset);
                    ID3D11VertexShader* vs=nullptr;ID3D11PixelShader* ps=nullptr;c->VSGetShader(&vs,nullptr,nullptr);c->PSGetShader(&ps,nullptr,nullptr);
                    char line[512];snprintf(line,sizeof(line),"Cap GPU draw: sequence=%u tick=%llu kind=%u context=%p indices=%u start=%u base_vertex=%d vb=%p expected_vb=%p stride=%u vb_offset=%u ib=%p format=%u ib_offset=%u vs=%p ps=%p; observation only",
                        sequence,static_cast<unsigned long long>(GetTickCount64()),kind,static_cast<void*>(c),count,start,vertex,
                        static_cast<void*>(vb),static_cast<void*>(expected.vb),stride,vbOffset,static_cast<void*>(ib),unsigned(format),offset,static_cast<void*>(vs),static_cast<void*>(ps));
                    if(vb)vb->Release();
                    if(vs)vs->Release();
                    if(ps)ps->Release();
                    logLine(line);
                    vertexInput(c,sequence,kind);
                    pipeline(c,sequence,kind);
                    ID3D11DeviceContext1* extended=nullptr;c->QueryInterface(__uuidof(ID3D11DeviceContext1),reinterpret_cast<void**>(&extended));
                    // Actual VS858 needs shadow matrix/vector CB2 rows7..11;
                    // VS867 only consumes rows0..6. Capture the known union.
                    constants(c,extended,sequence,kind,true,1,18);constants(c,extended,sequence,kind,true,2,12);
                    // Original VS867 also consumes point-light CB4[0..7].
                    // Omitting it leaves a shader replay incomplete even when
                    // the world/view matrices and pixel constants are present.
                    constants(c,extended,sequence,kind,true,4,8);
                    constants(c,extended,sequence,kind,false,1,10);constants(c,extended,sequence,kind,false,2,2);
                    if(extended)extended->Release();
                }
            }
        }
    }catch(...){boundary();}
    originalDraw(c,count,start,vertex);
}
void hookContext(ID3D11DeviceContext* context,unsigned char* owner=nullptr){
    if(!readable(context,8))return;
    auto methods=*reinterpret_cast<void***>(context);if(!readable(methods,113*8)||context->GetType()!=D3D11_DEVICE_CONTEXT_DEFERRED)return;
    struct Hook {void* target;void* replacement;void** original;};
    std::array<Hook,3> hooks{{{methods[14],reinterpret_cast<void*>(map),reinterpret_cast<void**>(&originalMap)},
                           {methods[15],reinterpret_cast<void*>(unmap),reinterpret_cast<void**>(&originalUnmap)},
                           {methods[12],reinterpret_cast<void*>(draw),reinterpret_cast<void**>(&originalDraw)}}};
    unsigned made=0;
    for(const auto& h:hooks){if(MH_CreateHook(h.target,h.replacement,h.original)!=MH_OK)break;++made;}
    bool enabled=made==hooks.size();
    if(enabled)for(const auto& h:hooks)if(MH_QueueEnableHook(h.target)!=MH_OK){enabled=false;break;}
    if(enabled)enabled=MH_ApplyQueued()==MH_OK;
    if(!enabled){for(unsigned i=0;i<made;++i){MH_DisableHook(hooks[i].target);MH_RemoveHook(hooks[i].target);}logLine("Cap GPU observer hook setup failed; no draw outputs changed.");return;}
    worker=context;nativeWorker=owner;endTick=GetTickCount64()+45000;armed.store(true);
    logLine("Cap GPU observer armed: actual deferred worker, at most45s/64 matched draws; getters/Unmap snapshots only, no bindings/draw/readiness outputs changed. NOT performance evidence.");
}
void hook(){
    attempted=true;
    auto global=base+0x42fcf60;if(!readable(global,8))return;
    auto root=*reinterpret_cast<unsigned char**>(global);if(!readable(root,0x2b30))return;
    auto renderWorker=*reinterpret_cast<unsigned char**>(root+0x2b28);if(!readable(renderWorker,0x18))return;
    hookContext(*reinterpret_cast<ID3D11DeviceContext**>(renderWorker+0x10),renderWorker);
}
}
void initialize(unsigned char* image,const wchar_t* directory,void(*logger)(const char*)){
    base=image;logLine=logger;const auto ini=std::wstring(directory)+L"\\Obliteration.ini";
    requested=GetPrivateProfileIntW(L"Debug",L"ProfileCapGpu",0,ini.c_str())==1&&
        GetPrivateProfileIntW(L"Debug",L"ProfileWoundRendering",0,ini.c_str())==1&&
        static_cast<int>(GetPrivateProfileIntW(L"Testing",L"SeverPart",-1,ini.c_str()))>=0;
    if(requested)logLine("TESTING: bounded GPU cap observation requested; only available after a real selected cut.");
}
void registerBuffers(unsigned kind,ID3D11Buffer* vb,ID3D11Buffer* ib,unsigned indices){
    if(!requested||kind>=caps.size())return;
    {std::lock_guard<std::mutex> guard(lock);caps[kind]={vb,ib,indices};}
    if(!attempted)hook();
}
}
