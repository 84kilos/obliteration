#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "MinHook.h"
#include "actor_lifetime.h"
#include "ng2_blood.h"
#include "render_profile.h"
#include "sever_parts.h"
#include "samurai_takeoff_render.h"

namespace Ng2Blood {
namespace {
using Microsoft::WRL::ComPtr;
using WoundSurface::Palette;
constexpr unsigned maxCapIndices=768;
struct CapSurface {
    ComPtr<ID3D11Buffer> vertices,indices;
    ComPtr<ID3D11ShaderResourceView> color;
    const CapSurface* next;
};
// The immutable cap buffers and their original atlas already have process
// lifetime. Publish their exact pairs without querying driver private data on
// render threads or releasing resources after graphics teardown.
static std::array<std::atomic<const CapSurface*>,maxCapIndices+1> capSurfaces{};
static std::mutex capRegistrationLock;
static std::vector<Byte> neckAtlas;
struct CapAtlasCache {
    std::mutex lock;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11ShaderResourceView> color;
};
// Same process lifetime as the immutable fitted cap buffers.
static auto& capAtlas=*new CapAtlasCache;
static bool createNeckSurface(ID3D11Device* device,ID3D11ShaderResourceView** color){
    constexpr unsigned side=256,mipCount=7,headerSize=20;
    constexpr unsigned payloadSize=43688;
    if(neckAtlas.size()!=headerSize+payloadSize||memcmp(neckAtlas.data(),"TEX1",4))return false;
    std::array<uint32_t,4> header{};
    memcpy(header.data(),neckAtlas.data()+4,4*sizeof(uint32_t));
    if(header[0]!=side||header[1]!=side||header[2]!=mipCount||header[3]!=DXGI_FORMAT_BC1_UNORM)return false;
    const D3D11_TEXTURE2D_DESC desc{side,side,mipCount,1,DXGI_FORMAT_BC1_UNORM,{1,0},
        D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
    std::array<D3D11_SUBRESOURCE_DATA,mipCount> mips{};
    unsigned offset=headerSize;
    for(unsigned level=0;level<mipCount;++level){
        const unsigned blocks=side>>(level+2),row=8*blocks;
        mips[level]={neckAtlas.data()+offset,row,row*blocks};
        offset+=row*blocks;
    }
    ComPtr<ID3D11Texture2D> resource;
    return offset==neckAtlas.size()&&SUCCEEDED(device->CreateTexture2D(&desc,mips.data(),&resource))&&
        SUCCEEDED(device->CreateShaderResourceView(resource.Get(),nullptr,color));
}
static ComPtr<ID3D11ShaderResourceView> neckSurface(ID3D11Device* device){
    const std::lock_guard guard(capAtlas.lock);
    if(capAtlas.device.Get()!=device){
        capAtlas.device=device;
        capAtlas.color.Reset();
        createNeckSurface(device,capAtlas.color.GetAddressOf());
    }
    return capAtlas.color;
}
struct Vec {
    float x,y,z;
    Vec operator+(Vec other) const {return {x+other.x,y+other.y,z+other.z};}
    Vec operator-(Vec other) const {return {x-other.x,y-other.y,z-other.z};}
    Vec operator*(float n) const {return {x*n,y*n,z*n};}
};
Vec vec(const float* p){return {p[0],p[1],p[2]};}
float dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec cross(Vec a,Vec b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
bool finite(Vec p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);}
Vec unit(Vec p,Vec fallback){
    const auto square=dot(p,p);
    return std::isfinite(square)&&square>1e-6f?p*(1.0f/std::sqrt(square)):fallback;
}
struct Emitter {
    unsigned slot,node,age,nextPulse;
    uint64_t generation;
    uintptr_t model;
    Vec local,direction;
    bool repeat;
    bool reported=false;
    unsigned nextTrail=0,trails=0;
    bool green=false;
};
struct Drop {Vec position,velocity;float width,length;unsigned remaining,texture;bool green=false;};
struct Mark {Vec position,normal;float radius,angle;unsigned remaining,texture;bool green=false;};
struct Blast {
    Vec position;
    unsigned remaining;
    bool ignition;
    uint64_t sequence=0;
    unsigned firstDrawWait=0;
};
struct Spark {
    Vec position,velocity;
    unsigned remaining,texture;
    bool saw,impact;
};
struct Scene {
    std::array<Drop,160> drops{};
    std::array<Mark,32> marks{};
    std::array<Blast,4> blasts{};
    std::array<Spark,48> sparks{};
    std::array<SamuraiTakeoff::Surface,SamuraiTakeoff::simultaneous> takeoffs{};
};
constexpr unsigned bloodTextureCount=5,blastTextureCount=7,pcTextureCount=8,legacyTextureCount=9,textureCount=12;
constexpr unsigned flameTexture=6,flashTexture=7,xboxFleckTexture=8,blastLife=30,flashLife=7;
constexpr unsigned sawSparkTexture=9,mechSparkTexture=10,impactSparkTexture=11;
constexpr unsigned stampLife=720;
constexpr unsigned socketParts=Wounds::PartCount+1;
static std::array<Emitter,ActorLifetime::serials.size()*socketParts> emitters{};
static Scene current, published;
static std::array<Vec,current.drops.size()> dropSweepStart{};
static unsigned nextDropSweep=0,nextTakeoff=0;
static std::array<unsigned,static_cast<unsigned>(SurfaceShock::Count)> nextShockVariant{};
static SamuraiTakeoff::Pack takeoffPack;
static SamuraiTakeoff::Timelines distortionTimelines;
static bool distortionAvailable=false;
static unsigned nextDrop=0,nextMark=0,nextBlast=0,nextSpark=0;
static uint64_t blastSequence=0;
static std::array<std::atomic<uint64_t>,std::tuple_size<decltype(Scene::blasts)>::value> submittedBlast{};
constexpr unsigned blastDrawGrace=4,flameLife=15;
static uint32_t rng=0x4c4ce73a;
static uint64_t playerGeneration=UINT64_MAX;
static bool requested=false,wasActive=false;
static Byte* base=nullptr;
static Terrain terrainQuery=nullptr;
static Anchor readAnchor=nullptr;
static Logger logLine=nullptr;
static std::atomic<bool> active{false};
static std::atomic<bool> propActive{false};
static std::atomic<uint64_t> viewSerial{0};
static std::mutex snapshotLock;
static PropScene publishedProps;
constexpr unsigned samuraiCapCount=64*4;
struct SamuraiCapDraw {
    ID3D11Buffer* vertices=nullptr;
    ID3D11Buffer* indices=nullptr;
    unsigned count=0;
    uint64_t generation=0;
    std::array<float,16> transform{};
};
using SamuraiCaps=std::array<SamuraiCapDraw,samuraiCapCount>;
static SamuraiCaps queuedSamuraiCaps{};
static std::atomic<uint64_t> samuraiCapSerial{0};
static std::atomic<bool> samuraiCapsReady{false},samuraiGameplayView{false};
static std::atomic<uint64_t> drawnView{0};
static bool loggedDraw=false;
static bool auditEffects=false;
static std::atomic<bool> auditing{false};
static std::atomic<unsigned> auditDraws{0},auditOwned{0},auditWorld{0},auditForeignWorld{0},auditQueued{0},auditFlush{0},auditRendered{0},auditPublish{0};
static std::atomic<uintptr_t> auditForeign{0};
static unsigned auditAge=0;
static void beginAudit(){
    if(!auditEffects||auditing.load(std::memory_order_relaxed))return;
    auditDraws=0;auditOwned=0;auditWorld=0;auditForeignWorld=0;auditQueued=0;
    auditFlush=0;auditRendered=0;auditPublish=0;auditForeign=0;auditAge=0;
    auditing.store(true,std::memory_order_release);
}
static std::array<bool,PropCount> loggedProp{};

float random01(){
    rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
    return static_cast<float>(rng>>8)/16777216.0f;
}
void drop(Vec position,Vec direction,float speed,float width,float length,unsigned life,unsigned texture,bool green=false){
    const auto index=nextDrop++%current.drops.size();
    current.drops[index]={position,direction*speed,width,length,life,texture,green};
    dropSweepStart[index]=position;
}
bool ground(Byte* player,Vec from,Vec to,Vec& point,Vec& normal){
    alignas(16) float a[4]{from.x,from.y,from.z,1},b[4]{to.x,to.y,to.z,1},hit[4]{},plane[4]{};
    if(!terrainQuery||terrainQuery(player,a,b,hit,plane,nullptr,nullptr)!=0xff)return false;
    point=vec(hit);normal=unit(vec(plane),{});
    const Vec segment=to-from;
    const float length2=dot(segment,segment);
    if(!finite(point)||normal.y<0.5f||length2<=1e-8f)return false;
    const float t=dot(point-from,segment)/length2;
    const Vec error=point-(from+segment*std::clamp(t,0.0f,1.0f));
    return t>=-0.01f&&t<=1.01f&&dot(error,error)<0.0004f;
}
void stamp(Vec position,Vec normal,float radius,bool green=false){
    // Several drops from one short socket pulse used to stack the same dark
    // center on itself. Keep one original decal at a coplanar impact cluster.
    for(const auto& mark:current.marks)if(mark.remaining&&mark.green==green&&dot(mark.normal,normal)>0.95f){
        const Vec delta=position-mark.position;
        if(std::abs(dot(delta,normal))<0.02f&&dot(delta,delta)<0.12f*0.12f)return;
    }
    current.marks[nextMark++%current.marks.size()]={position+normal*0.009f,normal,radius,
                                                  random01()*6.2831853f,stampLife,3u+(rng&1u),green};
}

struct Image {unsigned width,height,offset;};
static std::vector<Byte> asset;
static std::vector<Byte> equipmentTextures;
static std::array<Image,textureCount> images;
struct PropVertex {Vec position;float u,v;};
static_assert(sizeof(PropVertex)==20);
struct PropPart {std::vector<PropVertex> vertices;Image texture;};
struct PropAsset {std::vector<Byte> bytes;std::vector<PropPart> parts;};
static std::array<PropAsset,PropCount> propAssets;
constexpr std::array<Prop,PropCount-1> drawableProps{Blade,Kunai,Shuriken,AriochChainsaw,
    MechBlade21,MechBlade22,MechBlade23,MechBlade24,MechBlade25,MechBlade26,ChainsawOptic};
constexpr unsigned maxPropVertices=6144,maxEquipmentVertices=24576;
static std::atomic<bool> equipmentReady{false};
static std::atomic<bool> propGraphicsUnavailable{false};
bool load(const std::vector<Byte>& bytes){
    if(bytes.size()<8||std::memcmp(bytes.data(),"SGB1",4))return false;
    uint32_t count;
    std::memcpy(&count,bytes.data()+4,4);
    if(count!=bloodTextureCount&&count!=blastTextureCount&&count!=pcTextureCount&&count!=legacyTextureCount)return false;
    constexpr unsigned dimensions[legacyTextureCount][2]{
        {128,32},{128,32},{64,128},{128,128},{128,128},{128,128},{64,64},{32,32},{128,128}
    };
    constexpr unsigned xboxJetDimensions[][2]{{256,128},{256,64},{128,256}};
    unsigned offset=8+count*12;
    if(bytes.size()<offset)return false;
    uint32_t firstWidth=0;
    std::memcpy(&firstWidth,bytes.data()+8,sizeof(firstWidth));
    const bool xboxJets=count==legacyTextureCount&&firstWidth==xboxJetDimensions[0][0];
    std::array<Image,textureCount> parsed{};
    for(unsigned i=0;i<count;++i){
        uint32_t descriptor[3];
        std::memcpy(descriptor,bytes.data()+8+12*i,sizeof(descriptor));
        const auto [w,h,size]=descriptor;
        const auto& expected=xboxJets&&i<3?xboxJetDimensions[i]:dimensions[i];
        if(w!=expected[0]||h!=expected[1]||size!=w*h||size>bytes.size()-offset)return false;
        parsed[i]={w,h,offset};offset+=size;
    }
    if(offset!=bytes.size())return false;
    images=parsed;
    return true;
}
bool loadEquipmentTextures(const std::vector<Byte>& bytes){
    constexpr unsigned count=textureCount-legacyTextureCount;
    constexpr unsigned dimensions[count][2]{{8,128},{64,128},{64,64}};
    uint32_t active=0;
    if(bytes.size()<8+count*12||memcmp(bytes.data(),"SGX1",4))return false;
    memcpy(&active,bytes.data()+4,4);
    if(active!=count)return false;
    std::array<Image,count> parsed{};
    unsigned offset=8+count*12;
    for(unsigned i=0;i<count;++i){
        uint32_t descriptor[3];
        memcpy(descriptor,bytes.data()+8+i*12,sizeof(descriptor));
        const auto [w,h,size]=descriptor;
        if(w!=dimensions[i][0]||h!=dimensions[i][1]||
           size!=(i+legacyTextureCount==impactSparkTexture?w*h:w*h/2)||size>bytes.size()-offset)return false;
        parsed[i]={w,h,offset};
        offset+=size;
    }
    if(offset!=bytes.size())return false;
    std::copy(parsed.begin(),parsed.end(),images.begin()+legacyTextureCount);
    return true;
}

bool loadProp(const std::vector<Byte>& bytes,Prop kind){
    if(kind==NoProp||bytes.size()<8||std::memcmp(bytes.data(),"SGP1",4))return false;
    uint32_t materialCount=0;
    std::memcpy(&materialCount,bytes.data()+4,4);
    const bool equipment=kind>=AriochChainsaw;
    if(equipment?materialCount==0||materialCount>3:materialCount!=(kind==Blade?3u:1u))return false;
    std::vector<PropPart> parts(materialCount);
    constexpr unsigned dimensions[][2]{{128,256},{64,64},{256,256}};
    size_t offset=8;
    unsigned total=0;
    for(unsigned i=0;i<parts.size();++i){
        uint32_t descriptor[4];
        if(bytes.size()-offset<sizeof(descriptor))return false;
        std::memcpy(descriptor,bytes.data()+offset,sizeof(descriptor));
        offset+=sizeof(descriptor);
        const auto [count,width,height,size]=descriptor;
        const auto allowedDimension=[](unsigned dimension){
            return dimension>=4&&dimension<=1024&&(dimension&(dimension-1))==0;
        };
        if(equipment){
            if(!allowedDimension(width)||!allowedDimension(height))return false;
        }else if(width!=(kind==Shuriken?512:dimensions[i][0])||
                 height!=(kind==Shuriken?512:dimensions[i][1]))return false;
        const unsigned budget=equipment?maxEquipmentVertices:maxPropVertices;
        if(!count||count%3||count>budget-total||size!=width*height/2)return false;
        const size_t vertexBytes=count*sizeof(PropVertex);
        if(bytes.size()-offset<vertexBytes+size)return false;
        auto& part=parts[i];
        part.vertices.resize(count);
        std::memcpy(part.vertices.data(),bytes.data()+offset,vertexBytes);
        for(const auto& v:part.vertices)
            if(!finite(v.position)||!std::isfinite(v.u)||!std::isfinite(v.v)||dot(v.position,v.position)>4)return false;
        offset+=vertexBytes;
        part.texture={width,height,static_cast<unsigned>(offset)};
        offset+=size;
        total+=count;
    }
    if(offset!=bytes.size())return false;
    propAssets[kind].parts=std::move(parts);
    return true;
}

// Native VS858 and VS867 transform world positions with these four rows
// in the active scene's b2. Preserve its buffer and D3D11.1 range binding.
constexpr char shader[]=R"(
cbuffer NativeCamera : register(b2) { float4 view[4]; };
Texture2D diffuse : register(t0);
SamplerState linearClamp : register(s0);
struct Input {
    float3 center:POSITION;
    float3 axis:TEXCOORD0;
    float2 uv:TEXCOORD1;
    float2 size:TEXCOORD2;
    float4 color:COLOR0;
    float green:TEXCOORD3;
};
struct Output {
    float4 at:SV_POSITION;
    float2 uv:TEXCOORD0;
    float4 color:COLOR0;
    nointerpolation float green:TEXCOORD1;
};
float4 project(float3 p) {
    float4 w = float4(p,1);
    return float4(dot(w,view[0]),dot(w,view[1]),dot(w,view[2]),dot(w,view[3]));
}
Output vs(Input i) {
    Output o;
    o.at=project(i.center);
    if (any(i.size)) {
        float4 end=project(i.center+i.axis);
        float2 scale=float2(length(view[0].xyz),length(view[1].xyz));
        float2 delta=(end.xy*o.at.w-o.at.xy*end.w)/max(scale,float2(0.001,0.001));
        float2 forward=dot(delta,delta)>1e-8 ? normalize(delta) : float2(0,1);
        o.at.xy+=scale*(forward*i.size.x+float2(-forward.y,forward.x)*i.size.y);
    }
    o.uv=i.uv;o.color=i.color;o.green=i.green;return o;
}
struct PropInput {
    float3 position:POSITION;
    float2 uv:TEXCOORD0;
    float4 right:INSTANCE0;
    float4 up:INSTANCE1;
    float4 forward:INSTANCE2;
    float4 origin:INSTANCE3;
};
Output propVs(PropInput i) {
    precise float3 world=i.origin.xyz+i.right.xyz*i.position.x+
                         i.up.xyz*i.position.y+i.forward.xyz*i.position.z;
    Output o;
    o.at=project(world);o.uv=i.uv;o.color=1;o.green=0;
    return o;
}
Output capVs(PropInput i) {
    Output o=propVs(i);
    o.color.a=i.origin.w;
    return o;
}
float4 capPs(Output i):SV_TARGET {
    return float4(diffuse.Sample(linearClamp,i.uv).rgb,i.color.a);
}
float4 ps(Output i):SV_TARGET {
    float4 c=diffuse.Sample(linearClamp,i.uv);
    // Red source sprites and stains can carry most of their detail in the
    // red channel. Preserve their intensity and alpha when recoloring.
    if(i.green>0.5) c.rgb=max(c.r,max(c.g,c.b))*float3(0.20,0.47,0.07);
    c*=i.color;
    clip(c.a-0.008);
    return c;
}
)";
struct Vertex {
    Vec position,direction;
    float u,v,x,y,r,g,b,opacity;
    float green=0;
};
static_assert(sizeof(Vertex)==60);
constexpr unsigned verticesPerQuad=6;
constexpr unsigned maxEffectVertices=(160+32+5*4+48)*verticesPerQuad;
static std::vector<Byte> vertexCode,pixelCode,propVertexCode,takeoffCode,distortionVertexCode,distortionPixelCode;
static std::vector<Byte> capVertexCode,capPixelCode;
bool compileShaders(){
    HMODULE compiler=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!compiler)return false;
    const auto proc=GetProcAddress(compiler,"D3DCompile");
    decltype(&D3DCompile) compile=nullptr;
    std::memcpy(&compile,&proc,sizeof(compile));
    ComPtr<ID3DBlob> vs,ps;
    const bool compiled=compile&&
        SUCCEEDED(compile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"vs","vs_4_0",0,0,&vs,nullptr))&&
        SUCCEEDED(compile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"ps","ps_4_0",0,0,&ps,nullptr));
    if(compiled){
        const auto* v=static_cast<const Byte*>(vs->GetBufferPointer());
        const auto* p=static_cast<const Byte*>(ps->GetBufferPointer());
        vertexCode.assign(v,v+vs->GetBufferSize());
        pixelCode.assign(p,p+ps->GetBufferSize());
    }
    if(compiled&&std::any_of(propAssets.begin(),propAssets.end(),[](const auto& pack){return !pack.parts.empty();})){
        ComPtr<ID3DBlob> bytecode;
        if(SUCCEEDED(compile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,"propVs","vs_4_0",0,0,&bytecode,nullptr))){
            const auto* code=static_cast<const Byte*>(bytecode->GetBufferPointer());
            propVertexCode.assign(code,code+bytecode->GetBufferSize());
        }
    }
    if(compiled&&!neckAtlas.empty()){
        const auto compileCap=[&](const char* entry,const char* target,std::vector<Byte>& output){
            ComPtr<ID3DBlob> code;
            if(FAILED(compile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,entry,target,0,0,&code,nullptr)))return;
            const auto bytes=static_cast<const Byte*>(code->GetBufferPointer());
            output.assign(bytes,bytes+code->GetBufferSize());
        };
        compileCap("capVs","vs_4_0",capVertexCode);
        compileCap("capPs","ps_4_0",capPixelCode);
    }
    if(compiled&&!takeoffPack.meshes.front().vertices.empty()) {
        ComPtr<ID3DBlob> bytecode;
        const auto& source=SamuraiTakeoff::vertexShader;
        if(SUCCEEDED(compile(source,sizeof(source)-1,nullptr,nullptr,nullptr,"vs","vs_4_0",0,0,&bytecode,nullptr))) {
            const auto* code=static_cast<const Byte*>(bytecode->GetBufferPointer());
            takeoffCode.assign(code,code+bytecode->GetBufferSize());
        }
    }
    if(compiled&&distortionAvailable&&!takeoffCode.empty()){
        const auto optionalShader=[&](const char* text,const char* target,std::vector<Byte>& output){
            ComPtr<ID3DBlob> bytecode;
            if(FAILED(compile(text,std::strlen(text),nullptr,nullptr,nullptr,"main",target,0,0,&bytecode,nullptr)))return;
            const auto* code=static_cast<const Byte*>(bytecode->GetBufferPointer());
            output.assign(code,code+bytecode->GetBufferSize());
        };
        optionalShader(GroundShockDistortion::vertexShader,"vs_4_0",distortionVertexCode);
        optionalShader(GroundShockDistortion::pixelShader,"ps_4_0",distortionPixelCode);
    }
    vs.Reset();ps.Reset();FreeLibrary(compiler);
    return compiled;
}
constexpr UINT propInstanceStride=sizeof(PropView::transform);
struct PropDrawRange {unsigned first=0,count=0;};
struct Graphics {
    ComPtr<ID3D11Device> worldDevice;
    SamuraiTakeoff::Renderer takeoff;
    SamuraiTakeoff::Snapshot distortion;
    ComPtr<ID3D11VertexShader> vs,propVs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout,propLayout;
    ComPtr<ID3D11Buffer> vertices,propVertices,propTransforms;
    ComPtr<ID3D11SamplerState> sampler,propSampler;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11BlendState> blend,flashBlend;
    ComPtr<ID3D11DepthStencilState> depth;
    std::array<ComPtr<ID3D11ShaderResourceView>,textureCount> texture;
    std::array<std::array<ComPtr<ID3D11ShaderResourceView>,3>,PropCount> propTexture;
    std::array<std::array<PropDrawRange,3>,PropCount> propRanges{};
    bool propSetupFailed=false;
    ComPtr<ID3D11VertexShader> capVs;
    ComPtr<ID3D11PixelShader> capPs;
    ComPtr<ID3D11InputLayout> capLayout;
    ComPtr<ID3D11Buffer> capTransforms;
    ComPtr<ID3D11ShaderResourceView> capColor;
    ComPtr<ID3D11DepthStencilState> capDepth;

    bool createSamuraiCaps(ID3D11Device* device,D3D11_DEPTH_STENCIL_DESC depthDesc){
        if(capVertexCode.empty()||capPixelCode.empty())return false;
        // This is the owned Samurai CAP1 declaration. UV 0 is two half
        // floats at byte 24. Use the original fitted VB and IB directly.
        const D3D11_INPUT_ELEMENT_DESC elements[]{
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R16G16_FLOAT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"INSTANCE",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INSTANCE",1,DXGI_FORMAT_R32G32B32A32_FLOAT,1,16,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INSTANCE",2,DXGI_FORMAT_R32G32B32A32_FLOAT,1,32,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INSTANCE",3,DXGI_FORMAT_R32G32B32A32_FLOAT,1,48,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        depthDesc.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;
        const D3D11_BUFFER_DESC transforms{samuraiCapCount*64,D3D11_USAGE_DYNAMIC,D3D11_BIND_VERTEX_BUFFER,
                                           D3D11_CPU_ACCESS_WRITE,0,0};
        capColor=neckSurface(device);
        return capColor&&SUCCEEDED(device->CreateVertexShader(capVertexCode.data(),capVertexCode.size(),nullptr,&capVs))&&
            SUCCEEDED(device->CreatePixelShader(capPixelCode.data(),capPixelCode.size(),nullptr,&capPs))&&
            SUCCEEDED(device->CreateInputLayout(elements,6,capVertexCode.data(),capVertexCode.size(),&capLayout))&&
            SUCCEEDED(device->CreateDepthStencilState(&depthDesc,&capDepth))&&
            SUCCEEDED(device->CreateBuffer(&transforms,nullptr,&capTransforms));
    }

    bool createTexture(ID3D11Device* device,const Image& image,const std::vector<Byte>& bytes,
                       DXGI_FORMAT format,ID3D11ShaderResourceView** output){
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=image.width;desc.Height=image.height;desc.MipLevels=1;desc.ArraySize=1;
        desc.Format=format;desc.SampleDesc.Count=1;
        desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        const unsigned rowBytes=image.width*(format==DXGI_FORMAT_BC1_UNORM?2:4);
        D3D11_SUBRESOURCE_DATA initial{bytes.data()+image.offset,rowBytes,rowBytes*image.height/4};
        ComPtr<ID3D11Texture2D> resource;
        return SUCCEEDED(device->CreateTexture2D(&desc,&initial,&resource))&&
               SUCCEEDED(device->CreateShaderResourceView(resource.Get(),nullptr,output));
    }

    bool createProps(ID3D11Device* device,D3D11_SAMPLER_DESC sample){
        const D3D11_INPUT_ELEMENT_DESC elements[]{
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"INSTANCE",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INSTANCE",1,DXGI_FORMAT_R32G32B32A32_FLOAT,1,16,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INSTANCE",2,DXGI_FORMAT_R32G32B32A32_FLOAT,1,32,D3D11_INPUT_PER_INSTANCE_DATA,1},
            {"INSTANCE",3,DXGI_FORMAT_R32G32B32A32_FLOAT,1,48,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        sample.AddressU=sample.AddressV=sample.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        if(propVertexCode.empty()||
           FAILED(device->CreateVertexShader(propVertexCode.data(),propVertexCode.size(),nullptr,&propVs))||
           FAILED(device->CreateInputLayout(elements,6,propVertexCode.data(),propVertexCode.size(),&propLayout))||
           FAILED(device->CreateSamplerState(&sample,&propSampler)))return false;
        size_t vertexCount=0;
        for(const auto kind:drawableProps)
            for(const auto& part:propAssets[kind].parts)vertexCount+=part.vertices.size();
        std::vector<PropVertex> packed;
        packed.reserve(vertexCount);
        for(const auto kind:drawableProps){
            const auto& pack=propAssets[kind];
            for(unsigned i=0;i<pack.parts.size();++i){
                const auto& part=pack.parts[i];
                if(!createTexture(device,part.texture,pack.bytes,DXGI_FORMAT_BC1_UNORM,&propTexture[kind][i]))
                    return false;
                propRanges[kind][i]={static_cast<unsigned>(packed.size()),static_cast<unsigned>(part.vertices.size())};
                packed.insert(packed.end(),part.vertices.begin(),part.vertices.end());
            }
        }
        const D3D11_BUFFER_DESC geometry{static_cast<UINT>(packed.size()*sizeof(PropVertex)),D3D11_USAGE_IMMUTABLE,
            D3D11_BIND_VERTEX_BUFFER,0,0,0};
        const D3D11_SUBRESOURCE_DATA initial{packed.data(),0,0};
        const D3D11_BUFFER_DESC transforms{propInstanceStride*static_cast<UINT>(PropScene{}.objects.size()),D3D11_USAGE_DYNAMIC,
            D3D11_BIND_VERTEX_BUFFER,D3D11_CPU_ACCESS_WRITE,0,0};
        return SUCCEEDED(device->CreateBuffer(&geometry,&initial,&propVertices))&&
               SUCCEEDED(device->CreateBuffer(&transforms,nullptr,&propTransforms));
    }

    bool create(ID3D11Device* d){
        const D3D11_INPUT_ELEMENT_DESC elements[]{
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",1,DXGI_FORMAT_R32G32_FLOAT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",2,DXGI_FORMAT_R32G32_FLOAT,0,32,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,40,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",3,DXGI_FORMAT_R32_FLOAT,0,offsetof(Vertex,green),D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        if(vertexCode.empty()||pixelCode.empty()||
           FAILED(d->CreateVertexShader(vertexCode.data(),vertexCode.size(),nullptr,&vs))||
           FAILED(d->CreatePixelShader(pixelCode.data(),pixelCode.size(),nullptr,&ps))||
           FAILED(d->CreateInputLayout(elements,6,vertexCode.data(),vertexCode.size(),&layout)))return false;

        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth=sizeof(Vertex)*maxEffectVertices;
        buffer.Usage=D3D11_USAGE_DYNAMIC;buffer.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        buffer.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        D3D11_SAMPLER_DESC sample{};
        sample.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sample.AddressU=sample.AddressV=sample.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sample.ComparisonFunc=D3D11_COMPARISON_NEVER;sample.MaxLOD=D3D11_FLOAT32_MAX;
        D3D11_RASTERIZER_DESC rasterDesc{};
        rasterDesc.FillMode=D3D11_FILL_SOLID;rasterDesc.CullMode=D3D11_CULL_NONE;
        rasterDesc.DepthClipEnable=TRUE;
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable=TRUE;depthDesc.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        depthDesc.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
        D3D11_BLEND_DESC blending{};
        auto& target=blending.RenderTarget[0];
        target.BlendEnable=TRUE;target.SrcBlend=D3D11_BLEND_SRC_ALPHA;
        target.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;target.BlendOp=D3D11_BLEND_OP_ADD;
        target.SrcBlendAlpha=D3D11_BLEND_ZERO;target.DestBlendAlpha=D3D11_BLEND_ONE;
        target.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        target.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_RED|D3D11_COLOR_WRITE_ENABLE_GREEN|D3D11_COLOR_WRITE_ENABLE_BLUE;
        if(FAILED(d->CreateBuffer(&buffer,nullptr,&vertices))||FAILED(d->CreateSamplerState(&sample,&sampler))||
           FAILED(d->CreateRasterizerState(&rasterDesc,&raster))||FAILED(d->CreateDepthStencilState(&depthDesc,&depth))||
           FAILED(d->CreateBlendState(&blending,&blend)))return false;
        if(!neckAtlas.empty()&&!createSamuraiCaps(d,depthDesc)&&logLine)
            logLine("Samurai wound caps: world material unavailable; native cap submission retained.");
        target.DestBlend=D3D11_BLEND_ONE;
        if(FAILED(d->CreateBlendState(&blending,&flashBlend)))return false;

        for(unsigned i=0;i<images.size();++i){
            const auto image=images[i];
            if(!image.width)continue;
            const bool spark=i>=legacyTextureCount;
            const auto codec=i==sawSparkTexture||i==mechSparkTexture?DXGI_FORMAT_BC1_UNORM:DXGI_FORMAT_BC3_UNORM;
            if(!createTexture(d,image,spark?equipmentTextures:asset,codec,&texture[i])){
                if(!spark)return false;
                // An optional particle texture must never suppress body
                // effects or disable the equipment's native contacts.
                texture[i]=texture[flashTexture];
            }
        }
        if(!takeoffCode.empty()&&!takeoff.create(d,takeoffPack,takeoffCode)&&logLine)
            logLine("Samurai takeoff: optional source shapes unavailable on this device.");
        if(takeoff.ready)distortion.createShaders(d,distortionVertexCode,distortionPixelCode);
        const bool hasProps=std::any_of(propAssets.begin(),propAssets.end(),[](const auto& pack){return !pack.bytes.empty();});
        if(hasProps&&!createProps(d,sample)){
            propSetupFailed=true;
            propTexture={};
            propVs.Reset();propLayout.Reset();propSampler.Reset();
            propVertices.Reset();propTransforms.Reset();
        }
        return true;
    }
};
// The ASI stays loaded for the process lifetime. Avoid COM teardown under the
// Windows loader lock when process termination reclaims the graphics objects.
static Graphics* gpu=nullptr;
static std::atomic<ID3D11Device*> publishedWorldDevice{nullptr};

struct DrawRange {unsigned first,count;};
std::array<DrawRange,textureCount> fill(const Scene& scene,Vertex* out){
    constexpr unsigned corners[]{0,1,2,2,1,3};
    unsigned total=0;
    std::array<DrawRange,textureCount> ranges{};
    for(unsigned slot=0;slot<textureCount;++slot){
        auto& range=ranges[slot];
        range.first=total;
        if(slot<3||slot==xboxFleckTexture){
            for(const auto& d:scene.drops)if(d.remaining&&d.texture==slot){
                const Vec color=d.green||slot==xboxFleckTexture?Vec{1,1,1}:Vec{0.53f,0.024f,0.017f};
                const float fade=std::min(1.0f,d.remaining/10.0f);
                for(auto c:corners){
                    const float u=static_cast<float>(c&1),v=static_cast<float>(c>>1);
                    out[total++]={d.position,d.velocity,slot==2?v:u,slot==2?1-u:v,
                                  (u*2-1)*d.length,(v*2-1)*d.width,color.x,color.y,color.z,0.9f*fade,d.green?1.f:0.f};
                }
            }
        }else if(slot<bloodTextureCount){
            for(const auto& m:scene.marks)if(m.remaining&&m.texture==slot){
                const Vec right=unit(cross(m.normal,{0,0,1}),{1,0,0});
                const Vec up=cross(right,m.normal);
                const Vec x=right*std::cos(m.angle)+up*std::sin(m.angle);
                const Vec y=cross(x,m.normal);
                const float alpha=0.72f*std::min(1.0f,m.remaining/120.0f);
                for(auto c:corners){
                    const float u=static_cast<float>(c&1),v=static_cast<float>(c>>1);
                    const Vec pos=m.position+(x*(u*2-1)+y*(v*2-1))*m.radius;
                    out[total++]={pos,{},u,v,0,0,1,1,1,alpha,m.green?1.f:0.f};
                }
            }
        }else if(slot<legacyTextureCount){
            const bool flame=slot==flameTexture,flash=slot==flashTexture;
            for(const auto& b:scene.blasts)if(b.remaining){
                const auto age=(b.ignition?flashLife:blastLife)-b.remaining;
                auto card=[&](Vec center,float width,float height,Vec color,float alpha){
                    for(auto c:corners){
                        const float u=static_cast<float>(c&1),v=static_cast<float>(c>>1);
                        out[total++]={center,{0,1,0},u,v,(u*2-1)*height,(v*2-1)*width,
                                      color.x,color.y,color.z,alpha};
                    }
                };
                // The blast sits at the supported pair, with a violet core
                // at separation and a warm flame that lingers near the floor.
                if(flash){
                    if(age>=flashLife)continue;
                    const float intensity=(flashLife-age)/float(flashLife);
                    const float radius=b.ignition?0.80f+0.065f*age:0.70f+0.09f*age;
                    const Vec color=b.ignition?Vec{2.5f,1.45f,3.25f}:Vec{3.1f,2.2f,1.55f};
                    const Vec center=b.position+Vec{0,0.35f,0};
                    card(center,radius,radius,color,intensity);
                    card(center,radius*0.22f,radius*1.85f,color,intensity*0.75f);
                    card(center,radius*1.85f,radius*0.22f,color,intensity*0.75f);
                }else if(!b.ignition){
                    if(flame&&age>=flameLife)continue;
                    const float radius=flame?0.60f+0.15f*age:0.52f+0.068f*age;
                    const Vec center=b.position+Vec{0,flame?0.35f:0.25f+0.025f*age,0};
                    const Vec color=flame?Vec{2.45f,1.36f,1.2f}:Vec{0.64f,0.24f,0.21f};
                    card(center,radius,radius,color,flame?1.0f-age/float(flameLife):0.68f*b.remaining/blastLife);
                }
            }
        }
        if(slot==flashTexture||slot>=legacyTextureCount)for(const auto& spark:scene.sparks)
            if(spark.remaining&&spark.texture==slot){
                const Vec color=slot!=flashTexture?Vec{1.20f,1.20f,1.20f}:
                    spark.saw?Vec{2.7f,1.22f,.37f}:Vec{.48f,1.25f,2.5f};
                const float width=spark.impact?.10f:.022f;
                for(const auto c:corners){
                    const float u=static_cast<float>(c&1),v=static_cast<float>(c>>1);
                    out[total++]={spark.position,spark.velocity,v,u,(u*2-1)*.11f,(v*2-1)*width,
                                  color.x,color.y,color.z,std::min(1.0f,spark.remaining/10.0f)};
                }
            }
        range.count=total-range.first;
    }
    return ranges;
}

struct RenderSurface {
    ID3D11RenderTargetView* color=nullptr;
    ID3D11DepthStencilView* depth=nullptr;
    D3D11_VIEWPORT viewport{};
};
bool render(ID3D11DeviceContext* c,const Scene& scene,Graphics& graphics,const PropScene& props={},
            const RenderSurface& surface={},const SamuraiCaps* caps=nullptr,bool* flameSubmitted=nullptr){
    if(flameSubmitted)*flameSubmitted=false;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    std::array<DrawRange,textureCount> ranges{};
    const auto alive=[](const auto& particle){return particle.remaining!=0;};
    const bool hasSprites=std::any_of(scene.drops.begin(),scene.drops.end(),alive)||
        std::any_of(scene.marks.begin(),scene.marks.end(),alive)||
        std::any_of(scene.blasts.begin(),scene.blasts.end(),alive)||
        std::any_of(scene.sparks.begin(),scene.sparks.end(),alive);
    if(hasSprites&&SUCCEEDED(c->Map(graphics.vertices.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))){
        ranges=fill(scene,static_cast<Vertex*>(mapped.pData));
        c->Unmap(graphics.vertices.Get(),0);
    }
    const bool drawProps=props.count&&props.count<=props.objects.size()&&graphics.propTransforms&&
        SUCCEEDED(c->Map(graphics.propTransforms.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped));
    if(drawProps){
        auto out=static_cast<Byte*>(mapped.pData);
        for(unsigned index=0;index<props.count;++index)
            memcpy(out+index*propInstanceStride,props.objects[index].transform.data(),propInstanceStride);
        c->Unmap(graphics.propTransforms.Get(),0);
    }
    if(props.count&&!drawProps)equipmentReady.store(false,std::memory_order_release);
    const bool drawTakeoff=graphics.takeoff.ready&&std::any_of(scene.takeoffs.begin(),scene.takeoffs.end(),
        [](const SamuraiTakeoff::Surface& effect){return effect.active;});
    const bool drawEffects=std::any_of(ranges.begin(),ranges.end(),[](auto range){return range.count!=0;});
    const bool drawCaps=caps&&graphics.capTransforms&&
        SUCCEEDED(c->Map(graphics.capTransforms.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped));
    if(drawCaps){
        auto output=static_cast<Byte*>(mapped.pData);
        for(unsigned key=0;key<caps->size();++key){
            const auto& cap=(*caps)[key];
            if(cap.count)memcpy(output+key*64,cap.transform.data(),64);
        }
        c->Unmap(graphics.capTransforms.Get(),0);
    }
    if(!drawTakeoff&&!drawProps&&!drawEffects&&!drawCaps)return false;

    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11GeometryShader> gs;
    ComPtr<ID3D11HullShader> hs;
    ComPtr<ID3D11DomainShader> ds;
    std::array<ID3D11ClassInstance*,D3D11_SHADER_MAX_INTERFACES> vsClasses{},psClasses{},gsClasses{},hsClasses{},dsClasses{};
    UINT vsCount=static_cast<UINT>(vsClasses.size()),psCount=static_cast<UINT>(psClasses.size());
    UINT gsCount=static_cast<UINT>(gsClasses.size()),hsCount=static_cast<UINT>(hsClasses.size()),
         dsCount=static_cast<UINT>(dsClasses.size());
    c->GSGetShader(&gs,gsClasses.data(),&gsCount);c->HSGetShader(&hs,hsClasses.data(),&hsCount);
    c->DSGetShader(&ds,dsClasses.data(),&dsCount);
    c->VSGetShader(&vs,vsClasses.data(),&vsCount);
    c->PSGetShader(&ps,psClasses.data(),&psCount);
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vertices;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11ShaderResourceView> texture;
    ComPtr<ID3D11Predicate> predicate;BOOL predicateValue=FALSE;
    c->GetPredication(&predicate,&predicateValue);
    D3D11_PRIMITIVE_TOPOLOGY topology{};
    UINT stride=0,offset=0,stencil=0,mask=0;
    FLOAT factors[4]{};
    c->IAGetInputLayout(&layout);c->IAGetVertexBuffers(0,1,&vertices,&stride,&offset);
    c->IAGetPrimitiveTopology(&topology);c->RSGetState(&raster);
    c->OMGetDepthStencilState(&depth,&stencil);c->OMGetBlendState(&blend,factors,&mask);
    c->PSGetSamplers(0,1,&sampler);c->PSGetShaderResources(0,1,&texture);

    // The last native mesh can leave a false occlusion predicate bound. It
    // describes that mesh, not an independently anchored effect or hand prop.
    // Keep scene depth testing; restore the exact native predicate afterward.
    c->SetPredication(nullptr,FALSE);
    static bool loggedPredicate=false;
    if(predicate&&!loggedPredicate&&logLine){
        loggedPredicate=true;logLine("NG2 effects: isolated an inherited native mesh predicate; scene depth retained.");
    }
    const UINT ownStride=sizeof(Vertex),ownOffset=0;
    c->IASetInputLayout(graphics.layout.Get());c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(graphics.vs.Get(),nullptr,0);c->PSSetShader(graphics.ps.Get(),nullptr,0);
    // A native pass can leave these stages bound when the world batch ends.
    // They belong to its own topology, not our effect triangles. Isolate the
    // additive draw instead of silently discarding the entire queued batch.
    c->GSSetShader(nullptr,nullptr,0);c->HSSetShader(nullptr,nullptr,0);c->DSSetShader(nullptr,nullptr,0);
    c->PSSetSamplers(0,1,graphics.sampler.GetAddressOf());
    c->RSSetState(graphics.raster.Get());c->OMSetDepthStencilState(graphics.depth.Get(),0);
    c->OMSetBlendState(graphics.blend.Get(),nullptr,UINT_MAX);
    if(drawCaps){
        ComPtr<ID3D11Buffer> nativeIndex,nativeInstance;
        DXGI_FORMAT indexFormat{};
        UINT indexOffset=0,instanceStride=0,instanceOffset=0;
        c->IAGetIndexBuffer(&nativeIndex,&indexFormat,&indexOffset);
        c->IAGetVertexBuffers(1,1,&nativeInstance,&instanceStride,&instanceOffset);
        c->IASetInputLayout(graphics.capLayout.Get());
        c->VSSetShader(graphics.capVs.Get(),nullptr,0);
        c->PSSetShader(graphics.capPs.Get(),nullptr,0);
        c->PSSetShaderResources(0,1,graphics.capColor.GetAddressOf());
        constexpr UINT capStride=28,transformStride=64;
        for(unsigned key=0;key<caps->size();++key){
            const auto& cap=(*caps)[key];
            if(!cap.count)continue;
            const UINT transformOffset=key*64;
            c->IASetVertexBuffers(0,1,&cap.vertices,&capStride,&ownOffset);
            c->IASetVertexBuffers(1,1,graphics.capTransforms.GetAddressOf(),&transformStride,&transformOffset);
            c->IASetIndexBuffer(cap.indices,DXGI_FORMAT_R16_UINT,0);
            c->OMSetDepthStencilState(cap.transform[15]>=0.999f?graphics.capDepth.Get():graphics.depth.Get(),0);
            c->DrawIndexedInstanced(cap.count,1,0,0,0);
        }
        c->IASetIndexBuffer(nativeIndex.Get(),indexFormat,indexOffset);
        c->IASetVertexBuffers(1,1,nativeInstance.GetAddressOf(),&instanceStride,&instanceOffset);
        c->IASetInputLayout(graphics.layout.Get());
        c->VSSetShader(graphics.vs.Get(),nullptr,0);
        c->PSSetShader(graphics.ps.Get(),nullptr,0);
        c->OMSetDepthStencilState(graphics.depth.Get(),0);
    }
    if(drawProps){
        ComPtr<ID3D11Buffer> nativeInstanceBuffer;
        UINT nativeInstanceStride=0,nativeInstanceOffset=0;
        c->IAGetVertexBuffers(1,1,&nativeInstanceBuffer,&nativeInstanceStride,&nativeInstanceOffset);
        constexpr UINT propStride=sizeof(PropVertex);
        c->IASetInputLayout(graphics.propLayout.Get());c->VSSetShader(graphics.propVs.Get(),nullptr,0);
        c->IASetVertexBuffers(0,1,graphics.propVertices.GetAddressOf(),&propStride,&ownOffset);
        c->PSSetSamplers(0,1,graphics.propSampler.GetAddressOf());
        for(unsigned index=0;index<props.count;++index){
            const auto kind=props.objects[index].kind;
            if(kind==ChainsawOptic)c->OMSetBlendState(graphics.flashBlend.Get(),nullptr,UINT_MAX);
            const UINT instanceOffset=index*propInstanceStride;
            c->IASetVertexBuffers(1,1,graphics.propTransforms.GetAddressOf(),&propInstanceStride,&instanceOffset);
            const auto& parts=graphics.propRanges[kind];
            for(unsigned i=0;i<parts.size()&&parts[i].count;++i){
                c->PSSetShaderResources(0,1,graphics.propTexture[kind][i].GetAddressOf());
                c->DrawInstanced(parts[i].count,1,parts[i].first,0);
            }
            if(kind==ChainsawOptic)c->OMSetBlendState(graphics.blend.Get(),nullptr,UINT_MAX);
        }
        c->IASetVertexBuffers(1,1,nativeInstanceBuffer.GetAddressOf(),&nativeInstanceStride,&nativeInstanceOffset);
        c->IASetInputLayout(graphics.layout.Get());c->VSSetShader(graphics.vs.Get(),nullptr,0);
        c->PSSetSamplers(0,1,graphics.sampler.GetAddressOf());
        equipmentReady.store(true,std::memory_order_release);
    }
    c->IASetVertexBuffers(0,1,graphics.vertices.GetAddressOf(),&ownStride,&ownOffset);
    // Stamps lie on geometry. Draw them before the airborne spray.
    for(unsigned i:{3u,4u,5u,6u,0u,1u,2u,xboxFleckTexture,flashTexture,sawSparkTexture,mechSparkTexture,impactSparkTexture})
      if(ranges[i].count&&graphics.texture[i]){
        const auto effectBlend=(i==flameTexture||(i>=flashTexture&&i!=xboxFleckTexture))?
            graphics.flashBlend.Get():graphics.blend.Get();
        c->OMSetBlendState(effectBlend,nullptr,UINT_MAX);
        c->PSSetShaderResources(0,1,graphics.texture[i].GetAddressOf());
        c->Draw(ranges[i].count,ranges[i].first);
        if(flameSubmitted&&i==flameTexture)*flameSubmitted=true;
    }

    bool drewDistortion=false;
    if(drawTakeoff&&graphics.distortion.color&&
       std::any_of(scene.takeoffs.begin(),scene.takeoffs.end(),[](const auto& effect){
           return effect.active&&effect.variant<takeoffPack.available&&effect.age<SamuraiTakeoff::frameCount&&
                  !distortionTimelines[effect.variant][effect.age].empty();
       })&&graphics.distortion.copy(c,surface.color,surface.depth,surface.viewport)){
        ComPtr<ID3D11ShaderResourceView> resource;
        ComPtr<ID3D11SamplerState> sample;
        c->PSGetShaderResources(3,1,&resource);
        c->PSGetSamplers(3,1,&sample);
        c->PSSetShaderResources(3,1,graphics.distortion.color.GetAddressOf());
        c->PSSetSamplers(3,1,graphics.distortion.sampler.GetAddressOf());
        c->OMSetBlendState(graphics.blend.Get(),nullptr,UINT_MAX);
        c->PSSetShader(graphics.distortion.ps.Get(),nullptr,0);
        drewDistortion=graphics.takeoff.draw(c,distortionTimelines,takeoffPack.available,scene.takeoffs,
            graphics.distortion.vs.Get(),GroundShockDistortion::sourceAmplitude);
        c->PSSetShaderResources(3,1,resource.GetAddressOf());
        c->PSSetSamplers(3,1,sample.GetAddressOf());
        c->PSSetShader(graphics.ps.Get(),nullptr,0);
    }
    bool drewTakeoff=false;
    if(drawTakeoff) {
        c->OMSetBlendState(graphics.flashBlend.Get(),nullptr,UINT_MAX);
        drewTakeoff=graphics.takeoff.draw(c,takeoffPack.variants,takeoffPack.available,scene.takeoffs);
    }

    c->SetPredication(predicate.Get(),predicateValue);
    c->PSSetShaderResources(0,1,texture.GetAddressOf());c->PSSetSamplers(0,1,sampler.GetAddressOf());
    c->OMSetBlendState(blend.Get(),factors,mask);c->OMSetDepthStencilState(depth.Get(),stencil);
    c->RSSetState(raster.Get());c->VSSetShader(vs.Get(),vsClasses.data(),vsCount);
    c->PSSetShader(ps.Get(),psClasses.data(),psCount);
    c->GSSetShader(gs.Get(),gsClasses.data(),gsCount);c->HSSetShader(hs.Get(),hsClasses.data(),hsCount);
    c->DSSetShader(ds.Get(),dsClasses.data(),dsCount);
    for(unsigned i=0;i<vsCount;++i)vsClasses[i]->Release();
    for(unsigned i=0;i<psCount;++i)psClasses[i]->Release();
    for(unsigned i=0;i<gsCount;++i)if(gsClasses[i])gsClasses[i]->Release();
    for(unsigned i=0;i<hsCount;++i)if(hsClasses[i])hsClasses[i]->Release();
    for(unsigned i=0;i<dsCount;++i)if(dsClasses[i])dsClasses[i]->Release();
    c->IASetPrimitiveTopology(topology);c->IASetInputLayout(layout.Get());
    c->IASetVertexBuffers(0,1,vertices.GetAddressOf(),&stride,&offset);
    return drewDistortion||drewTakeoff||drawEffects||drawProps||drawCaps;
}

bool readable(const void* address,size_t size){
    MEMORY_BASIC_INFORMATION m{};
    return address&&VirtualQuery(address,&m,sizeof(m))&&m.State==MEM_COMMIT&&
           !(m.Protect&(PAGE_NOACCESS|PAGE_GUARD))&&
           reinterpret_cast<uintptr_t>(address)-reinterpret_cast<uintptr_t>(m.BaseAddress)<=m.RegionSize&&
           size<=m.RegionSize-(reinterpret_cast<uintptr_t>(address)-reinterpret_cast<uintptr_t>(m.BaseAddress));
}
template<class T> T read(const Byte* address,size_t offset){
    T result{};
    if(address&&offset<=UINTPTR_MAX-reinterpret_cast<uintptr_t>(address)){
        auto field=reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(address)+offset);
        if(readable(field,sizeof(result)))std::memcpy(&result,field,sizeof(result));
    }
    return result;
}
const void* shaderPointer(bool vertex,int key){
    const auto head=read<Byte*>(base,vertex?0x42fa618:0x42fa608);
    if(read<unsigned char>(head,0x19)!=1)return nullptr;
    auto node=read<Byte*>(head,8);
    for(unsigned depth=0;node&&node!=head&&depth<32;++depth){
        if(!readable(node,0x30)||read<unsigned char>(node,0x19)!=0)return nullptr;
        const auto index=read<int>(node,0x20);
        if(key==index){
            const auto descriptor=read<Byte*>(read<Byte*>(node,0x28),8);
            if(read<Byte*>(descriptor,0)!=base+(vertex?0xa427f0:0xa42588))return nullptr;
            return read<void*>(descriptor,0x28);
        }
        node=read<Byte*>(node,key<index?0:16);
    }
    return nullptr;
}
using DrawIndexed=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,UINT,UINT,INT);
static DrawIndexed originalDraw=nullptr;
using SetTargets=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,UINT,ID3D11RenderTargetView* const*,ID3D11DepthStencilView*);
using Draw=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,UINT,UINT);
using FinishCommands=HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,BOOL,ID3D11CommandList**);
static SetTargets originalSetTargets=nullptr;
static Draw originalPlainDraw=nullptr;
static FinishCommands originalFinishCommands=nullptr;
static std::atomic<ID3D11DeviceContext*> worker{nullptr};
static std::atomic<ID3D11DeviceContext*> candidateWorker{nullptr};
static std::mutex worldBindingLock;
static std::atomic<ID3D11DeviceContext*> batchWorker{nullptr};
static std::array<void*,4> worldHookEntries{};
static std::atomic<bool> worldHooksReady{false},refreshWorldBinding{true};
static std::atomic<uint64_t> qualifiedView{0};
static uint64_t lastBindingProbe=0;
// Kept set through initialization and any pending idle scene-copy warmup.
static std::atomic<bool> graphicsPending{false};
static std::array<const void*,2> worldVs{},worldPs{},candidateVs{},candidatePs{};
static std::atomic<bool> attemptedHook{false};
static bool gpuFailed=false;

static ID3D11DeviceContext* nativeWorldContext(){
    const auto root=read<Byte*>(base,0x42fcf60);
    const auto owner=read<Byte*>(root,0x2b28);
    return read<ID3D11DeviceContext*>(owner,0x10);
}
static std::array<void*,4> hookEntries(ID3D11DeviceContext* context){
    const auto table=read<Byte*>(reinterpret_cast<Byte*>(context),0);
    return {read<void*>(table,12*sizeof(void*)),read<void*>(table,33*sizeof(void*)),
            read<void*>(table,13*sizeof(void*)),read<void*>(table,114*sizeof(void*))};
}
static void publishWorldCandidate(){
    if(!worldHooksReady.load(std::memory_order_acquire))return;
    const auto serial=viewSerial.load(std::memory_order_relaxed);
    const auto qualified=qualifiedView.load(std::memory_order_acquire);
    const bool refresh=refreshWorldBinding.exchange(false,std::memory_order_acq_rel);
    // Retry boundedly if a live prop or blast lost its native draw. Ordinary
    // uninterrupted gameplay keeps its qualified context and shader objects.
    constexpr uint64_t retryViews=6;
    if(!refresh&&(serial-lastBindingProbe<retryViews||serial-qualified<retryViews))return;
    lastBindingProbe=serial;
    const auto context=nativeWorldContext();
    const bool hooked=context&&hookEntries(context)==worldHookEntries;
    const std::array<const void*,2> vs{shaderPointer(true,858),shaderPointer(true,867)};
    const std::array<const void*,2> ps{shaderPointer(false,213),shaderPointer(false,238)};
    const bool shadersReady=(vs[0]&&ps[0])||(vs[1]&&ps[1]);
    std::lock_guard<std::mutex> guard(worldBindingLock);
    candidateVs=vs;
    candidatePs=ps;
    candidateWorker.store(hooked&&shadersReady?context:nullptr,std::memory_order_release);
}
struct WorldBatch {
    uint64_t serial=0;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID3D11Buffer> camera;
    UINT first=0,count=0;
    D3D11_VIEWPORT viewport{};
};
// Normal submissions release the batch in flushWorld. An interrupted
// submission may still own COM references at process termination.
static auto& worldBatch=*new WorldBatch;
static thread_local bool drawingEffects=false;
static std::atomic<uint64_t> lastWarmupView{0};

static bool ensureGraphics(ID3D11DeviceContext* context){
    if(gpu)return true;
    if(gpuFailed)return false;
    RenderProfile::Scope profile(RenderProfile::EffectsSetup);
    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    auto resources=std::unique_ptr<Graphics>(new(std::nothrow) Graphics);
    // Only create resources on the verified world worker's device.
    if(!resources||!device||(device->GetCreationFlags()&D3D11_CREATE_DEVICE_SINGLETHREADED)||
       !resources->create(device.Get())){
        gpuFailed=true;
        graphicsPending.store(false,std::memory_order_release);
        logLine("NG2 effects: graphics initialization failed.");
        return false;
    }
    resources->worldDevice=std::move(device);
    if(resources->propSetupFailed){
        propGraphicsUnavailable.store(true,std::memory_order_release);
        propActive.store(false,std::memory_order_release);
        logLine("NG2 effects: equipment graphics unavailable; blood and world effects remain active.");
    }
    gpu=resources.release();
    // Publish the device retained by the process-lifetime graphics resources.
    // The deferred context identifies render callbacks only. The gameplay
    // thread must never call through it after the renderer retires it.
    publishedWorldDevice.store(gpu->worldDevice.Get(),std::memory_order_release);
    samuraiCapsReady.store(bool(gpu->capTransforms),std::memory_order_release);
    graphicsPending.store(gpu->distortion.wantsWarmup(),std::memory_order_release);
    return true;
}

static bool worldPass(ID3D11DeviceContext* context,const std::array<const void*,2>& vertex,
                      const std::array<const void*,2>& pixel){
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    context->VSGetShader(&vs,nullptr,nullptr);
    if(!vs||(vs.Get()!=vertex[0]&&vs.Get()!=vertex[1]))return false;
    context->PSGetShader(&ps,nullptr,nullptr);
    if(!ps||!((vs.Get()==vertex[0]&&ps.Get()==pixel[0])||
              (vs.Get()==vertex[1]&&ps.Get()==pixel[1])))return false;
    ComPtr<ID3D11RenderTargetView> color,extra;
    ComPtr<ID3D11DepthStencilView> depth;
    ID3D11RenderTargetView* targets[2]{};
    context->OMGetRenderTargets(2,targets,&depth);color.Attach(targets[0]);extra.Attach(targets[1]);
    if(!color||extra||!depth)return false;
    ComPtr<ID3D11Buffer> camera;
    context->VSGetConstantBuffers(2,1,&camera);
    if(!camera)return false;
    UINT views=0;
    context->RSGetViewports(&views,nullptr);
    return views==1;
}
// Caller holds worldBindingLock. Only the current native candidate can
// qualify, and it must be on the device that owns the effect buffers.
static bool bindWorldWorker(ID3D11DeviceContext* context){
    const auto owned=worker.load(std::memory_order_relaxed);
    const auto offered=candidateWorker.load(std::memory_order_relaxed);
    if(context!=offered||!worldPass(context,candidateVs,candidatePs))return false;
    if(owned!=context){
        if(const auto published=publishedWorldDevice.load(std::memory_order_acquire)){
            ComPtr<ID3D11Device> device;
            context->GetDevice(&device);
            if(device.Get()!=published)return false;
        }
    }
    if(owned!=context||worldVs!=candidateVs||worldPs!=candidatePs){
        worldVs=candidateVs;
        worldPs=candidatePs;
        worker.store(context,std::memory_order_release);
        if(logLine)logLine(owned?"NG2 effects: gameplay world worker requalified.":"NG2 effects: gameplay world worker qualified by native color, depth and camera.");
    }
    return true;
}

// Queue against the exact native target, depth and camera range. Injecting
// after the first world mesh let later opaque meshes overwrite our transparent
// effects (which correctly do not write depth), including the hand props.
enum class BatchEnd { CommandList, RenderTargets, PlainDraw };
static void flushWorld(ID3D11DeviceContext* c,BatchEnd boundary=BatchEnd::CommandList,
                       ID3D11RenderTargetView* incomingColor=nullptr,ID3D11DepthStencilView* incomingDepth=nullptr){
    if(drawingEffects||c!=batchWorker.load(std::memory_order_acquire))return;
    std::lock_guard<std::mutex> guard(worldBindingLock);
    if(c!=batchWorker.load(std::memory_order_relaxed)||!worldBatch.serial)return;
    if(boundary==BatchEnd::RenderTargets&&incomingColor==worldBatch.target.Get()&&incomingDepth==worldBatch.depth.Get())return;
    if(boundary==BatchEnd::PlainDraw&&worldPass(c,worldVs,worldPs))return;
    if(auditing.load(std::memory_order_relaxed))++auditFlush;
    auto batch=std::move(worldBatch);worldBatch={};
    batchWorker.store(nullptr,std::memory_order_release);
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    c->OMGetRenderTargets(1,&target,&depth);
    if(target.Get()!=batch.target.Get()||depth.Get()!=batch.depth.Get()||batch.serial<=drawnView)return;
    const bool effectsVisible=active.load(std::memory_order_acquire);
    const bool propVisible=propActive.load(std::memory_order_acquire);
    const bool capVisible=batch.serial==samuraiCapSerial.load(std::memory_order_acquire);
    if(c!=worker.load(std::memory_order_acquire)||gpuFailed||(!effectsVisible&&!propVisible&&!capVisible))return;
    if(!ensureGraphics(c))return;
    Scene scene{};
    PropScene props;
    std::optional<SamuraiCaps> caps;
    bool hasCaps=false;
    {
        std::lock_guard<std::mutex> guard(snapshotLock);
        if(effectsVisible)scene=published;
        if(propVisible&&gpu->propTransforms)props=publishedProps;
        if(capVisible&&samuraiGameplayView.load(std::memory_order_acquire)&&
           batch.serial==samuraiCapSerial.load(std::memory_order_relaxed)){
            caps=queuedSamuraiCaps;
            for(unsigned key=4;key<caps->size();++key){
                auto& cap=(*caps)[key];
                if(cap.count&&ActorLifetime::generation(key/4)!=cap.generation)cap.count=0;
                hasCaps|=cap.count!=0;
            }
        }
    }
    ComPtr<ID3D11Buffer> priorCamera;
    ComPtr<ID3D11DeviceContext1> ranged;
    UINT priorFirst=0,priorCount=0;
    c->QueryInterface(IID_PPV_ARGS(&ranged));
    if(ranged){
        ranged->VSGetConstantBuffers1(2,1,&priorCamera,&priorFirst,&priorCount);
        ranged->VSSetConstantBuffers1(2,1,batch.camera.GetAddressOf(),&batch.first,&batch.count);
    }else{
        c->VSGetConstantBuffers(2,1,&priorCamera);
        c->VSSetConstantBuffers(2,1,batch.camera.GetAddressOf());
    }
    UINT viewportCount=0;c->RSGetViewports(&viewportCount,nullptr);
    std::array<D3D11_VIEWPORT,D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> priorViewports{};
    viewportCount=std::min<UINT>(viewportCount,priorViewports.size());
    c->RSGetViewports(&viewportCount,priorViewports.data());
    c->RSSetViewports(1,&batch.viewport);
    drawingEffects=true;
    bool flameSubmitted=false;
    const bool rendered=[&] {
        RenderProfile::Scope profile(RenderProfile::EffectsDraw);
        return render(c,scene,*gpu,props,{batch.target.Get(),batch.depth.Get(),batch.viewport},hasCaps?&*caps:nullptr,&flameSubmitted);
    }();
    drawingEffects=false;
    if(gpu->distortion.wantsWarmup())graphicsPending.store(true,std::memory_order_release);
    if(ranged)ranged->VSSetConstantBuffers1(2,1,priorCamera.GetAddressOf(),&priorFirst,&priorCount);
    else c->VSSetConstantBuffers(2,1,priorCamera.GetAddressOf());
    c->RSSetViewports(viewportCount,priorViewports.data());
    if(rendered){
        if(auditing.load(std::memory_order_relaxed))++auditRendered;
        drawnView=batch.serial;
        if(flameSubmitted){
            for(size_t index=0;index<scene.blasts.size();++index){
                const auto& blast=scene.blasts[index];
                if(blast.ignition||blast.remaining<=blastLife-flameLife||
                   blast.sequence<=submittedBlast[index].load(std::memory_order_relaxed))continue;
                submittedBlast[index].store(blast.sequence,std::memory_order_release);
                if(logLine){
                    char line[112];
                    std::snprintf(line,sizeof(line),"NG2 blood: grapple blast %llu flame draw submitted.",
                                  static_cast<unsigned long long>(blast.sequence));
                    logLine(line);
                }
            }
        }
        static bool loggedSamuraiCaps=false;
        if(hasCaps&&!loggedSamuraiCaps&&logLine){
            loggedSamuraiCaps=true;
            logLine("Samurai wound caps: depth-tested fitted world draw submitted.");
        }
        if(effectsVisible&&!loggedDraw){
            loggedDraw=true;logLine("NG2 blood: first depth-tested world draw submitted.");
        }
        for(unsigned index=0;index<props.count;++index){
            const auto kind=props.objects[index].kind;
            if(loggedProp[kind])continue;
            loggedProp[kind]=true;
            logLine(kind==Blade?"NG2 grapple: first remaining-hand blade draw submitted.":
                    kind==Kunai?"NG2 grapple: first remaining-hand explosive kunai draw submitted.":
                                "NG2 wounded shuriken: first world draw submitted.");
        }
    }
}
static bool drawCapSurface(ID3D11DeviceContext* c,UINT count,UINT start,INT index){
    if(start||index||!count||count>maxCapIndices)return false;
    const auto first=capSurfaces[count].load(std::memory_order_acquire);
    if(!first)return false;
    ComPtr<ID3D11Buffer> ib;
    DXGI_FORMAT format{};
    UINT offset=0;
    c->IAGetIndexBuffer(&ib,&format,&offset);
    if(!ib||format!=DXGI_FORMAT_R16_UINT||offset)return false;
    // A native draw may have the same index count. Check the immutable cap
    // index first so those draws never read or inspect their vertex buffers.
    auto match=first;
    while(match&&match->indices.Get()!=ib.Get())match=match->next;
    if(!match)return false;
    ComPtr<ID3D11Buffer> vb;
    UINT stride=0;
    c->IAGetVertexBuffers(0,1,&vb,&stride,&offset);
    if(!vb||offset)return false;
    while(match&&(match->indices.Get()!=ib.Get()||match->vertices.Get()!=vb.Get()))match=match->next;
    if(!match)return false;
    // The same cap buffers may be recorded by the actor worker before the
    // blood renderer has a world batch, including in a multi-target pass.
    ComPtr<ID3D11RenderTargetView> target;
    c->OMGetRenderTargets(1,&target,nullptr);
    if(!target)return false;
    ComPtr<ID3D11PixelShader> shader;
    c->PSGetShader(&shader,nullptr,nullptr);
    if(!shader)return false;
    ComPtr<ID3D11ShaderResourceView> prior;
    c->PSGetShaderResources(0,1,&prior);
    if(prior){
        D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
        prior->GetDesc(&desc);
        if(desc.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D)return false;
    }
    c->PSSetShaderResources(0,1,match->color.GetAddressOf());
    originalDraw(c,count,start,index);
    c->PSSetShaderResources(0,1,prior.GetAddressOf());
    return true;
}
void STDMETHODCALLTYPE drawIndexed(ID3D11DeviceContext* c,UINT count,UINT start,INT index){
    if(drawingEffects||!drawCapSurface(c,count,start,index))
        originalDraw(c,count,start,index);
    if(drawingEffects)return;
    if(auditing.load(std::memory_order_acquire)){
        std::lock_guard<std::mutex> guard(worldBindingLock);
        ++auditDraws;
        const auto bound=worker.load(std::memory_order_relaxed);
        if(c==bound)++auditOwned;
        if(bound&&worldPass(c,worldVs,worldPs)){
            if(c==bound)++auditWorld;
            else{++auditForeignWorld;auditForeign.store(reinterpret_cast<uintptr_t>(c));}
        }
    }
    const auto offered=candidateWorker.load(std::memory_order_acquire);
    if(c!=offered||c==batchWorker.load(std::memory_order_acquire))return;
    const auto serial=viewSerial.load(std::memory_order_acquire);
    const auto capSerial=samuraiCapSerial.load(std::memory_order_acquire);
    const bool capVisible=capSerial&&serial>=capSerial&&serial-capSerial<=1;
    const bool visible=active.load(std::memory_order_acquire)||propActive.load(std::memory_order_acquire)||capVisible;
    if(!visible&&!graphicsPending.load(std::memory_order_acquire))return;
    if(!serial||serial<=drawnView.load(std::memory_order_acquire)||
       (!visible&&serial==lastWarmupView.load(std::memory_order_acquire)))return;
    std::lock_guard<std::mutex> guard(worldBindingLock);
    if(gpuFailed||serial<=drawnView.load(std::memory_order_relaxed)||
       (!visible&&serial==lastWarmupView.load(std::memory_order_relaxed)))return;
    const auto queued=worldBatch.serial;
    if(queued&&(c==batchWorker.load(std::memory_order_relaxed)||queued>=serial))return;
    if(!bindWorldWorker(c))return;
    // An old context may be retired before FinishCommandList. Only discard
    // its older pending batch after the replacement passes native validation.
    if(queued){
        worldBatch={};
        batchWorker.store(nullptr,std::memory_order_release);
    }
    qualifiedView.store(serial,std::memory_order_release);
    // Allocate before any effects exist. No draw or native state change.
    if(!visible){
        lastWarmupView=serial;
        if(ensureGraphics(c)&&gpu->distortion.wantsWarmup()){
            ComPtr<ID3D11RenderTargetView> color;
            c->OMGetRenderTargets(1,&color,nullptr);
            UINT views=1;
            D3D11_VIEWPORT viewport{};
            c->RSGetViewports(&views,&viewport);
            gpu->distortion.warm(gpu->worldDevice.Get(),color.Get(),viewport);
            graphicsPending.store(gpu->distortion.wantsWarmup(),std::memory_order_release);
        }
        return;
    }
    worldBatch.serial=serial;
    if(auditing.load(std::memory_order_relaxed))++auditQueued;
    c->OMGetRenderTargets(1,&worldBatch.target,&worldBatch.depth);
    ComPtr<ID3D11DeviceContext1> ranged;c->QueryInterface(IID_PPV_ARGS(&ranged));
    if(ranged)ranged->VSGetConstantBuffers1(2,1,&worldBatch.camera,&worldBatch.first,&worldBatch.count);
    else c->VSGetConstantBuffers(2,1,&worldBatch.camera);
    UINT countViews=1;c->RSGetViewports(&countViews,&worldBatch.viewport);
    batchWorker.store(c,std::memory_order_release);
}
void STDMETHODCALLTYPE setTargets(ID3D11DeviceContext* c,UINT count,ID3D11RenderTargetView* const* targets,ID3D11DepthStencilView* depth){
    flushWorld(c,BatchEnd::RenderTargets,count&&targets?targets[0]:nullptr,depth);
    originalSetTargets(c,count,targets,depth);
}
void STDMETHODCALLTYPE plainDraw(ID3D11DeviceContext* c,UINT count,UINT start){
    // The host's fullscreen/UI draw can retain the world color target.
    flushWorld(c,BatchEnd::PlainDraw);
    originalPlainDraw(c,count,start);
}
HRESULT STDMETHODCALLTYPE finishCommands(ID3D11DeviceContext* c,BOOL restore,ID3D11CommandList** commands){
    // Also cover a worker list that ends on the world target with no target
    // switch or fullscreen draw. Do not retain scene COM objects into teardown.
    flushWorld(c);
    return originalFinishCommands(c,restore,commands);
}
void armRenderer(bool initial=false){
    if(attemptedHook.load(std::memory_order_acquire)||(vertexCode.empty()&&neckAtlas.empty()))return;
    auto context=nativeWorldContext();
    const auto entries=hookEntries(context);
    if(!entries[0]||context->GetType()!=D3D11_DEVICE_CONTEXT_DEFERRED)return;
    const std::array<const void*,2> vertexShaders{shaderPointer(true,858),shaderPointer(true,867)};
    const std::array<const void*,2> pixelShaders{shaderPointer(false,213),shaderPointer(false,238)};
    const bool effectsReady=!vertexCode.empty()&&((vertexShaders[0]&&pixelShaders[0])||
                                                (vertexShaders[1]&&pixelShaders[1]));
    if(!effectsReady&&(!vertexCode.empty()||neckAtlas.empty()))return;
    // A first player update can race mod initialization. Publish only one
    // hook set and leave the already accepted native renderer untouched.
    if(attemptedHook.exchange(true,std::memory_order_acq_rel))return;
    RenderProfile::Scope profile(RenderProfile::EffectsHook);
    const std::array<void*,4> callbacks{reinterpret_cast<void*>(drawIndexed),reinterpret_cast<void*>(setTargets),reinterpret_cast<void*>(plainDraw),reinterpret_cast<void*>(finishCommands)};
    const std::array<void**,4> originals{reinterpret_cast<void**>(&originalDraw),reinterpret_cast<void**>(&originalSetTargets),reinterpret_cast<void**>(&originalPlainDraw),reinterpret_cast<void**>(&originalFinishCommands)};
    unsigned created=0;
    for(;created<entries.size();++created)if(!entries[created]||MH_CreateHook(entries[created],callbacks[created],originals[created])!=MH_OK)break;
    bool enabled=created==entries.size();
    if(enabled)for(auto address:entries)if(MH_QueueEnableHook(address)!=MH_OK){enabled=false;break;}
    if(enabled)enabled=MH_ApplyQueued()==MH_OK;
    if(!enabled){
        for(unsigned i=0;i<created;++i)MH_QueueDisableHook(entries[i]);
        MH_ApplyQueued();
        for(unsigned i=0;i<created;++i)MH_RemoveHook(entries[i]);
        logLine("NG2 blood: complete world-pass hooks unavailable.");return;
    }
    worldHookEntries=entries;
    graphicsPending.store(true,std::memory_order_release);
    worldHooksReady.store(true,std::memory_order_release);
    logLine(initial?"NG2 blood: native world render hook ready during mod startup.":
                    "NG2 blood: native world render hook ready.");
}
}

void prepareWorldRenderer(){armRenderer(true);}
void registerWoundSurface(ID3D11Buffer* vertices,ID3D11Buffer* indices,unsigned count,Palette palette){
    if(!vertices||!indices||!count||count>maxCapIndices||palette!=Palette::Neck||neckAtlas.empty())return;
    const std::lock_guard guard(capRegistrationLock);
    const auto first=capSurfaces[count].load(std::memory_order_relaxed);
    for(auto entry=first;entry;entry=entry->next)
        if(entry->vertices.Get()==vertices&&entry->indices.Get()==indices)return;
    ComPtr<ID3D11Device> device,indexDevice;
    vertices->GetDevice(&device);
    indices->GetDevice(&indexDevice);
    if(!device||device.Get()!=indexDevice.Get())return;
    const auto color=neckSurface(device.Get());
    if(!color)return;
    const auto entry=new(std::nothrow) CapSurface{vertices,indices,color,first};
    if(entry)capSurfaces[count].store(entry,std::memory_order_release);
}

bool queueSamuraiCap(unsigned key,bool color,ID3D11Device* device,ID3D11Buffer* vertices,
                     ID3D11Buffer* indices,unsigned count,const float* matrix,float opacity){
    if(!samuraiCapsReady.load(std::memory_order_acquire)||!samuraiGameplayView.load(std::memory_order_acquire)||
       device!=publishedWorldDevice.load(std::memory_order_acquire))return false;
    if(!color||opacity<=0)return true;
    if(key<4||key>=samuraiCapCount||!vertices||!indices||!count||count>maxCapIndices||
       !std::isfinite(opacity)||!std::all_of(matrix,matrix+16,[](float x){return std::isfinite(x);}))return false;
    const auto serial=viewSerial.load(std::memory_order_acquire);
    if(!serial||serial==drawnView.load(std::memory_order_acquire))return false;
    const std::lock_guard guard(snapshotLock);
    if(serial!=samuraiCapSerial.load(std::memory_order_relaxed)){
        for(auto& cap:queuedSamuraiCaps)cap.count=0;
        samuraiCapSerial.store(serial,std::memory_order_release);
    }
    auto& cap=queuedSamuraiCaps[key];
    cap.vertices=vertices;cap.indices=indices;cap.count=count;
    cap.generation=ActorLifetime::generation(key/4);
    std::copy_n(matrix,16,cap.transform.begin());
    cap.transform[15]=std::min(opacity,1.0f);
    return true;
}

static std::vector<Byte> readPack(const std::wstring& path){
    std::vector<Byte> bytes;
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE)return bytes;
    LARGE_INTEGER size{};
    DWORD count=0;
    if(GetFileSizeEx(file,&size)&&size.QuadPart>0&&size.QuadPart<=192*1024){
        bytes.resize(static_cast<size_t>(size.QuadPart));
        if(!ReadFile(file,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)||
           count!=bytes.size())bytes.clear();
    }
    CloseHandle(file);
    return bytes;
}

void initialize(Byte* image,const wchar_t* directory,Terrain terrain,Anchor anchor,Logger logger){
    base=image;terrainQuery=terrain;readAnchor=anchor;logLine=logger;
    const std::wstring root(directory),ini=root+L"\\Obliteration.ini";
    auditEffects=GetPrivateProfileIntW(L"Debug",L"EffectRenderAudit",0,ini.c_str())!=0;
    if(GetPrivateProfileIntW(L"Debug",L"ProfileCapGpu",0,ini.c_str()))return;
    neckAtlas=readPack(root+L"\\ObliterationCombatData\\genin-neck.tex");
    if(GetPrivateProfileIntW(L"Combat",L"Ng2Blood",1,ini.c_str())){
        asset=readPack(root+L"\\ObliterationCombatData\\ng2-blood.sgb");
        if(!asset.empty()){
            requested=load(asset);
            if(!requested){asset.clear();logger("NG2 blood: invalid private texture pack.");}
        }
        if(requested){
            const auto takeoff=readPack(root+L"\\ObliterationCombatData\\samurai-takeoff.sgf");
            if(!takeoff.empty()&&!SamuraiTakeoff::load(takeoff,takeoffPack))
                logger("Ground shock: invalid private source data.");
            const auto distortion=readPack(root+L"\\ObliterationCombatData\\surface-distortion.sgd");
            if(!distortion.empty()){
                distortionAvailable=SamuraiTakeoff::loadDistortion(distortion,distortionTimelines);
                if(!distortionAvailable)logger("Ground shock: invalid distortion timeline.");
            }
            equipmentTextures=readPack(root+L"\\ObliterationCombatData\\wounded-equipment.sgx");
            if(!equipmentTextures.empty()&&!loadEquipmentTextures(equipmentTextures)){
                equipmentTextures.clear();logger("Wounded equipment: invalid private particle textures.");
            }
        }
    }
    const wchar_t* propFile[]{nullptr,L"\\ObliterationCombatData\\genin-grapple-blade.sgp",
                                     L"\\ObliterationCombatData\\genin-grapple-kunai.sgp",
                                     L"\\ObliterationCombatData\\genin-wounded-shuriken.sgp",
                                     L"\\ObliterationCombatData\\wounded-arioch-chainsaw.sgp",
                                     L"\\ObliterationCombatData\\wounded-mech-blade-21.sgp",
                                     L"\\ObliterationCombatData\\wounded-mech-blade-22.sgp",
                                     L"\\ObliterationCombatData\\wounded-mech-blade-23.sgp",
                                     L"\\ObliterationCombatData\\wounded-mech-blade-24.sgp",
                                     L"\\ObliterationCombatData\\wounded-mech-blade-25.sgp",
                                     L"\\ObliterationCombatData\\wounded-mech-blade-26.sgp",
                                     L"\\ObliterationCombatData\\wounded-arioch-chainsaw-optic.sgp"};
    static_assert(std::size(propFile)==PropCount);
    for(const auto kind:drawableProps){
        auto& pack=propAssets[kind];
        pack.bytes=readPack(root+propFile[kind]);
        if(!pack.bytes.empty()&&!loadProp(pack.bytes,kind)){
            pack.bytes.clear();logger("NG2 grapple: invalid private prop pack.");
        }
    }
    if(!requested&&neckAtlas.empty()&&
       std::all_of(propAssets.begin(),propAssets.end(),[](const auto& pack){return pack.bytes.empty();}))return;
    if(!compileShaders()){
        requested=false;propAssets={};images={};
        logger("NG2 effects: shader initialization failed.");return;
    }
    if(requested)logger("NG2 blood: original spray, drip and floor stamp textures loaded.");
    if(requested&&images[0].width==256)logger("NG2 blood: Xbox-resolution spray and drip textures loaded.");
    if(requested&&images[xboxFleckTexture].width)logger("NG2 blood: original Xbox red wound flecks loaded.");
    if(!propAssets[Blade].bytes.empty())logger("NG2 grapple: original genin blade mesh and diffuse textures loaded.");
    if(!propAssets[Kunai].bytes.empty())logger("NG2 grapple: original explosive kunai mesh and diffuse texture loaded.");
    if(shurikenAvailable())logger("NG2 wounded shuriken: original stock mesh and diffuse texture loaded.");
}

bool propLoaded(Prop kind){return kind>NoProp&&kind<PropCount&&!propAssets[kind].bytes.empty();}
bool shurikenAvailable(){return propLoaded(Shuriken);}
bool equipmentRendererReady(){return equipmentReady.load(std::memory_order_acquire);}
ID3D11Device* acquireWorldDevice(){
    const auto device=publishedWorldDevice.load(std::memory_order_acquire);
    if(device)device->AddRef();
    return device;
}

void cut(unsigned slot,uint64_t generation,uintptr_t model,unsigned node,
         const float* cutPosition,const float* matrix,bool repeat,const float* surfaceNormal,bool,bool green){
    if(!requested||!slot||slot>=ActorLifetime::serials.size()||node>=socketParts)return;
    const Vec position=vec(cutPosition),anchor=vec(matrix+12);
    Vec delta=position-anchor;
    if(!finite(position)||!finite(anchor)||dot(delta,delta)>4.0f)return;
    const Vec radial=unit(delta,{0,1,0});
    const Vec axis=surfaceNormal?unit(vec(surfaceNormal),radial):radial;
    const Vec local{dot(delta,vec(matrix)),dot(delta,vec(matrix+4)),dot(delta,vec(matrix+8))};
    const Vec localAxis{dot(axis,vec(matrix)),dot(axis,vec(matrix+4)),dot(axis,vec(matrix+8))};
    // Let a surviving wound show its first jet during the current exchange.
    const unsigned firstPulse=repeat?46u+rng%39u:0;
    // Every verified socket owns its own pulse schedule across crowded
    // fights. A different cut cannot evict an existing living wound.
    auto& emitter=emitters[slot*socketParts+node];
    emitter={slot,node,1,firstPulse,generation,model,local,localAxis,repeat};
    emitter.green=green;
    // Use the same opening burst for every confirmed cut. The receiving
    // actor supplies the color, while weapon style controls the fragment.
    const unsigned fleck=images[xboxFleckTexture].width?xboxFleckTexture:2u;
    for(unsigned i=0;i<14;++i){
        const Vec spread{random01()-0.5f,random01()-0.3f,random01()-0.5f};
        const auto direction=unit(axis*0.32f+spread,axis);
        const bool spray=i<6;
        const float size=0.040f+random01()*0.045f;
        drop(position,direction,2.2f+random01()*3.5f,size,spray?size*2.4f:size*1.15f,
             18u+rng%14u,spray?i&1u:fleck,green);
    }
}

void grappleSpray(const float* origin,const float* direction,unsigned interpolation){
    if(!requested)return;
    const Vec position=vec(origin),axis=unit(vec(direction),{0,1,0});
    if(!finite(position))return;
    const unsigned amount=5+std::min(interpolation,12u)/2;
    for(unsigned i=0;i<amount;++i){
        const Vec spread{random01()-0.5f,random01()*0.56f,random01()-0.5f};
        const auto spray=unit(axis*0.48f+spread,{0,1,0});
        drop(position,spray,2.2f+random01()*2.5f,0.06f+random01()*0.036f,
             0.12f+random01()*0.15f,17u+rng%12u,i&1u);
    }
}

void grappleFlash(const float* origin){
    beginAudit();
    if(!requested||!images[flashTexture].width||!finite(vec(origin)))return;
    current.blasts[nextBlast++%current.blasts.size()]={vec(origin),flashLife,true};
}

void grappleBlast(const float* origin){
    beginAudit();
    const Vec center=vec(origin);
    if(!requested||!images[flameTexture].width||!finite(center))return;
    current.blasts[nextBlast++%current.blasts.size()]={center,blastLife,false,++blastSequence,blastDrawGrace};
    refreshWorldBinding.store(true,std::memory_order_release);
    // Source event 124 emits three or four independent sprays, with
    // spread 0.10..0.75 and a quarter-unit vertical offset.
    const unsigned jets=3+(rng&1u);
    for(unsigned j=0;j<jets;++j){
        const float angle=(j+random01())*6.2831853f/jets;
        const float spread=0.10f+random01()*0.65f;
        const Vec outward{std::cos(angle),0.32f,std::sin(angle)};
        for(unsigned i=0;i<8;++i){
            const Vec jitter{(random01()-0.5f)*spread,random01()*spread,(random01()-0.5f)*spread};
            drop(center+Vec{0,0.25f,0},unit(outward+jitter,{0,1,0}),3.5f+random01()*4.4f,
                 0.10f+random01()*0.07f,0.19f+random01()*0.26f,20u+rng%13u,i&1u);
        }
    }
    if(logLine){
        char line[112];
        std::snprintf(line,sizeof(line),"NG2 blood: grapple flame, smoke and radial spray queued. Blast %llu.",
                      static_cast<unsigned long long>(blastSequence));
        logLine(line);
    }
}

void surfaceShock(Byte* owner,const float* jointPosition,SurfaceShock style){
    const auto index=static_cast<unsigned>(style);
    if(index>=nextShockVariant.size())return;
    const auto first=index*SamuraiTakeoff::variantsPerStyle;
    if(first>=takeoffPack.available)return;
    if(!requested||takeoffCode.empty()||!owner||!jointPosition)return;
    const Vec joint=vec(jointPosition);
    if(!finite(joint))return;
    Vec hit,normal;
    if(!ground(owner,joint+Vec{0,1.5f,0},joint-Vec{0,4.5f,0},hit,normal))return;
    const Vec right=unit(Vec{1,0,0}-normal*normal.x,{1,0,0});
    const Vec forward=cross(right,normal);
    const auto toArray=[](Vec value){return std::array<float,3>{value.x,value.y,value.z};};
    const auto sequence=nextTakeoff++;
    auto& destination=current.takeoffs[sequence%current.takeoffs.size()];
    destination={toArray(right),toArray(normal),toArray(forward),toArray(hit),0,
                 first+nextShockVariant[index]++%SamuraiTakeoff::variantsPerStyle,true};
}

void equipmentSparks(const float* transform,float bladeOffset,bool saw,bool impact){
    if(!requested||!images[flashTexture].width)return;
    const auto axis=vec(transform),up=vec(transform+4),side=vec(transform+8);
    const auto origin=vec(transform+12)+axis*bladeOffset;
    if(!finite(origin)||!finite(axis)||!finite(up)||!finite(side))return;
    const unsigned texture=saw?sawSparkTexture:mechSparkTexture;
    const unsigned streak=images[texture].width?texture:flashTexture;
    for(unsigned i=0;i<(impact?8u:4u);++i){
        const auto velocity=axis*(random01()*2.8f-1.4f)+up*(1.2f+random01()*2.1f)+side*(random01()*4-2);
        current.sparks[nextSpark++%current.sparks.size()]={origin,velocity,5u+rng%5u,streak,saw,false};
    }
    if(impact)current.sparks[nextSpark++%current.sparks.size()]={origin,up,3,
        images[impactSparkTexture].width?impactSparkTexture:flashTexture,saw,true};
}

void update(Byte* player,uint64_t generation,bool gameplayView,const PropScene& props){
    RenderProfile::Scope profile(RenderProfile::EffectsUpdate);
    if(gameplayView&&!attemptedHook.load(std::memory_order_acquire)&&playerGeneration==generation)
        armRenderer();
    if(auditing.load(std::memory_order_acquire)){
        const unsigned age=++auditAge;
        if(age==1||age==4||age==12||age==24||age==36){
            char line[512];std::snprintf(line,sizeof(line),
                "NG2 render audit: age=%u view=%u generation=%u props=%u active=%u serial=%llu drawn=%llu draws=%u owned=%u world=%u foreign=%u other=%p queued=%u flush=%u rendered=%u publish=%u",
                age,gameplayView?1:0,playerGeneration==generation?1:0,props.count,active.load()?1:0,
                static_cast<unsigned long long>(viewSerial.load()),static_cast<unsigned long long>(drawnView.load()),
                auditDraws.load(),auditOwned.load(),auditWorld.load(),auditForeignWorld.load(),reinterpret_cast<void*>(auditForeign.load()),
                auditQueued.load(),auditFlush.load(),auditRendered.load(),auditPublish.load());logLine(line);
        }
        if(age>=90)auditing.store(false,std::memory_order_release);
    }
    PropScene visibleProps;
    if(gameplayView&&playerGeneration==generation&&!propGraphicsUnavailable.load(std::memory_order_acquire)){
        for(unsigned index=0;index<props.count;++index){
            const auto& view=props.objects[index];
            if(propLoaded(view.kind))visibleProps.objects[visibleProps.count++]=view;
        }
    }
    const auto hadProps=propActive.load(std::memory_order_relaxed);
    if(visibleProps.count||hadProps){
        if(visibleProps.count){
            armRenderer();
            if(!hadProps)refreshWorldBinding.store(true,std::memory_order_release);
        }
        {
            std::lock_guard<std::mutex> guard(snapshotLock);
            publishedProps=visibleProps;
        }
        propActive.store(visibleProps.count!=0,std::memory_order_release);
    }
    if(!requested){playerGeneration=generation;return;}
    if(playerGeneration!=generation){
        playerGeneration=generation;current={};emitters={};
        nextDropSweep=0;
        active.store(false,std::memory_order_relaxed);wasActive=false;
        return;
    }
    if(!gameplayView){
        refreshWorldBinding.store(true,std::memory_order_release);
        active.store(false,std::memory_order_release);wasActive=false;return;
    }
    bool visible=false;
    for(auto& e:emitters)if(e.age){
        const unsigned age=e.age++;
        const bool initial=age<=25;
        if(!initial&&!e.repeat){e.age=0;continue;}
        const bool pulse=age==e.nextPulse;
        const bool trail=e.trails&&age==e.nextTrail;
        if(!initial&&!pulse&&!trail)continue;
        float matrix[16]{};
        if(!readAnchor||!readAnchor(e.slot,e.generation,e.model,e.node,matrix)){e.age=0;continue;}
        const auto rotate=[&](Vec local){
            return vec(matrix)*local.x+vec(matrix+4)*local.y+vec(matrix+8)*local.z;
        };
        const Vec position=vec(matrix+12)+rotate(e.local);
        const Vec axis=unit(rotate(e.direction),{0,1,0});
        if(!finite(position)){e.age=0;continue;}
        if(initial){
            if(age%4==0){
                const Vec direction=unit(axis*0.36f+Vec{random01()-0.5f,0.1f,random01()-0.5f},{0,-1,0});
                drop(position,direction,0.55f+random01(),0.075f,0.13f,55,2,e.green);
            }
        }else{
            // A short jet follows the moving socket for three emissions.
            const unsigned amount=pulse?4u+rng%2u:e.trails+1;
            for(unsigned i=0;i<amount;++i){
                const Vec jitter{(random01()-0.5f)*0.48f,random01()*0.25f,(random01()-0.5f)*0.48f};
                const Vec direction=unit(axis+jitter,{0,-1,0});
                drop(position+axis*0.022f,direction,1.25f+random01()*1.15f,0.050f+random01()*0.036f,
                     0.13f+random01()*0.075f,28u+rng%15u,i==0?2u:i&1u,e.green);
            }
            if(trail){--e.trails;e.nextTrail+=3;continue;}
            e.trails=2;
            e.nextTrail=age+3;
            if(images[xboxFleckTexture].width){
                const auto direction=unit(axis+Vec{0,0.18f,0},{0,1,0});
                drop(position+axis*0.045f,direction,1.45f,0.11f,0.13f,22,xboxFleckTexture,e.green);
            }
            e.nextPulse=age+78u+rng%55u;
            if(logLine&&!e.reported){
                e.reported=true;
                char line[116];
                std::snprintf(line,sizeof(line),"NG2 blood: recurring socket spray slot=%u part=%u age=%u.",e.slot,e.node,age);
                logLine(line);
            }
        }
    }
    constexpr float step=1.0f/60.0f;
    constexpr unsigned sweepLimit=28,minSweeps=8;
    // Normal floors can use the same 28-query allowance. When the native
    // collision pass is expensive, keep progress in the round-robin queue
    // while carrying unchecked segments to the next update.
    const auto sweepBudget=RenderProfile::frequency*3/4000;
    LONGLONG sweepDeadline=0;
    bool timeBudgetSpent=false;
    unsigned sweeps=0;
    const auto firstSweep=nextDropSweep;
    bool skippedSweep=false;
    for(unsigned i=0;i<current.drops.size();++i){
        const auto index=(firstSweep+i)%current.drops.size();
        auto& d=current.drops[index];
        if(!d.remaining)continue;
        auto& start=dropSweepStart[index];
        d.velocity.y-=9.8f*step;
        d.position=d.position+d.velocity*step;
        --d.remaining;
        if(d.velocity.y>=0){
            start=d.position;
        }else if(sweeps<sweepLimit&&!timeBudgetSpent){
            if(!sweeps&&sweepBudget)sweepDeadline=RenderProfile::now()+sweepBudget;
            ++sweeps;
            Vec point,normal;
            if(ground(player,start,d.position,point,normal)){
                stamp(point,normal,0.12f+random01()*0.15f,d.green);d.remaining=0;
            }
            start=d.position;
            if(sweeps>=minSweeps&&sweepDeadline)
                timeBudgetSpent=RenderProfile::now()>=sweepDeadline;
        }else if(!skippedSweep){
            // Keep the unchecked segment and start with this drop next time.
            // A dense blast can cross the floor while its sweep is deferred.
            nextDropSweep=static_cast<unsigned>(index);
            skippedSweep=true;
        }
        visible|=d.remaining!=0;
    }
    if(!skippedSweep)nextDropSweep=0;
    for(auto& m:current.marks)if(m.remaining){--m.remaining;visible|=m.remaining!=0;}
    for(size_t index=0;index<current.blasts.size();++index){
        auto& blast=current.blasts[index];
        if(!blast.remaining)continue;
        // A simulation tick can arrive before the view that presents it.
        // Keep the initial flame available across a short missed submission.
        if(blast.firstDrawWait&&submittedBlast[index].load(std::memory_order_acquire)!=blast.sequence)
            --blast.firstDrawWait;
        else{
            blast.firstDrawWait=0;
            --blast.remaining;
            if(!blast.ignition&&blast.remaining==blastLife-flameLife&&logLine&&
               submittedBlast[index].load(std::memory_order_acquire)!=blast.sequence){
                char line[208];
                std::snprintf(line,sizeof(line),"NG2 effects: blast %llu without flame draw. view=%llu qualified=%llu drawn=%llu.",
                              static_cast<unsigned long long>(blast.sequence),
                              static_cast<unsigned long long>(viewSerial.load()),
                              static_cast<unsigned long long>(qualifiedView.load()),
                              static_cast<unsigned long long>(drawnView.load()));
                logLine(line);
            }
        }
        visible|=blast.remaining!=0;
    }
    for(auto& spark:current.sparks)if(spark.remaining){
        spark.velocity.y-=9.8f*step;
        spark.position=spark.position+spark.velocity*step;
        visible|=--spark.remaining!=0;
    }
    for(auto& takeoff:current.takeoffs)if(takeoff.active) {
        takeoff.active=++takeoff.age<SamuraiTakeoff::frameCount;
        visible|=takeoff.active;
    }
    if(visible){
        armRenderer();
        {std::lock_guard<std::mutex> guard(snapshotLock);published=current;}
    }
    if(visible||wasActive)active.store(visible,std::memory_order_release);
    wasActive=visible;
}

void publishView(bool gameplayView){
    if(auditing.load(std::memory_order_relaxed))++auditPublish;
    samuraiGameplayView.store(gameplayView,std::memory_order_release);
    if(!gameplayView)refreshWorldBinding.store(true,std::memory_order_release);
    if(gameplayView&&(graphicsPending.load(std::memory_order_acquire)||
       active.load(std::memory_order_acquire)||propActive.load(std::memory_order_acquire)||
       samuraiCapsReady.load(std::memory_order_acquire))){
        publishWorldCandidate();
        viewSerial.fetch_add(1,std::memory_order_release);
    }
}
}
