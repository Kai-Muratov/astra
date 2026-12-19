#pragma once

#include <cstdint>
#include <memory>

#include "scene/Camera.h"

namespace astra {

class AudioSystem;
class Graphics;
class MaterialSystem;
class ModelLoader;
class Renderer;
class ResourceManager;
struct Scene;
class ScriptEngine;
class Window;

class Editor {
public:
    Editor();
    ~Editor();

    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    void Initialize(Window& window, Graphics& graphics, Renderer& renderer,
        Scene& scene, AudioSystem& audio, ScriptEngine& scripts,
        const Camera& initialCamera);
    void Shutdown();
    void SetSceneServices(ResourceManager& resources, ModelLoader& modelLoader,
        MaterialSystem& materials);

    void NewFrame(float deltaTime);
    void Build();
    void Render();

    bool IsPlaying() const;
    bool ConsumeStartRequest();
    bool ConsumeSceneResetRequest();
    Camera& ActiveCamera();
    const Camera& ActiveCamera() const;
    void RequestedViewportSize(std::uint32_t& width, std::uint32_t& height) const;

    void SetStatistics(std::uint32_t drawCalls, std::uint32_t instances,
        std::uint32_t culledItems, std::uint64_t assetBytes, std::uint64_t targetBytes);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace astra
