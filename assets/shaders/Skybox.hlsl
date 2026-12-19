cbuffer SkyboxConstants : register(b0) {
    row_major float4x4 InverseViewProjection;
    float4 CameraPosition;
    float4 SkyColor;
    float4 GroundColor;
    float4 Params; // rotation radians, intensity, texture enabled, padding
};

Texture2D SkyTexture : register(t0);
SamplerState LinearWrapSampler : register(s0);

struct VertexOutput {
    float4 Position : SV_POSITION;
    float3 Direction : TEXCOORD0;
};

VertexOutput VSMain(uint vertexId : SV_VertexID) {
    // Fullscreen triangle at the far plane. The inverse view-projection
    // reconstructs a world ray, so the panorama follows camera rotation only.
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    float4 clip = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 1.0f, 1.0f);
    float4 world = mul(InverseViewProjection, clip);
    VertexOutput output;
    output.Position = clip;
    output.Direction = world.xyz / world.w - CameraPosition.xyz;
    return output;
}

float4 PSMain(VertexOutput input) : SV_TARGET {
    float3 direction = normalize(input.Direction);
    float sine = sin(Params.x);
    float cosine = cos(Params.x);
    direction.xz = float2(cosine * direction.x - sine * direction.z,
        sine * direction.x + cosine * direction.z);
    float blend = saturate(direction.y * 0.5f + 0.5f);
    float3 procedural = lerp(GroundColor.rgb, SkyColor.rgb, blend);
    float2 uv = float2(atan2(direction.z, direction.x) / 6.28318530718f + 0.5f,
        acos(clamp(direction.y, -1.0f, 1.0f)) / 3.14159265359f);
    float3 panorama = SkyTexture.SampleLevel(LinearWrapSampler, uv, 0.0f).rgb;
    float3 color = lerp(procedural, panorama, Params.z) * Params.y;
    return float4(color, 1.0f);
}
