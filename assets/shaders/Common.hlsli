#ifndef ASTRA_COMMON_HLSLI
#define ASTRA_COMMON_HLSLI

cbuffer FrameConstants : register(b0) {
    row_major float4x4 ViewProjection;
    row_major float4x4 LightViewProjection;
    float4 CameraPositionTime;       // xyz = camera, w = seconds
    float4 LightDirectionBias;       // xyz = travel direction, w = base bias
    float4 LightColorIntensity;      // rgb = color, w = intensity
    float4 SkyColorAmbient;          // rgb = sky, w = ambient intensity
    float4 GroundColorShadowSize;    // rgb = ground, w = shadow map width
    float4 ShadowParams;             // x = enabled, y = map width
};

cbuffer ObjectConstants : register(b1) {
    float4 ObjectInfo;               // x = skinned, y = bone count, z = instances
    float4 PointPositionRange[4];
    float4 PointColorIntensity[4];
    float4 PointInfo;                // x = active light count
};

cbuffer BoneConstants : register(b2) {
    row_major float4x4 Bones[64];
};

cbuffer MaterialConstants : register(b3) {
    float4 BaseColorFactor;
    float4 MaterialParams;           // metallic, roughness, normal strength, emissive intensity
    float4 EmissionFactor;
    float4 UvTransform;              // scale.xy, offset.zw
    float4 AlphaParams;              // cutoff, mode, occlusion strength, double-sided
};

struct VSInput {
    float3 Position : POSITION;
    float3 Normal : NORMAL0;
    float4 Tangent : TANGENT0;
    float2 Uv : TEXCOORD0;
    float4 Color : COLOR0;
    uint4 Joints : JOINTS0;
    float4 Weights : WEIGHTS0;
    float4 InstanceWorld0 : WORLD0;
    float4 InstanceWorld1 : WORLD1;
    float4 InstanceWorld2 : WORLD2;
    float4 InstanceWorld3 : WORLD3;
    float4 InstanceNormal0 : INORMAL0;
    float4 InstanceNormal1 : INORMAL1;
    float4 InstanceNormal2 : INORMAL2;
    float4 InstanceColor : COLOR1;
};

float4 TransformInstance(float4 value, VSInput input) {
    return float4(
        dot(input.InstanceWorld0, value),
        dot(input.InstanceWorld1, value),
        dot(input.InstanceWorld2, value),
        dot(input.InstanceWorld3, value));
}

float3 TransformInstanceNormal(float3 value, VSInput input) {
    const float4 directionVector = float4(value, 0.0f);
    return float3(
        dot(input.InstanceNormal0, directionVector),
        dot(input.InstanceNormal1, directionVector),
        dot(input.InstanceNormal2, directionVector));
}

float3 TransformBoneNormal(row_major float4x4 bone, float3 value) {
    return float3(
        dot(float3(bone._m00, bone._m01, bone._m02), value),
        dot(float3(bone._m10, bone._m11, bone._m12), value),
        dot(float3(bone._m20, bone._m21, bone._m22), value));
}

void SkinVertex(inout float3 position, inout float3 normal, inout float3 tangent,
    uint4 joints, float4 weights) {
    if (ObjectInfo.x < 0.5f) {
        return;
    }

    const uint boneCount = min((uint)max(ObjectInfo.y, 0.0f), 64u);
    float validWeightSum = 0.0f;
    [loop]
    for (int index = 0; index < 4; ++index) {
        if (weights[index] > 0.0f && joints[index] < boneCount) {
            validWeightSum += weights[index];
        }
    }
    if (validWeightSum <= 0.00001f) {
        return; // Unweighted/invalid vertices retain their bind pose.
    }

    float4 skinnedPosition = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float3 skinnedNormal = float3(0.0f, 0.0f, 0.0f);
    float3 skinnedTangent = float3(0.0f, 0.0f, 0.0f);
    [loop]
    for (int index = 0; index < 4; ++index) {
        const float weight = weights[index];
        const uint joint = joints[index];
        if (weight > 0.0f && joint < boneCount) {
            const float normalizedWeight = weight / validWeightSum;
            const row_major float4x4 bone = Bones[joint];
            skinnedPosition += normalizedWeight * mul(bone, float4(position, 1.0f));
            skinnedNormal += normalizedWeight * TransformBoneNormal(bone, normal);
            skinnedTangent += normalizedWeight * TransformBoneNormal(bone, tangent);
        }
    }
    position = skinnedPosition.xyz;
    normal = normalize(skinnedNormal);
    tangent = normalize(skinnedTangent);
}

float4 GetWorldPosition(VSInput input, out float3 worldNormal, out float4 worldTangent) {
    float3 position = input.Position;
    float3 normal = input.Normal;
    float3 tangent = input.Tangent.xyz;
    SkinVertex(position, normal, tangent, input.Joints, input.Weights);

    const float4 worldPosition = TransformInstance(float4(position, 1.0f), input);
    worldNormal = normalize(TransformInstanceNormal(normal, input));
    worldTangent = float4(normalize(TransformInstance(float4(tangent, 0.0f), input).xyz), input.Tangent.w);
    return worldPosition;
}

#endif
