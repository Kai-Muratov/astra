#include "graphics/Renderer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include "core/FileSystem.h"
#include "core/Log.h"
#include "graphics/ResourceManager.h"
#include "scene/Frustum.h"
#include "scene/Material.h"
#include "scene/Skinning.h"

namespace astra {
namespace {

struct FrameConstants {
    Mat4 ViewProjection;
    Mat4 LightViewProjection;
    Vec4 CameraPositionTime;
    Vec4 LightDirectionBias;
    Vec4 LightColorIntensity;
    Vec4 SkyColorAmbient;
    Vec4 GroundColorShadowSize;
    Vec4 ShadowParams;
};

struct ObjectConstants {
    Vec4 ObjectInfo;
    Vec4 PointPositionRange[4];
    Vec4 PointColorIntensity[4];
    Vec4 PointInfo;
};

struct BoneConstants {
    Mat4 Bones[kMaxSkinJoints];
};

struct PostConstants {
    Vec4 BloomParams;
    Vec4 GradeParams;
};

struct SkyboxConstants {
    Mat4 InverseViewProjection;
    Vec4 CameraPosition;
    Vec4 SkyColor;
    Vec4 GroundColor;
    Vec4 Params;
};

static_assert(sizeof(FrameConstants) == 224, "Frame constant layout mismatch");
static_assert(sizeof(ObjectConstants) == 160, "Object constant layout mismatch");
static_assert(sizeof(BoneConstants) == 4096, "Bone constant layout mismatch");
static_assert(sizeof(Material::Constants) == 80, "Material constant layout mismatch");
static_assert(sizeof(PostConstants) == 32, "Post constant layout mismatch");
static_assert(sizeof(SkyboxConstants) == 128, "Skybox constant layout mismatch");

template <typename T>
void CreateConstantBuffer(ID3D11Device* device, ComPtr<ID3D11Buffer>& buffer) {
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = static_cast<UINT>((sizeof(T) + 15u) & ~15u);
    description.Usage = D3D11_USAGE_DYNAMIC;
    description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ThrowIfFailed(device->CreateBuffer(&description, nullptr, buffer.Put()), "CreateConstantBuffer");
}

template <typename T>
void UpdateConstantBuffer(ID3D11DeviceContext* context, ID3D11Buffer* buffer, const T& constants) {
    D3D11_MAPPED_SUBRESOURCE mapped{};
    ThrowIfFailed(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "Map constant buffer");
    std::memcpy(mapped.pData, &constants, sizeof(T));
    context->Unmap(buffer, 0);
}

struct LightKey {
    std::array<int, 4> Indices{{-1, -1, -1, -1}};
    std::uint32_t Count = 0;

    bool operator==(const LightKey& other) const {
        return Count == other.Count && Indices == other.Indices;
    }
    bool operator!=(const LightKey& other) const { return !(*this == other); }
    bool operator<(const LightKey& other) const {
        if (Count != other.Count) return Count < other.Count;
        return std::lexicographical_compare(Indices.begin(), Indices.end(),
            other.Indices.begin(), other.Indices.end());
    }
};

struct RenderItem {
    const SceneObject* Object = nullptr;
    const Mesh* MeshResource = nullptr;
    const Material* MaterialResource = nullptr;
    std::uint32_t PrimitiveIndex = 0;
    int SkinIndex = -1;
    Mat4 World;
    Mat4 NormalWorld;
    Vec3 BoundsCenter{};
    float BoundsRadius = 0.0f;
    float Depth = 0.0f;
    LightKey Lights;
};

struct DrawBatch {
    std::size_t FirstItem = 0;
    std::size_t ItemCount = 1;
    std::uint32_t InstanceOffset = 0;
    std::uint32_t InstanceCount = 1;
};

bool SameStaticBatch(const RenderItem& a, const RenderItem& b, bool shadowPass) {
    return a.SkinIndex < 0 && b.SkinIndex < 0 &&
        a.MeshResource == b.MeshResource &&
        a.PrimitiveIndex == b.PrimitiveIndex &&
        a.MaterialResource == b.MaterialResource &&
        (shadowPass || a.Lights == b.Lights);
}

bool ItemLess(const RenderItem& a, const RenderItem& b, bool shadowPass) {
    if (a.MaterialResource != b.MaterialResource) {
        return std::less<const Material*>{}(a.MaterialResource, b.MaterialResource);
    }
    if (a.MeshResource != b.MeshResource) {
        return std::less<const Mesh*>{}(a.MeshResource, b.MeshResource);
    }
    if (a.PrimitiveIndex != b.PrimitiveIndex) return a.PrimitiveIndex < b.PrimitiveIndex;
    if (a.SkinIndex != b.SkinIndex) return a.SkinIndex < b.SkinIndex;
    if (!shadowPass && a.Lights != b.Lights) return a.Lights < b.Lights;
    if (a.Object != b.Object) return std::less<const SceneObject*>{}(a.Object, b.Object);
    return a.Depth < b.Depth;
}

} // namespace

struct Renderer::Impl {
    void Initialize(Graphics& graphics, ResourceManager& resources, std::uint32_t shadowMapSize);
    void Resize(std::uint32_t width, std::uint32_t height);
    RenderStats Render(Scene& scene, const Camera& camera, float alpha, float timeSeconds);

    void CreateStates();
    void CreateShadowTarget();
    void CreateColorTarget(std::uint32_t width, std::uint32_t height,
        ComPtr<ID3D11Texture2D>& texture, ComPtr<ID3D11RenderTargetView>& rtv,
        ComPtr<ID3D11ShaderResourceView>& srv);
    void CreateDepthTarget(std::uint32_t width, std::uint32_t height);
    void CreateOutputTarget(std::uint32_t width, std::uint32_t height);
    Mat4 ComputeLightViewProjection(const Scene& scene) const;
    std::vector<RenderItem> BuildItems(const Scene& scene, const Camera& camera, float alpha) const;
    LightKey SelectLights(const Scene& scene, const Vec3& center, float radius) const;
    std::vector<DrawBatch> BuildBatches(const std::vector<RenderItem>& items,
        bool allowInstancing, bool shadowPass);
    void UploadInstances();
    void DrawBatches(const std::vector<RenderItem>& items, const std::vector<DrawBatch>& batches,
        const Scene& scene, bool shadowPass);
    void UpdateObjectConstants(const RenderItem& item, std::uint32_t instanceCount,
        const Scene& scene, bool shadowPass);
    void UpdateMaterialConstants(const Material& material);
    void BindMaterialTextures(const Material& material, bool shadowPass, bool shadowsEnabled);
    void DrawSkybox(const Scene& scene, const Camera& camera);
    void ClearShaderResources();
    void SetViewport(std::uint32_t width, std::uint32_t height);
    void PresentToBackBuffer();

    Graphics* m_graphics = nullptr;
    ResourceManager* m_resources = nullptr;
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
    std::uint32_t m_shadowSize = 1024;
    float m_alpha = 0.0f;
    std::uint64_t m_targetBytes = 0;
    RenderStats m_stats;

    ComPtr<ID3D11Texture2D> m_sceneColor;
    ComPtr<ID3D11RenderTargetView> m_sceneRTV;
    ComPtr<ID3D11ShaderResourceView> m_sceneSRV;
    ComPtr<ID3D11Texture2D> m_sceneDepth;
    ComPtr<ID3D11DepthStencilView> m_sceneDSV;
    ComPtr<ID3D11Texture2D> m_bloomColor;
    ComPtr<ID3D11RenderTargetView> m_bloomRTV;
    ComPtr<ID3D11ShaderResourceView> m_bloomSRV;
    ComPtr<ID3D11Texture2D> m_outputColor;
    ComPtr<ID3D11RenderTargetView> m_outputRTV;
    ComPtr<ID3D11ShaderResourceView> m_outputSRV;
    ComPtr<ID3D11Texture2D> m_shadowTexture;
    ComPtr<ID3D11DepthStencilView> m_shadowDSV;
    ComPtr<ID3D11ShaderResourceView> m_shadowSRV;

    std::shared_ptr<Shader> m_pbrVS;
    std::shared_ptr<Shader> m_pbrPS;
    std::shared_ptr<Shader> m_shadowVS;
    std::shared_ptr<Shader> m_shadowPS;
    std::shared_ptr<Shader> m_postVS;
    std::shared_ptr<Shader> m_bloomPS;
    std::shared_ptr<Shader> m_compositePS;
    std::shared_ptr<Shader> m_presentPS;
    std::shared_ptr<Shader> m_skyboxVS;
    std::shared_ptr<Shader> m_skyboxPS;

    std::shared_ptr<Texture> m_defaultAlbedo;
    std::shared_ptr<Texture> m_defaultNormal;
    std::shared_ptr<Texture> m_defaultORM;
    std::shared_ptr<Texture> m_defaultEmissive;
    std::shared_ptr<Material> m_defaultMaterial;

    ComPtr<ID3D11Buffer> m_frameCB;
    ComPtr<ID3D11Buffer> m_objectCB;
    ComPtr<ID3D11Buffer> m_boneCB;
    ComPtr<ID3D11Buffer> m_materialCB;
    ComPtr<ID3D11Buffer> m_postCB;
    ComPtr<ID3D11Buffer> m_skyboxCB;
    ComPtr<ID3D11Buffer> m_instanceBuffer;
    std::vector<InstanceData> m_instances;
    std::size_t m_instanceCapacity = 0;

    ComPtr<ID3D11RasterizerState> m_rasterBack;
    ComPtr<ID3D11RasterizerState> m_rasterNone;
    ComPtr<ID3D11RasterizerState> m_shadowBack;
    ComPtr<ID3D11RasterizerState> m_shadowNone;
    ComPtr<ID3D11DepthStencilState> m_depthWrite;
    ComPtr<ID3D11DepthStencilState> m_depthRead;
    ComPtr<ID3D11DepthStencilState> m_depthDisabled;
    ComPtr<ID3D11BlendState> m_blendOpaque;
    ComPtr<ID3D11BlendState> m_blendAlpha;
    ComPtr<ID3D11SamplerState> m_linearWrap;
    ComPtr<ID3D11SamplerState> m_linearClamp;
    ComPtr<ID3D11SamplerState> m_shadowSampler;
};

void Renderer::Impl::Initialize(Graphics& graphics, ResourceManager& resources, std::uint32_t shadowMapSize) {
    m_graphics = &graphics;
    m_resources = &resources;
    m_shadowSize = std::max(512u, std::min(shadowMapSize, 2048u));

    const std::vector<D3D11_INPUT_ELEMENT_DESC> layout = Vertex::InputLayout();
    const std::filesystem::path shaderDirectory = "assets/shaders";
    m_pbrVS = resources.LoadShader(LocateAsset(shaderDirectory / "Pbr.hlsl"), "VSMain", ShaderStage::Vertex, layout);
    m_pbrPS = resources.LoadShader(LocateAsset(shaderDirectory / "Pbr.hlsl"), "PSMain", ShaderStage::Pixel);
    m_shadowVS = resources.LoadShader(LocateAsset(shaderDirectory / "Shadow.hlsl"), "VSMain", ShaderStage::Vertex, layout);
    m_shadowPS = resources.LoadShader(LocateAsset(shaderDirectory / "Shadow.hlsl"), "PSMain", ShaderStage::Pixel);
    m_postVS = resources.LoadShader(LocateAsset(shaderDirectory / "Post.hlsl"), "VSMain", ShaderStage::Vertex);
    m_bloomPS = resources.LoadShader(LocateAsset(shaderDirectory / "Post.hlsl"), "BloomPS", ShaderStage::Pixel);
    m_compositePS = resources.LoadShader(LocateAsset(shaderDirectory / "Post.hlsl"), "CompositePS", ShaderStage::Pixel);
    m_presentPS = resources.LoadShader(LocateAsset(shaderDirectory / "Post.hlsl"), "PresentPS", ShaderStage::Pixel);
    m_skyboxVS = resources.LoadShader(LocateAsset(shaderDirectory / "Skybox.hlsl"), "VSMain", ShaderStage::Vertex);
    m_skyboxPS = resources.LoadShader(LocateAsset(shaderDirectory / "Skybox.hlsl"), "PSMain", ShaderStage::Pixel);

    m_defaultAlbedo = resources.DefaultAlbedo();
    m_defaultNormal = resources.DefaultNormal();
    m_defaultORM = resources.DefaultORM();
    m_defaultEmissive = resources.DefaultEmissive();
    m_defaultMaterial = std::make_shared<Material>();
    m_defaultMaterial->Name = "Renderer default";
    m_defaultMaterial->Roughness = 0.8f;

    ID3D11Device* device = graphics.Device();
    CreateConstantBuffer<FrameConstants>(device, m_frameCB);
    CreateConstantBuffer<ObjectConstants>(device, m_objectCB);
    CreateConstantBuffer<BoneConstants>(device, m_boneCB);
    CreateConstantBuffer<Material::Constants>(device, m_materialCB);
    CreateConstantBuffer<PostConstants>(device, m_postCB);
    CreateConstantBuffer<SkyboxConstants>(device, m_skyboxCB);
    CreateStates();
    CreateShadowTarget();
    Resize(graphics.Width(), graphics.Height());
    Log::Info("Renderer initialized: shadow " + std::to_string(m_shadowSize) + "x" +
        std::to_string(m_shadowSize) + ", quarter-resolution bloom");
}

void Renderer::Impl::CreateColorTarget(std::uint32_t width, std::uint32_t height,
    ComPtr<ID3D11Texture2D>& texture, ComPtr<ID3D11RenderTargetView>& rtv,
    ComPtr<ID3D11ShaderResourceView>& srv) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width;
    description.Height = height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ThrowIfFailed(m_graphics->Device()->CreateTexture2D(&description, nullptr, texture.Put()),
        "Create HDR color target");
    ThrowIfFailed(m_graphics->Device()->CreateRenderTargetView(texture.Get(), nullptr, rtv.Put()),
        "Create HDR render target view");
    ThrowIfFailed(m_graphics->Device()->CreateShaderResourceView(texture.Get(), nullptr, srv.Put()),
        "Create HDR shader resource view");
}

void Renderer::Impl::CreateDepthTarget(std::uint32_t width, std::uint32_t height) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width;
    description.Height = height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ThrowIfFailed(m_graphics->Device()->CreateTexture2D(&description, nullptr, m_sceneDepth.Put()),
        "Create scene depth target");
    ThrowIfFailed(m_graphics->Device()->CreateDepthStencilView(m_sceneDepth.Get(), nullptr, m_sceneDSV.Put()),
        "Create scene depth view");
}

void Renderer::Impl::CreateOutputTarget(std::uint32_t width, std::uint32_t height) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = width;
    description.Height = height;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ThrowIfFailed(m_graphics->Device()->CreateTexture2D(&description, nullptr, m_outputColor.Put()),
        "Create editor output target");
    ThrowIfFailed(m_graphics->Device()->CreateRenderTargetView(m_outputColor.Get(), nullptr, m_outputRTV.Put()),
        "Create editor output render target view");
    ThrowIfFailed(m_graphics->Device()->CreateShaderResourceView(m_outputColor.Get(), nullptr, m_outputSRV.Put()),
        "Create editor output shader resource view");
}

void Renderer::Impl::CreateShadowTarget() {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = m_shadowSize;
    description.Height = m_shadowSize;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R32_TYPELESS;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ThrowIfFailed(m_graphics->Device()->CreateTexture2D(&description, nullptr, m_shadowTexture.Put()),
        "Create shadow map");

    D3D11_DEPTH_STENCIL_VIEW_DESC depthView{};
    depthView.Format = DXGI_FORMAT_D32_FLOAT;
    depthView.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    depthView.Texture2D.MipSlice = 0;
    ThrowIfFailed(m_graphics->Device()->CreateDepthStencilView(m_shadowTexture.Get(), &depthView, m_shadowDSV.Put()),
        "Create shadow depth view");

    D3D11_SHADER_RESOURCE_VIEW_DESC shaderView{};
    shaderView.Format = DXGI_FORMAT_R32_FLOAT;
    shaderView.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    shaderView.Texture2D.MostDetailedMip = 0;
    shaderView.Texture2D.MipLevels = 1;
    ThrowIfFailed(m_graphics->Device()->CreateShaderResourceView(m_shadowTexture.Get(), &shaderView, m_shadowSRV.Put()),
        "Create shadow shader view");
}

void Renderer::Impl::Resize(std::uint32_t width, std::uint32_t height) {
    if (m_graphics) {
        ClearShaderResources();
        m_graphics->Context()->OMSetRenderTargets(0, nullptr, nullptr);
    }
    m_width = width;
    m_height = height;
    m_sceneColor.Reset(); m_sceneRTV.Reset(); m_sceneSRV.Reset();
    m_sceneDepth.Reset(); m_sceneDSV.Reset();
    m_bloomColor.Reset(); m_bloomRTV.Reset(); m_bloomSRV.Reset();
    m_outputColor.Reset(); m_outputRTV.Reset(); m_outputSRV.Reset();
    m_targetBytes = 0;
    if (!m_graphics || width == 0 || height == 0) {
        return;
    }

    CreateColorTarget(width, height, m_sceneColor, m_sceneRTV, m_sceneSRV);
    CreateDepthTarget(width, height);
    const std::uint32_t bloomWidth = std::max(1u, width / 4);
    const std::uint32_t bloomHeight = std::max(1u, height / 4);
    CreateColorTarget(bloomWidth, bloomHeight, m_bloomColor, m_bloomRTV, m_bloomSRV);
    CreateOutputTarget(width, height);

    m_targetBytes = static_cast<std::uint64_t>(width) * height * 8 + // HDR color
        static_cast<std::uint64_t>(width) * height * 4 +            // D24S8
        static_cast<std::uint64_t>(width) * height * 4 +            // LDR editor output
        static_cast<std::uint64_t>(bloomWidth) * bloomHeight * 8;
    if (m_shadowTexture) {
        m_targetBytes += static_cast<std::uint64_t>(m_shadowSize) * m_shadowSize * 4;
    }
}

void Renderer::Impl::CreateStates() {
    ID3D11Device* device = m_graphics->Device();
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_BACK;
    raster.FrontCounterClockwise = TRUE;
    raster.DepthClipEnable = TRUE;
    ThrowIfFailed(device->CreateRasterizerState(&raster, m_rasterBack.Put()), "Create rasterizer");
    raster.CullMode = D3D11_CULL_NONE;
    ThrowIfFailed(device->CreateRasterizerState(&raster, m_rasterNone.Put()), "Create two-sided rasterizer");
    raster.CullMode = D3D11_CULL_BACK;
    raster.DepthBias = 1000;
    raster.SlopeScaledDepthBias = 1.5f;
    ThrowIfFailed(device->CreateRasterizerState(&raster, m_shadowBack.Put()), "Create shadow rasterizer");
    raster.CullMode = D3D11_CULL_NONE;
    ThrowIfFailed(device->CreateRasterizerState(&raster, m_shadowNone.Put()), "Create two-sided shadow rasterizer");

    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    ThrowIfFailed(device->CreateDepthStencilState(&depth, m_depthWrite.Put()), "Create depth-write state");
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ThrowIfFailed(device->CreateDepthStencilState(&depth, m_depthRead.Put()), "Create depth-read state");
    depth.DepthEnable = FALSE;
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ThrowIfFailed(device->CreateDepthStencilState(&depth, m_depthDisabled.Put()), "Create disabled depth state");

    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ThrowIfFailed(device->CreateBlendState(&blend, m_blendOpaque.Put()), "Create opaque blend state");
    D3D11_RENDER_TARGET_BLEND_DESC& alpha = blend.RenderTarget[0];
    alpha.BlendEnable = TRUE;
    alpha.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    alpha.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    alpha.BlendOp = D3D11_BLEND_OP_ADD;
    alpha.SrcBlendAlpha = D3D11_BLEND_ONE;
    alpha.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    alpha.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    ThrowIfFailed(device->CreateBlendState(&blend, m_blendAlpha.Put()), "Create alpha blend state");

    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    ThrowIfFailed(device->CreateSamplerState(&sampler, m_linearWrap.Put()), "Create wrap sampler");
    sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ThrowIfFailed(device->CreateSamplerState(&sampler, m_linearClamp.Put()), "Create clamp sampler");

    D3D11_SAMPLER_DESC comparison{};
    comparison.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    comparison.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    comparison.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    comparison.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    comparison.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    comparison.MaxLOD = D3D11_FLOAT32_MAX;
    ThrowIfFailed(device->CreateSamplerState(&comparison, m_shadowSampler.Put()), "Create shadow sampler");
}

void Renderer::Impl::SetViewport(std::uint32_t width, std::uint32_t height) {
    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(width);
    viewport.Height = static_cast<float>(height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    m_graphics->Context()->RSSetViewports(1, &viewport);
}

void Renderer::Impl::ClearShaderResources() {
    ID3D11ShaderResourceView* empty[8]{};
    m_graphics->Context()->PSSetShaderResources(0, 8, empty);
}

Mat4 Renderer::Impl::ComputeLightViewProjection(const Scene& scene) const {
    Vec3 direction = Normalize(scene.Sun.Direction);
    if (LengthSquared(direction) < kEpsilon) direction = {0.0f, -1.0f, 0.0f};
    const float distance = std::max(10.0f, scene.Sun.ShadowFar * 0.5f);
    const Vec3 eye = scene.Sun.Target - direction * distance;
    const Mat4 view = LookAtRH(eye, scene.Sun.Target, {0.0f, 1.0f, 0.0f});
    const float extent = std::max(0.5f, scene.Sun.ShadowExtent);
    const Mat4 projection = OrthographicRH(-extent, extent, -extent, extent,
        scene.Sun.ShadowNear, scene.Sun.ShadowFar);
    return view * projection;
}

LightKey Renderer::Impl::SelectLights(const Scene& scene, const Vec3& center, float radius) const {
    std::vector<std::pair<float, int>> candidates;
    for (std::size_t index = 0; index < scene.PointLights.size(); ++index) {
        const PointLight& light = scene.PointLights[index];
        if (light.Intensity <= 0.0f || light.Range <= 0.0f) continue;
        const float distance = Length(light.Position - center);
        if (distance <= light.Range + radius) {
            candidates.push_back({distance, static_cast<int>(index)});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first < b.first : a.second < b.second;
    });

    LightKey key;
    key.Count = static_cast<std::uint32_t>(std::min<std::size_t>(4, candidates.size()));
    for (std::uint32_t index = 0; index < key.Count; ++index) {
        key.Indices[index] = candidates[index].second;
    }
    return key;
}

std::vector<RenderItem> Renderer::Impl::BuildItems(const Scene& scene, const Camera& camera, float alpha) const {
    std::vector<RenderItem> items;
    for (const auto& object : scene.Objects) {
        if (!object || !object->Visible || !object->GetModel()) continue;
        const Model& model = *object->GetModel();
        const Mat4 root = object->RootTransform(alpha);
        for (std::size_t nodeIndex = 0; nodeIndex < model.Nodes.size(); ++nodeIndex) {
            const ModelNode& node = model.Nodes[nodeIndex];
            if (node.Mesh < 0 || node.Mesh >= static_cast<int>(model.Meshes.size())) continue;
            const ModelMesh& modelMesh = model.Meshes[node.Mesh];
            if (!modelMesh.Gpu) continue;

            const Mat4 nodeWorld = object->NodeWorld(static_cast<int>(nodeIndex), alpha);
            const BoundingSphere& bounds = modelMesh.Gpu->Bounds();
            for (std::size_t primitiveIndex = 0; primitiveIndex < modelMesh.Gpu->Primitives().size(); ++primitiveIndex) {
                const Primitive& primitive = modelMesh.Gpu->Primitives()[primitiveIndex];
                // glTF permits mixed meshes. Unskinned primitives retain the
                // node transform even when another primitive uses this skin.
                const bool skinned = primitive.HasSkinning &&
                    node.Skin >= 0 && node.Skin < static_cast<int>(model.Skins.size());
                const Mat4 world = ResolvePrimitiveWorld(root, nodeWorld, skinned);
                const Mat4 boundsWorld = skinned ? root * nodeWorld : world;
                const Vec3 center = boundsWorld.TransformPoint(bounds.Center);
                const float radius = bounds.Radius * MaxScaleComponent(boundsWorld) * (skinned ? 2.0f : 1.0f);
                const LightKey lights = SelectLights(scene, center, radius);

                RenderItem item;
                item.Object = object.get();
                item.MeshResource = modelMesh.Gpu.get();
                item.PrimitiveIndex = static_cast<std::uint32_t>(primitiveIndex);
                item.SkinIndex = skinned ? node.Skin : -1;
                item.World = world;
                item.NormalWorld = NormalMatrix(world);
                item.BoundsCenter = center;
                item.BoundsRadius = radius;
                item.Depth = Length(center - camera.Position);
                item.Lights = lights;
                if (primitive.MaterialIndex < model.Materials.size() && model.Materials[primitive.MaterialIndex]) {
                    item.MaterialResource = model.Materials[primitive.MaterialIndex].get();
                } else {
                    item.MaterialResource = m_defaultMaterial.get();
                }
                items.push_back(item);
            }
        }
    }
    return items;
}

std::vector<DrawBatch> Renderer::Impl::BuildBatches(const std::vector<RenderItem>& items,
    bool allowInstancing, bool shadowPass) {
    std::vector<DrawBatch> batches;
    m_instances.clear();
    m_instances.reserve(items.size());
    constexpr std::size_t kMaxInstancesPerDraw = 1024;

    std::size_t first = 0;
    while (first < items.size()) {
        std::size_t count = 1;
        if (allowInstancing && items[first].SkinIndex < 0) {
            while (first + count < items.size() && count < kMaxInstancesPerDraw &&
                SameStaticBatch(items[first], items[first + count], shadowPass)) {
                ++count;
            }
        }
        if (m_instances.size() + count > std::numeric_limits<std::uint32_t>::max()) {
            throw std::runtime_error("Too many instances in one frame");
        }

        DrawBatch batch;
        batch.FirstItem = first;
        batch.ItemCount = count;
        batch.InstanceOffset = static_cast<std::uint32_t>(m_instances.size());
        batch.InstanceCount = static_cast<std::uint32_t>(count);
        for (std::size_t index = 0; index < count; ++index) {
            const RenderItem& item = items[first + index];
            m_instances.push_back(InstanceData::FromMatrix(item.World, item.NormalWorld, item.Object->Tint()));
        }
        batches.push_back(batch);
        first += count;
    }
    return batches;
}

void Renderer::Impl::UploadInstances() {
    if (m_instances.empty()) return;
    ID3D11Device* device = m_graphics->Device();
    ID3D11DeviceContext* context = m_graphics->Context();
    if (m_instanceCapacity < m_instances.size()) {
        std::size_t capacity = std::max<std::size_t>(256, m_instanceCapacity);
        while (capacity < m_instances.size()) capacity *= 2;
        if (capacity > std::numeric_limits<UINT>::max() / sizeof(InstanceData)) {
            throw std::runtime_error("Instance buffer is too large");
        }

        D3D11_BUFFER_DESC description{};
        description.ByteWidth = static_cast<UINT>(capacity * sizeof(InstanceData));
        description.Usage = D3D11_USAGE_DYNAMIC;
        description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ThrowIfFailed(device->CreateBuffer(&description, nullptr, m_instanceBuffer.Put()),
            "Create instance buffer");
        m_instanceCapacity = capacity;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    ThrowIfFailed(context->Map(m_instanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped),
        "Map instance buffer");
    std::memcpy(mapped.pData, m_instances.data(), m_instances.size() * sizeof(InstanceData));
    context->Unmap(m_instanceBuffer.Get(), 0);
}

void Renderer::Impl::UpdateObjectConstants(const RenderItem& item, std::uint32_t instanceCount,
    const Scene& scene, bool shadowPass) {
    ID3D11DeviceContext* context = m_graphics->Context();
    ObjectConstants constants{};
    const bool skinned = item.SkinIndex >= 0;
    const int jointCount = skinned ? item.Object->SkinJointCount(item.SkinIndex) : 0;
    // Model loaders reject larger skins. Clamp once more at the upload boundary
    // so a manually constructed model can never advertise indices beyond Bones[].
    const int boneCount = static_cast<int>(SkinPaletteSize(
        jointCount > 0 ? static_cast<std::size_t>(jointCount) : 0u));
    constants.ObjectInfo = {skinned ? 1.0f : 0.0f, static_cast<float>(boneCount),
        static_cast<float>(instanceCount), 0.0f};

    if (!shadowPass) {
        constants.PointInfo = {static_cast<float>(item.Lights.Count), 0.0f, 0.0f, 0.0f};
        for (std::uint32_t index = 0; index < item.Lights.Count; ++index) {
            const int lightIndex = item.Lights.Indices[index];
            if (lightIndex < 0 || lightIndex >= static_cast<int>(scene.PointLights.size())) continue;
            const PointLight& light = scene.PointLights[lightIndex];
            constants.PointPositionRange[index] = {light.Position, light.Range};
            constants.PointColorIntensity[index] = {light.Color, light.Intensity};
        }
    }
    UpdateConstantBuffer(context, m_objectCB.Get(), constants);
    ID3D11Buffer* objectBuffer = m_objectCB.Get();
    context->VSSetConstantBuffers(1, 1, &objectBuffer);
    context->PSSetConstantBuffers(1, 1, &objectBuffer);

    if (skinned) {
        BoneConstants bones{};
        for (int joint = 0; joint < boneCount; ++joint) {
            bones.Bones[joint] = item.Object->SkinMatrix(item.SkinIndex, joint, m_alpha);
        }
        UpdateConstantBuffer(context, m_boneCB.Get(), bones);
        ID3D11Buffer* boneBuffer = m_boneCB.Get();
        context->VSSetConstantBuffers(2, 1, &boneBuffer);
    }
}

void Renderer::Impl::UpdateMaterialConstants(const Material& material) {
    ID3D11DeviceContext* context = m_graphics->Context();
    const Material::Constants constants = material.MakeConstants();
    UpdateConstantBuffer(context, m_materialCB.Get(), constants);
    ID3D11Buffer* buffer = m_materialCB.Get();
    context->VSSetConstantBuffers(3, 1, &buffer);
    context->PSSetConstantBuffers(3, 1, &buffer);
}

void Renderer::Impl::BindMaterialTextures(const Material& material, bool shadowPass,
    bool shadowsEnabled) {
    ID3D11DeviceContext* context = m_graphics->Context();
    ID3D11ShaderResourceView* views[4] = {
        (material.AlbedoTexture ? material.AlbedoTexture : m_defaultAlbedo)->View(),
        (material.NormalTexture ? material.NormalTexture : m_defaultNormal)->View(),
        (material.OrmTexture ? material.OrmTexture : m_defaultORM)->View(),
        (material.EmissiveTexture ? material.EmissiveTexture : m_defaultEmissive)->View()
    };
    context->PSSetShaderResources(0, 4, views);
    ID3D11ShaderResourceView* shadow = !shadowPass && shadowsEnabled ? m_shadowSRV.Get() : nullptr;
    context->PSSetShaderResources(4, 1, &shadow);
}

void Renderer::Impl::DrawBatches(const std::vector<RenderItem>& items,
    const std::vector<DrawBatch>& batches, const Scene& scene, bool shadowPass) {
    if (items.empty() || batches.empty()) return;
    UploadInstances();
    ID3D11DeviceContext* context = m_graphics->Context();

    for (const DrawBatch& batch : batches) {
        const RenderItem& item = items[batch.FirstItem];
        const Primitive& primitive = item.MeshResource->Primitives()[item.PrimitiveIndex];
        ID3D11Buffer* vertexBuffers[2] = {item.MeshResource->VertexBuffer(), m_instanceBuffer.Get()};
        const UINT strides[2] = {sizeof(Vertex), sizeof(InstanceData)};
        const UINT offsets[2] = {0, static_cast<UINT>(batch.InstanceOffset * sizeof(InstanceData))};
        context->IASetVertexBuffers(0, 2, vertexBuffers, strides, offsets);
        context->IASetIndexBuffer(primitive.IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        UpdateObjectConstants(item, batch.InstanceCount, scene, shadowPass);
        UpdateMaterialConstants(*item.MaterialResource);
        BindMaterialTextures(*item.MaterialResource, shadowPass, scene.Sun.CastsShadow);

        ID3D11RasterizerState* rasterizer = nullptr;
        if (shadowPass) {
            rasterizer = item.MaterialResource->DoubleSided ? m_shadowNone.Get() : m_shadowBack.Get();
        } else {
            rasterizer = item.MaterialResource->DoubleSided ? m_rasterNone.Get() : m_rasterBack.Get();
        }
        context->RSSetState(rasterizer);
        context->DrawIndexedInstanced(primitive.IndexCount, batch.InstanceCount, 0, 0, 0);
        ++m_stats.DrawCalls;
        m_stats.Instances += batch.InstanceCount;
    }
}

void Renderer::Impl::DrawSkybox(const Scene& scene, const Camera& camera) {
    if (!scene.SkyboxEnabled) return;
    Mat4 inverseViewProjection;
    if (!TryInverse(camera.ViewProjection(), inverseViewProjection)) {
        Log::Warn("Skybox skipped because the camera view-projection is not invertible");
        return;
    }

    std::shared_ptr<Texture> panorama;
    if (!scene.SkyboxPath.empty()) {
        panorama = m_resources->LoadTexture(scene.SkyboxPath, true);
        if (!panorama) Log::Warn("Skybox texture could not be loaded; using the procedural sky");
    }
    SkyboxConstants constants{};
    constants.InverseViewProjection = inverseViewProjection;
    constants.CameraPosition = {camera.Position, 1.0f};
    constants.SkyColor = {scene.SkyColor, 1.0f};
    constants.GroundColor = {scene.GroundColor, 1.0f};
    constants.Params = {Radians(scene.SkyboxRotationDegrees), scene.SkyboxIntensity,
        panorama ? 1.0f : 0.0f, 0.0f};

    ID3D11DeviceContext* context = m_graphics->Context();
    UpdateConstantBuffer(context, m_skyboxCB.Get(), constants);
    ClearShaderResources();
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_skyboxVS->Bind(context);
    m_skyboxPS->Bind(context);
    context->RSSetState(m_rasterNone.Get());
    context->OMSetBlendState(m_blendOpaque.Get(), nullptr, 0xffffffff);
    context->OMSetDepthStencilState(m_depthRead.Get(), 0);
    ID3D11Buffer* buffer = m_skyboxCB.Get();
    context->VSSetConstantBuffers(0, 1, &buffer);
    context->PSSetConstantBuffers(0, 1, &buffer);
    ID3D11SamplerState* sampler = m_linearWrap.Get();
    context->PSSetSamplers(0, 1, &sampler);
    ID3D11ShaderResourceView* view = (panorama ? panorama : m_defaultAlbedo)->View();
    context->PSSetShaderResources(0, 1, &view);
    context->Draw(3, 0);
    ++m_stats.DrawCalls;
}

RenderStats Renderer::Impl::Render(Scene& scene, const Camera& camera, float alpha, float timeSeconds) {
    m_stats = {};
    m_alpha = Saturate(alpha);
    if (!m_graphics || m_width == 0 || m_height == 0) {
        return m_stats;
    }

    ID3D11DeviceContext* context = m_graphics->Context();
    const Mat4 lightViewProjection = ComputeLightViewProjection(scene);
    const std::vector<RenderItem> allItems = BuildItems(scene, camera, m_alpha);
    const Frustum cameraFrustum(camera.ViewProjection());
    const Frustum lightFrustum(lightViewProjection);
    std::vector<RenderItem> opaqueItems;
    std::vector<RenderItem> transparentItems;
    std::vector<RenderItem> shadowItems;
    for (const RenderItem& item : allItems) {
        if (cameraFrustum.Intersects(item.BoundsCenter, item.BoundsRadius)) {
            if (item.MaterialResource->Mode == AlphaMode::Blend) {
                transparentItems.push_back(item);
            } else {
                opaqueItems.push_back(item);
            }
        }
        if (scene.Sun.CastsShadow && item.Object->CastsShadow &&
            item.MaterialResource->Mode != AlphaMode::Blend &&
            lightFrustum.Intersects(item.BoundsCenter, item.BoundsRadius)) {
            shadowItems.push_back(item);
        }
    }
    m_stats.CulledItems = static_cast<std::uint32_t>(allItems.size() - opaqueItems.size() - transparentItems.size());

    Vec3 lightDirection = Normalize(scene.Sun.Direction);
    if (LengthSquared(lightDirection) < kEpsilon) lightDirection = {0.0f, -1.0f, 0.0f};
    FrameConstants frame{};
    frame.ViewProjection = camera.ViewProjection();
    frame.LightViewProjection = lightViewProjection;
    frame.CameraPositionTime = {camera.Position, timeSeconds};
    frame.LightDirectionBias = {lightDirection, 0.0015f};
    frame.LightColorIntensity = {scene.Sun.Color, scene.Sun.Intensity};
    frame.SkyColorAmbient = {scene.SkyColor, scene.AmbientIntensity};
    frame.GroundColorShadowSize = {scene.GroundColor, static_cast<float>(m_shadowSize)};
    frame.ShadowParams = {scene.Sun.CastsShadow ? 1.0f : 0.0f, static_cast<float>(m_shadowSize), 0.0f, 0.0f};
    UpdateConstantBuffer(context, m_frameCB.Get(), frame);

    // 1. Directional shadow map.
    if (scene.Sun.CastsShadow) {
        ClearShaderResources();
        context->OMSetRenderTargets(0, nullptr, m_shadowDSV.Get());
        context->ClearDepthStencilView(m_shadowDSV.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        SetViewport(m_shadowSize, m_shadowSize);
        context->IASetInputLayout(m_shadowVS->InputLayout());
        m_shadowVS->Bind(context);
        m_shadowPS->Bind(context);
        ID3D11Buffer* frameBuffer = m_frameCB.Get();
        context->VSSetConstantBuffers(0, 1, &frameBuffer);
        context->PSSetConstantBuffers(0, 1, &frameBuffer);
        ID3D11SamplerState* sampler = m_linearWrap.Get();
        context->PSSetSamplers(0, 1, &sampler);
        context->OMSetBlendState(m_blendOpaque.Get(), nullptr, 0xffffffff);
        context->OMSetDepthStencilState(m_depthWrite.Get(), 0);

        std::sort(shadowItems.begin(), shadowItems.end(), [](const RenderItem& a, const RenderItem& b) {
            return ItemLess(a, b, true);
        });
        const std::vector<DrawBatch> batches = BuildBatches(shadowItems, true, true);
        DrawBatches(shadowItems, batches, scene, true);
    }

    // 2. Forward scene into an HDR target.
    ClearShaderResources();
    ID3D11RenderTargetView* sceneTarget = m_sceneRTV.Get();
    context->OMSetRenderTargets(1, &sceneTarget, m_sceneDSV.Get());
    const float clearColor[4] = {scene.ClearColor.x, scene.ClearColor.y, scene.ClearColor.z, 1.0f};
    context->ClearRenderTargetView(m_sceneRTV.Get(), clearColor);
    context->ClearDepthStencilView(m_sceneDSV.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
    SetViewport(m_width, m_height);
    DrawSkybox(scene, camera);
    context->IASetInputLayout(m_pbrVS->InputLayout());
    m_pbrVS->Bind(context);
    m_pbrPS->Bind(context);
    ID3D11Buffer* frameBuffer = m_frameCB.Get();
    context->VSSetConstantBuffers(0, 1, &frameBuffer);
    context->PSSetConstantBuffers(0, 1, &frameBuffer);
    ID3D11SamplerState* samplers[2] = {m_linearWrap.Get(), m_shadowSampler.Get()};
    context->PSSetSamplers(0, 2, samplers);
    context->OMSetBlendState(m_blendOpaque.Get(), nullptr, 0xffffffff);
    context->OMSetDepthStencilState(m_depthWrite.Get(), 0);

    std::sort(opaqueItems.begin(), opaqueItems.end(), [](const RenderItem& a, const RenderItem& b) {
        return ItemLess(a, b, false);
    });
    const std::vector<DrawBatch> opaqueBatches = BuildBatches(opaqueItems, true, false);
    DrawBatches(opaqueItems, opaqueBatches, scene, false);

    std::sort(transparentItems.begin(), transparentItems.end(), [](const RenderItem& a, const RenderItem& b) {
        return a.Depth > b.Depth;
    });
    if (!transparentItems.empty()) {
        context->OMSetBlendState(m_blendAlpha.Get(), nullptr, 0xffffffff);
        context->OMSetDepthStencilState(m_depthRead.Get(), 0);
        const std::vector<DrawBatch> transparentBatches = BuildBatches(transparentItems, false, false);
        DrawBatches(transparentItems, transparentBatches, scene, false);
    }

    const std::uint32_t bloomWidth = std::max(1u, m_width / 4);
    const std::uint32_t bloomHeight = std::max(1u, m_height / 4);
    PostConstants post{};
    post.BloomParams = {0.9f, 0.35f, 1.0f / bloomWidth, 1.0f / bloomHeight};
    post.GradeParams = {1.1f, 1.05f, 1.03f, timeSeconds};
    UpdateConstantBuffer(context, m_postCB.Get(), post);

    // 3. Quarter-resolution threshold + 13-tap bloom.
    ClearShaderResources();
    ID3D11RenderTargetView* bloomTarget = m_bloomRTV.Get();
    context->OMSetRenderTargets(1, &bloomTarget, nullptr);
    SetViewport(bloomWidth, bloomHeight);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_postVS->Bind(context);
    m_bloomPS->Bind(context);
    context->RSSetState(m_rasterNone.Get());
    context->OMSetBlendState(m_blendOpaque.Get(), nullptr, 0xffffffff);
    context->OMSetDepthStencilState(m_depthDisabled.Get(), 0);
    ID3D11SamplerState* clampSampler = m_linearClamp.Get();
    context->PSSetSamplers(0, 1, &clampSampler);
    ID3D11Buffer* postBuffer = m_postCB.Get();
    context->PSSetConstantBuffers(0, 1, &postBuffer);
    ID3D11ShaderResourceView* sceneView = m_sceneSRV.Get();
    context->PSSetShaderResources(0, 1, &sceneView);
    context->Draw(3, 0);
    ++m_stats.DrawCalls;

    // 4. ACES, bloom composite and basic color grade into the offscreen
    // editor/game viewport. The swap chain is reserved for the ImGui layer.
    ClearShaderResources();
    ID3D11RenderTargetView* outputTarget = m_outputRTV.Get();
    context->OMSetRenderTargets(1, &outputTarget, nullptr);
    SetViewport(m_width, m_height);
    m_compositePS->Bind(context);
    context->PSSetConstantBuffers(0, 1, &postBuffer);
    ID3D11ShaderResourceView* compositeViews[2] = {m_sceneSRV.Get(), m_bloomSRV.Get()};
    context->PSSetShaderResources(0, 2, compositeViews);
    context->Draw(3, 0);
    ++m_stats.DrawCalls;
    ClearShaderResources();
    return m_stats;
}

void Renderer::Impl::PresentToBackBuffer() {
    if (!m_graphics || !m_outputSRV) return;
    ID3D11DeviceContext* context = m_graphics->Context();
    ID3D11RenderTargetView* backBuffer = m_graphics->BackBuffer();
    context->OMSetRenderTargets(1, &backBuffer, nullptr);
    SetViewport(m_graphics->Width(), m_graphics->Height());
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_postVS->Bind(context);
    m_presentPS->Bind(context);
    context->RSSetState(m_rasterNone.Get());
    context->OMSetBlendState(m_blendOpaque.Get(), nullptr, 0xffffffff);
    context->OMSetDepthStencilState(m_depthDisabled.Get(), 0);
    ID3D11SamplerState* sampler = m_linearClamp.Get();
    context->PSSetSamplers(0, 1, &sampler);
    ClearShaderResources();
    ID3D11ShaderResourceView* output = m_outputSRV.Get();
    context->PSSetShaderResources(0, 1, &output);
    context->Draw(3, 0);
    ClearShaderResources();
}

Renderer::Renderer() : m_impl(std::make_unique<Impl>()) {
}

Renderer::~Renderer() = default;

void Renderer::Initialize(Graphics& graphics, ResourceManager& resources, std::uint32_t shadowMapSize) {
    m_impl->Initialize(graphics, resources, shadowMapSize);
}

void Renderer::Resize(std::uint32_t width, std::uint32_t height) {
    m_impl->Resize(width, height);
}

RenderStats Renderer::Render(Scene& scene, const Camera& camera, float interpolationAlpha, float timeSeconds) {
    return m_impl->Render(scene, camera, interpolationAlpha, timeSeconds);
}

void Renderer::PresentToBackBuffer() {
    m_impl->PresentToBackBuffer();
}

ID3D11ShaderResourceView* Renderer::Output() const {
    return m_impl->m_outputSRV.Get();
}

std::uint32_t Renderer::OutputWidth() const {
    return m_impl->m_width;
}

std::uint32_t Renderer::OutputHeight() const {
    return m_impl->m_height;
}

std::uint64_t Renderer::TargetMemoryBytes() const {
    return m_impl->m_targetBytes;
}

} // namespace astra
