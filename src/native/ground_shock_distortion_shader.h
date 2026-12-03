#pragma once

namespace GroundShockDistortion {

// Matches the original shimmer_shader_b key 0x10 screen sampling. The
// amplitude is per particle so the same immutable geometry can be instanced.
inline constexpr char pixelShader[]=R"(
Texture2D<float4> particleMask : register(t0);
Texture2D<float4> sceneColor : register(t3);
SamplerState particleSampler : register(s0);
SamplerState sceneSampler : register(s3);
struct Input {
    float4 position : SV_POSITION;
    float4 color : COLOR0;
    float4 uv : TEXCOORD0;
    float4 projectedScreen : TEXCOORD1;
    float4 amplitude : TEXCOORD2;
};
float4 main(Input input) : SV_TARGET {
    float4 wave=particleMask.Sample(particleSampler,input.uv.xy);
    float2 shift=(wave.rg*2.0f-1.0f)*float2(-1.0f,1.0f)*input.amplitude.x;
    float2 screen=input.projectedScreen.xy/input.projectedScreen.w;
    return float4(sceneColor.Sample(sceneSampler,screen+shift).rgb,wave.a*input.color.a);
}
)";
constexpr float sourceAmplitude=0.16875f;


inline constexpr char vertexShader[]=R"(
struct Shape { float4 right,up,forward,origin; };
cbuffer Instances : register(b0) { Shape poses[64]; };
cbuffer NativeCamera : register(b2) { float4 view[4]; };
struct Input { float3 localPosition:POSITION; float4 color:COLOR0; float2 uv:TEXCOORD0; };
struct Output {
    float4 at:SV_POSITION;
    float4 color:COLOR0;
    float4 uv:TEXCOORD0;
    float4 projectedScreen:TEXCOORD1;
    float4 amplitude:TEXCOORD2;
};
Output main(Input i,uint index:SV_InstanceID) {
    Shape p=poses[index];
    float4 w=float4(i.localPosition.x*p.right.xyz+i.localPosition.y*p.up.xyz+
                    i.localPosition.z*p.forward.xyz+p.origin.xyz,1);
    Output o;
    o.at=float4(dot(w,view[0]),dot(w,view[1]),dot(w,view[2]),dot(w,view[3]));
    o.color=float4(i.color.bgr,i.color.a);
    o.uv=float4(i.uv,0,0);
    o.projectedScreen=float4(o.at.xy*float2(0.5,-0.5)+o.at.w*0.5,0,o.at.w);
    o.amplitude=float4(p.origin.w,0,0,0);
    return o;
}
)";

}


