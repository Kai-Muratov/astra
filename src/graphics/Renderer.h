#pragma once

#include <cstdint>
#include <memory>

#include "scene/Camera.h"
#include "scene/Scene.h"

struct ID3D11ShaderResourceView;

namespace astra {

class Graphics;
class ResourceManager;

struct RenderStats {
    std::uint32_t DrawCalls = 0;
    std::uint32_t Instances = 0;
    std::uint32_t CulledItems = 0;
};

class Renderer {
public:
    Renderer();
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void Initialize(Graphics& graphics, ResourceManager& resources, std::uint32_t shadowMapSize = 1024);
    void Resize(std::uint32_t width, std::uint32_t height);
    RenderStats Render(Scene& scene, const Camera& camera, float interpolationAlpha, float timeSeconds);
    void PresentToBackBuffer();
    ID3D11ShaderResourceView* Output() const;
    std::uint32_t OutputWidth() const;
    std::uint32_t OutputHeight() const;
    std::uint64_t TargetMemoryBytes() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace astra
