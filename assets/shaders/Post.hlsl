cbuffer PostConstants : register(b0) {
    float4 BloomParams;   // threshold, strength, 1/width, 1/height
    float4 GradeParams;   // exposure, saturation, contrast, time
};

Texture2D SceneTexture : register(t0);
Texture2D BloomTexture : register(t1);
SamplerState LinearClamp : register(s0);

struct PostOutput {
    float4 Position : SV_POSITION;
    float2 Uv : TEXCOORD0;
};

PostOutput VSMain(uint vertexId : SV_VertexID) {
    PostOutput output;
    const float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    output.Position = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
    output.Uv = uv;
    return output;
}

float3 BrightPass(float3 color) {
    const float brightness = max(color.r, max(color.g, color.b));
    return color * smoothstep(BloomParams.x, BloomParams.x + 0.5f, brightness);
}

float4 BloomPS(PostOutput input) : SV_TARGET {
    const float2 texel = BloomParams.zw;
    float3 color = BrightPass(SceneTexture.Sample(LinearClamp, input.Uv).rgb) * 0.20f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(1.0f, 0.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(-1.0f, 0.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(0.0f, 1.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(0.0f, -1.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(1.0f, 1.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(-1.0f, 1.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(1.0f, -1.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(-1.0f, -1.0f) * texel).rgb) * 0.075f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(2.0f, 0.0f) * texel).rgb) * 0.05f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(-2.0f, 0.0f) * texel).rgb) * 0.05f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(0.0f, 2.0f) * texel).rgb) * 0.05f;
    color += BrightPass(SceneTexture.Sample(LinearClamp, input.Uv + float2(0.0f, -2.0f) * texel).rgb) * 0.05f;
    return float4(color, 1.0f);
}

float3 ACESFilmic(float3 color) {
    return saturate((color * (2.51f * color + 0.03f)) /
        (color * (2.43f * color + 0.59f) + 0.14f));
}

float4 PresentPS(PostOutput input) : SV_TARGET {
    return SceneTexture.Sample(LinearClamp, input.Uv);
}

float4 CompositePS(PostOutput input) : SV_TARGET {
    float3 color = SceneTexture.Sample(LinearClamp, input.Uv).rgb;
    color += BloomTexture.Sample(LinearClamp, input.Uv).rgb * BloomParams.y;
    color = ACESFilmic(color * GradeParams.x);

    const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    color = lerp(float3(luminance, luminance, luminance), color, GradeParams.y);
    color = saturate((color - 0.5f) * GradeParams.z + 0.5f);
    color = pow(color, 1.0f / 2.2f);
    return float4(color, 1.0f);
}
