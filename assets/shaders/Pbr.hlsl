#include "Common.hlsli"

Texture2D AlbedoTexture : register(t0);
Texture2D NormalTexture : register(t1);
Texture2D OrmTexture : register(t2);
Texture2D EmissiveTexture : register(t3);
Texture2D ShadowMap : register(t4);
SamplerState LinearSampler : register(s0);
SamplerComparisonState ShadowSampler : register(s1);

struct PSInput {
    float4 Position : SV_POSITION;
    float4 ShadowPosition : TEXCOORD0;
    float3 WorldPosition : TEXCOORD1;
    float2 Uv : TEXCOORD2;
    float3 Normal : NORMAL0;
    float4 Tangent : TANGENT0;
    float4 Color : COLOR0;
};

PSInput VSMain(VSInput input) {
    PSInput output;
    float3 normal;
    float4 tangent;
    const float4 worldPosition = GetWorldPosition(input, normal, tangent);
    output.Position = mul(ViewProjection, worldPosition);
    output.ShadowPosition = mul(LightViewProjection, worldPosition);
    output.WorldPosition = worldPosition.xyz;
    output.Uv = input.Uv * UvTransform.xy + UvTransform.zw;
    output.Normal = normal;
    output.Tangent = tangent;
    output.Color = input.Color * input.InstanceColor;
    return output;
}

float DistributionGGX(float nDotH, float roughness) {
    const float alpha = roughness * roughness;
    const float alphaSquared = alpha * alpha;
    const float denominator = nDotH * nDotH * (alphaSquared - 1.0f) + 1.0f;
    return alphaSquared / max(3.14159265f * denominator * denominator, 0.0001f);
}

float GeometrySchlick(float nDotDirection, float roughness) {
    const float k = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    return nDotDirection / max(nDotDirection * (1.0f - k) + k, 0.0001f);
}

float3 FresnelSchlick(float3 f0, float cosine) {
    return f0 + (1.0f - f0) * pow(saturate(1.0f - cosine), 5.0f);
}

float3 EvaluateLight(float3 albedo, float metallic, float roughness, float3 f0,
    float3 normal, float3 viewDirection, float3 lightDirection, float3 radiance) {
    const float nDotL = saturate(dot(normal, lightDirection));
    if (nDotL <= 0.0f) {
        return float3(0.0f, 0.0f, 0.0f);
    }
    const float nDotV = max(saturate(dot(normal, viewDirection)), 0.0001f);
    const float3 halfway = normalize(viewDirection + lightDirection);
    const float nDotH = saturate(dot(normal, halfway));
    const float vDotH = saturate(dot(viewDirection, halfway));

    const float distribution = DistributionGGX(nDotH, roughness);
    const float geometry = GeometrySchlick(nDotV, roughness) * GeometrySchlick(nDotL, roughness);
    const float3 fresnel = FresnelSchlick(f0, vDotH);
    const float3 specular = (distribution * geometry * fresnel) / max(4.0f * nDotV * nDotL, 0.0001f);
    const float3 diffuseWeight = (float3(1.0f, 1.0f, 1.0f) - fresnel) * (1.0f - metallic);
    return (diffuseWeight * albedo / 3.14159265f + specular) * radiance * nDotL;
}

float CalculateShadow(float4 shadowPosition, float3 normal, float3 lightDirection) {
    if (ShadowParams.x < 0.5f || shadowPosition.w <= 0.0f) {
        return 1.0f;
    }
    const float3 projected = shadowPosition.xyz / shadowPosition.w;
    const float2 uv = projected.xy * float2(0.5f, -0.5f) + float2(0.5f, 0.5f);
    if (uv.x <= 0.0f || uv.x >= 1.0f || uv.y <= 0.0f || uv.y >= 1.0f || projected.z > 1.0f) {
        return 1.0f;
    }

    const float bias = max(LightDirectionBias.w * (1.0f - saturate(dot(normal, lightDirection))),
        LightDirectionBias.w * 0.25f);
    const float depth = projected.z - bias;
    const float2 texel = float2(1.0f / ShadowParams.y, 1.0f / ShadowParams.y);
    float result = 0.0f;
    result += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv + float2(-0.75f, -0.75f) * texel, depth);
    result += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv + float2(0.75f, -0.75f) * texel, depth);
    result += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv + float2(-0.75f, 0.75f) * texel, depth);
    result += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv + float2(0.75f, 0.75f) * texel, depth);
    return result * 0.25f;
}

float2 EnvironmentBRDFApprox(float nDotV, float roughness) {
    const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
    const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
    const float4 r = roughness * c0 + c1;
    const float a004 = min(r.x * r.x, exp2(-9.28f * nDotV)) * r.x + r.y;
    return float2(-1.04f, 1.04f) * a004 + r.zw;
}

float4 PSMain(PSInput input) : SV_TARGET {
    const float4 albedoSample = AlbedoTexture.Sample(LinearSampler, input.Uv);
    const float alpha = albedoSample.a * BaseColorFactor.a * input.Color.a;
    if (AlphaParams.y > 0.5f && AlphaParams.y < 1.5f && alpha < AlphaParams.x) {
        discard;
    }

    float3 albedo = albedoSample.rgb * BaseColorFactor.rgb * input.Color.rgb;
    const float3 orm = OrmTexture.Sample(LinearSampler, input.Uv).rgb;
    const float roughness = max(0.045f, saturate(MaterialParams.y * orm.g));
    const float metallic = saturate(MaterialParams.x * orm.b);
    const float occlusion = lerp(1.0f, orm.r, saturate(AlphaParams.z));

    float3 normal = normalize(input.Normal);
    float3 tangent = normalize(input.Tangent.xyz - normal * dot(normal, input.Tangent.xyz));
    const float3 bitangent = cross(normal, tangent) * input.Tangent.w;
    float3 normalMap = NormalTexture.Sample(LinearSampler, input.Uv).xyz * 2.0f - 1.0f;
    normalMap.xy *= MaterialParams.z;
    normalMap = normalize(normalMap);
    normal = normalize(tangent * normalMap.x + bitangent * normalMap.y + normal * normalMap.z);

    const float3 viewDirection = normalize(CameraPositionTime.xyz - input.WorldPosition);
    const float nDotV = max(saturate(dot(normal, viewDirection)), 0.0001f);
    const float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float3 color = float3(0.0f, 0.0f, 0.0f);

    const float3 directionalDirection = normalize(-LightDirectionBias.xyz);
    const float shadow = CalculateShadow(input.ShadowPosition, normal, directionalDirection);
    color += EvaluateLight(albedo, metallic, roughness, f0, normal, viewDirection,
        directionalDirection, LightColorIntensity.rgb * LightColorIntensity.w * shadow);

    [loop]
    for (int index = 0; index < 4; ++index) {
        if (index >= (int)PointInfo.x) {
            break;
        }
        const float3 toLight = PointPositionRange[index].xyz - input.WorldPosition;
        const float distanceToLight = length(toLight);
        const float range = max(PointPositionRange[index].w, 0.001f);
        if (distanceToLight < range) {
            const float3 lightDirection = toLight / max(distanceToLight, 0.0001f);
            const float window = saturate(1.0f - pow(distanceToLight / range, 4.0f));
            const float attenuation = window * window / max(distanceToLight * distanceToLight, 0.05f);
            const float3 radiance = PointColorIntensity[index].rgb * PointColorIntensity[index].w * attenuation;
            color += EvaluateLight(albedo, metallic, roughness, f0, normal, viewDirection,
                lightDirection, radiance);
        }
    }

    const float3 hemisphere = lerp(GroundColorShadowSize.rgb, SkyColorAmbient.rgb,
        saturate(normal.y * 0.5f + 0.5f)) * SkyColorAmbient.w;
    color += albedo * (1.0f - metallic) * hemisphere * occlusion;

    // Cheap hemisphere IBL: no cubemap convolution or extra texture fetches.
    const float3 reflection = reflect(-viewDirection, normal);
    const float3 environment = lerp(GroundColorShadowSize.rgb, SkyColorAmbient.rgb,
        saturate(reflection.y * 0.5f + 0.5f)) * SkyColorAmbient.w;
    const float2 environmentBRDF = EnvironmentBRDFApprox(nDotV, roughness);
    color += environment * (f0 * environmentBRDF.x + environmentBRDF.y) * occlusion;
    color += EmissiveTexture.Sample(LinearSampler, input.Uv).rgb * EmissionFactor.rgb * MaterialParams.w;

    return float4(color, alpha);
}
