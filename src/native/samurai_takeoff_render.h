#pragma once
#include "samurai_takeoff_pack.h"
#include "ground_shock_distortion_shader.h"
#include <d3d11_1.h>
#include <wrl/client.h>

namespace SamuraiTakeoff {
using Microsoft::WRL::ComPtr;

struct Surface {
    // Axes align the recorded planar surface effect to a game floor.
    std::array<float,3> right{},up{},forward{},origin{};
    unsigned age=0,variant=0;
    bool active=false;
};
constexpr unsigned simultaneous=4, capacity=simultaneous*instancesPerFrame;

inline constexpr char vertexShader[]=R"(
struct Shape { float4 right,up,forward,origin; };
cbuffer Instances : register(b0) { Shape poses[64]; };
cbuffer NativeCamera : register(b2) { float4 view[4]; };
struct Input { float3 localPosition:POSITION; float4 color:COLOR0; float2 uv:TEXCOORD0; };
struct Output { float4 at:SV_POSITION; float2 uv:TEXCOORD0; float4 color:COLOR0; };
Output vs(Input i,uint index:SV_InstanceID) {
    Shape p=poses[index];
    float4 w=float4(i.localPosition.x*p.right.xyz+i.localPosition.y*p.up.xyz+
                    i.localPosition.z*p.forward.xyz+p.origin.xyz,1);
    Output o;
    o.at=float4(dot(w,view[0]),dot(w,view[1]),dot(w,view[2]),dot(w,view[3]));
    o.uv=i.uv;
    o.color=float4(i.color.bgr,i.color.a*p.origin.w);
    return o;
}
)";

struct GpuMesh {
    ComPtr<ID3D11Buffer> vertices,indices;
    ComPtr<ID3D11ShaderResourceView> texture;
    UINT indexCount=0;
};
struct alignas(16) GpuPose { float axes[4][4]{}; };


struct Snapshot {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> color;
    D3D11_TEXTURE2D_DESC expected{};
    D3D11_TEXTURE2D_DESC recoveryTarget{};
    bool attempted=false;
    bool recoveryPending=false;
    unsigned skippedViews=0;

    void createShaders(ID3D11Device* d,const std::vector<Byte>& vertex,const std::vector<Byte>& pixel) {
        if(vertex.empty()||pixel.empty()||
           FAILED(d->CreateVertexShader(vertex.data(),vertex.size(),nullptr,&vs))||
           FAILED(d->CreatePixelShader(pixel.data(),pixel.size(),nullptr,&ps)))return;
        D3D11_SAMPLER_DESC sd{};
        sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD=D3D11_FLOAT32_MAX;
        if(FAILED(d->CreateSamplerState(&sd,&sampler)))return;
    }
    bool wantsWarmup() const {return vs&&ps&&sampler&&(!attempted||recoveryPending)&&skippedViews<8;}
    static bool getTarget(ID3D11RenderTargetView* view,ComPtr<ID3D11Texture2D>& target,
                          D3D11_TEXTURE2D_DESC& desc) {
        if(!view)return false;
        D3D11_RENDER_TARGET_VIEW_DESC binding{};
        view->GetDesc(&binding);
        if(binding.ViewDimension!=D3D11_RTV_DIMENSION_TEXTURE2D||binding.Texture2D.MipSlice)return false;
        ComPtr<ID3D11Resource> resource;
        view->GetResource(&resource);
        if(!resource||FAILED(resource.As(&target)))return false;
        target->GetDesc(&desc);
        return desc.MipLevels==1&&desc.ArraySize==1&&desc.SampleDesc.Count==1&&
            !desc.SampleDesc.Quality&&!desc.MiscFlags&&desc.Format==binding.Format&&
            (desc.Format==DXGI_FORMAT_R8G8B8A8_UNORM||desc.Format==DXGI_FORMAT_R16G16B16A16_FLOAT||
             desc.Format==DXGI_FORMAT_R11G11B10_FLOAT||desc.Format==DXGI_FORMAT_B8G8R8A8_UNORM);
    }
    static bool matchingViewport(const D3D11_TEXTURE2D_DESC& target,const D3D11_VIEWPORT& view) {
        return view.TopLeftX==0&&view.TopLeftY==0&&view.Width==static_cast<float>(target.Width)&&
               view.Height==static_cast<float>(target.Height);
    }
    static bool sameLayout(const D3D11_TEXTURE2D_DESC& a,const D3D11_TEXTURE2D_DESC& b) {
        return a.Width==b.Width&&a.Height==b.Height&&a.Format==b.Format;
    }
    static bool supportedSize(const D3D11_TEXTURE2D_DESC& d) {
        return d.Width&&d.Height&&d.Width<=2560&&d.Height<=1440;
    }

    void warm(ID3D11Device* device,ID3D11RenderTargetView* view,const D3D11_VIEWPORT& viewport) {
        if(!wantsWarmup())return;
        ComPtr<ID3D11Texture2D> source;
        D3D11_TEXTURE2D_DESC d{};
        // Allocate off the active effect path. Keep the previous copy if
        // the replacement cannot be created or this is a different view.
        if(!getTarget(view,source,d)||!matchingViewport(d,viewport)||!supportedSize(d)||
           (recoveryPending&&!sameLayout(d,recoveryTarget))){
            ++skippedViews;
            return;
        }
        attempted=true;
        recoveryPending=false;
        const auto layout=d;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE;d.MiscFlags=0;
        d.Usage=D3D11_USAGE_DEFAULT;d.CPUAccessFlags=0;
        ComPtr<ID3D11Texture2D> nextTexture;
        ComPtr<ID3D11ShaderResourceView> nextColor;
        if(FAILED(device->CreateTexture2D(&d,nullptr,&nextTexture))||
           FAILED(device->CreateShaderResourceView(nextTexture.Get(),nullptr,&nextColor)))return;
        expected=layout;
        texture=std::move(nextTexture);
        color=std::move(nextColor);
    }

    bool copy(ID3D11DeviceContext* context,ID3D11RenderTargetView* view,ID3D11DepthStencilView* depth,
              const D3D11_VIEWPORT& viewport) {
        if(!color||!depth)return false;
        ComPtr<ID3D11Texture2D> source;
        D3D11_TEXTURE2D_DESC d{};
        if(!getTarget(view,source,d)||!matchingViewport(d,viewport)||!supportedSize(d))return false;
        if(!sameLayout(d,expected)){
            if(!sameLayout(d,recoveryTarget)){
                recoveryTarget=d;
                skippedViews=0;
                recoveryPending=true;
            }
            return false;
        }

        context->CopyResource(texture.Get(),source.Get());

        return true;
    }
};

struct Renderer {
    std::array<GpuMesh,meshCount> meshes{};
    ComPtr<ID3D11VertexShader> shader;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11SamplerState> sampler;
    bool ready=false;

    bool create(ID3D11Device* device,const Pack& pack,const std::vector<Byte>& code) {
        D3D11_INPUT_ELEMENT_DESC elements[]{
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R16G16_FLOAT,0,16,D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        if(code.empty()||FAILED(device->CreateVertexShader(code.data(),code.size(),nullptr,&shader))||
           FAILED(device->CreateInputLayout(elements,3,code.data(),code.size(),&layout)))return false;
        const auto immutable=[&](const void* data,UINT size,UINT flags,ID3D11Buffer** out){
            const D3D11_BUFFER_DESC desc{size,D3D11_USAGE_IMMUTABLE,flags,0,0,0};
            const D3D11_SUBRESOURCE_DATA initial{data,0,0};
            return SUCCEEDED(device->CreateBuffer(&desc,&initial,out));
        };
        for(unsigned id=0;id<meshCount;++id) {
            const auto& src=pack.meshes[id];
            auto& mesh=meshes[id];
            mesh.indexCount=static_cast<UINT>(src.indices.size());
            if(!mesh.indexCount||
               !immutable(src.vertices.data(),static_cast<UINT>(src.vertices.size()*sizeof(LocalVertex)),
                          D3D11_BIND_VERTEX_BUFFER,&mesh.vertices)||
               !immutable(src.indices.data(),mesh.indexCount*sizeof(uint16_t),D3D11_BIND_INDEX_BUFFER,&mesh.indices))
                return false;
            const D3D11_TEXTURE2D_DESC desc{src.width,src.height,1,1,DXGI_FORMAT_BC1_UNORM,{1,0},
                D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
            const D3D11_SUBRESOURCE_DATA initial{src.texture.data(),src.width*2,0};
            ComPtr<ID3D11Texture2D> texture;
            if(FAILED(device->CreateTexture2D(&desc,&initial,&texture))||
               FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,&mesh.texture)))return false;
        }
        D3D11_SAMPLER_DESC samp{};
        samp.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        samp.AddressU=D3D11_TEXTURE_ADDRESS_WRAP;
        samp.AddressV=samp.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        samp.MaxLOD=D3D11_FLOAT32_MAX;
        const D3D11_BUFFER_DESC poses{sizeof(GpuPose)*capacity,D3D11_USAGE_DYNAMIC,
            D3D11_BIND_CONSTANT_BUFFER,D3D11_CPU_ACCESS_WRITE,0,0};
        ready=SUCCEEDED(device->CreateSamplerState(&samp,&sampler))&&
              SUCCEEDED(device->CreateBuffer(&poses,nullptr,&constants));
        return ready;
    }

    bool draw(ID3D11DeviceContext* context,const Timelines& timelines,unsigned available,
              const std::array<Surface,simultaneous>& effects,ID3D11VertexShader* replacement=nullptr,
              float scale=1.f) const {
        if(!ready)return false;
        std::array<std::array<GpuPose,capacity>,meshCount> batches{};
        std::array<UINT,meshCount> counts{};
        for(const auto& effect:effects)if(effect.active&&effect.age<frameCount&&effect.variant<available) {
            for(const auto& instance:timelines[effect.variant][effect.age]) {
                auto& next=batches[instance.mesh][counts[instance.mesh]++];
                for(unsigned row=0;row<4;++row)for(unsigned axis=0;axis<3;++axis) {
                    const auto* m=instance.matrix+row*3;
                    next.axes[row][axis]=m[0]*effect.right[axis]+m[1]*effect.up[axis]+m[2]*effect.forward[axis];
                    if(row==3)next.axes[row][axis]+=effect.origin[axis];
                }
                next.axes[3][3]=instance.opacity*scale;
            }
        }
        if(!counts[0]&&!counts[1])return false;
        // The enclosing effects pass restores the common shader, raster,
        // sampler, and vertex state. This path additionally touches the index
        // buffer and b0, including a subrange on the D3D11.1 worker.
        ComPtr<ID3D11Buffer> indexBefore,constantsBefore;
        DXGI_FORMAT indexFormat{};
        UINT indexOffset=0,first=0,count=0;
        context->IAGetIndexBuffer(&indexBefore,&indexFormat,&indexOffset);
        ComPtr<ID3D11DeviceContext1> ranged;
        context->QueryInterface(IID_PPV_ARGS(&ranged));
        if(ranged)ranged->VSGetConstantBuffers1(0,1,&constantsBefore,&first,&count);
        else context->VSGetConstantBuffers(0,1,&constantsBefore);
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        context->VSSetShader(replacement?replacement:shader.Get(),nullptr,0);
        context->VSSetConstantBuffers(0,1,constants.GetAddressOf());
        context->PSSetSamplers(0,1,sampler.GetAddressOf());
        bool drawn=false;
        for(unsigned id=0;id<meshCount;++id)if(counts[id]) {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if(FAILED(context->Map(constants.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped)))continue;
            std::memcpy(mapped.pData,batches[id].data(),sizeof(GpuPose)*counts[id]);
            context->Unmap(constants.Get(),0);
            const auto& mesh=meshes[id];
            const UINT stride=sizeof(LocalVertex),offset=0;
            context->IASetVertexBuffers(0,1,mesh.vertices.GetAddressOf(),&stride,&offset);
            context->IASetIndexBuffer(mesh.indices.Get(),DXGI_FORMAT_R16_UINT,0);
            context->PSSetShaderResources(0,1,mesh.texture.GetAddressOf());
            context->DrawIndexedInstanced(mesh.indexCount,counts[id],0,0,0);
            drawn=true;
        }
        context->IASetIndexBuffer(indexBefore.Get(),indexFormat,indexOffset);
        if(ranged)ranged->VSSetConstantBuffers1(0,1,constantsBefore.GetAddressOf(),&first,&count);
        else context->VSSetConstantBuffers(0,1,constantsBefore.GetAddressOf());
        return drawn;
    }
};
}

