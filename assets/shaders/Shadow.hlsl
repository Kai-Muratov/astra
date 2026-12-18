#include "Common.hlsli"

Texture2D AlbedoTexture : register(t0);
SamplerState LinearSampler : register(s0);

struct ShadowOutput {
    float4 Position : SV_POSITION;
    float2 Uv : TEXCOORD0;
    float Alpha : TEXCOORD1;
};

ShadowOutput VSMain(VSInput input) {
    ShadowOutput output;
    float3 normal;
    float4 tangent;
    const float4 worldPosition = GetWorldPosition(input, normal, tangent);
    output.Position = mul(LightViewProjection, worldPosition);
    output.Uv = input.Uv * UvTransform.xy + UvTransform.zw;
    output.Alpha = input.Color.a * input.InstanceColor.a;
    return output;
}

float4 PSMain(ShadowOutput input) : SV_TARGET {
    const float alpha = AlbedoTexture.Sample(LinearSampler, input.Uv).a * BaseColorFactor.a * input.Alpha;
    if (AlphaParams.y > 0.5f && AlphaParams.y < 1.5f && alpha < AlphaParams.x) {
        discard;
    }
    return float4(1.0f, 1.0f, 1.0f, 1.0f);
}
