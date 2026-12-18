#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "audio/AudioSystem.h"
#include "core/FileSystem.h"
#include "core/Log.h"
#include "core/Timer.h"
#include "core/Window.h"
#include "graphics/Graphics.h"
#include "graphics/Renderer.h"
#include "graphics/ResourceManager.h"
#include "scene/Material.h"
#include "scene/Model.h"
#include "scene/Scene.h"
#include "scripting/ScriptEngine.h"

namespace {

struct Options {
    std::filesystem::path ModelPath;
    std::uint32_t ShadowSize = 1024;
    bool UseWarp = false;
    bool EnableAudio = true;
    bool Help = false;
};

Options ParseOptions(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        auto nextValue = [&]() -> std::string {
            if (index + 1 >= argc) throw std::runtime_error("Missing value after " + argument);
            return argv[++index];
        };
        if (argument == "--model") options.ModelPath = nextValue();
        else if (argument == "--shadow") options.ShadowSize = static_cast<std::uint32_t>(std::stoul(nextValue()));
        else if (argument == "--warp") options.UseWarp = true;
        else if (argument == "--no-audio") options.EnableAudio = false;
        else if (argument == "--help" || argument == "-h") options.Help = true;
        else throw std::runtime_error("Unknown option: " + argument);
    }
    return options;
}

void PrintHelp() {
    std::cout <<
        "Astra DirectX 11 demo\n"
        "  --model <file.gltf|file.glb>  Load a central glTF model\n"
        "  --shadow <512..2048>          Directional shadow map size (default 1024)\n"
        "  --warp                        Use Microsoft's WARP software adapter\n"
        "  --no-audio                    Disable miniaudio initialization\n"
        "  --help                        Show this message\n"
        "Controls: WASD moves the object, mouse drag rotates it, Space plays a 3D sound.\n";
}

struct LogSession {
    LogSession() { astra::Log::Initialize((astra::ExecutableDirectory() / "astra.log").string()); }
    ~LogSession() { astra::Log::Shutdown(); }
};

} // namespace

int main(int argc, char** argv) {
    LogSession logSession;
    try {
        const Options options = ParseOptions(argc, argv);
        if (options.Help) {
            PrintHelp();
            return 0;
        }

        astra::Window window;
        if (!window.Create(GetModuleHandleW(nullptr), L"Astra - DirectX 11", 1280, 720)) {
            throw std::runtime_error("Win32 window creation failed");
        }

        astra::Graphics graphics;
        graphics.Initialize(window.Handle(), window.Width(), window.Height(), options.UseWarp);
        astra::ResourceManager resources(graphics);
        astra::Renderer renderer;
        renderer.Initialize(graphics, resources, options.ShadowSize);
        astra::MaterialSystem materials(resources);
        astra::ModelLoader modelLoader(resources);

        astra::AudioSystem audio;
        if (options.EnableAudio && audio.Initialize()) {
            audio.LoadSound("space", astra::LocateAsset("assets/audio/space.wav"), true);
            audio.PlayMusic(astra::LocateAsset("assets/audio/ambient.wav"), true, 0.20f);
        }

        astra::Scene scene;
        scene.Sun.Direction = astra::Normalize({-0.55f, -1.0f, -0.35f});
        scene.Sun.Target = {0.0f, 0.5f, 0.0f};
        scene.Sun.ShadowExtent = 10.0f;
        scene.Sun.Intensity = 3.2f;
        scene.PointLights = {
            {{2.6f, 2.4f, -1.5f}, {0.20f, 0.55f, 1.00f}, 12.0f, 7.0f},
            {{-2.6f, 1.9f, 1.0f}, {1.00f, 0.32f, 0.10f}, 10.0f, 6.0f},
            {{0.0f, 3.0f, 2.5f}, {0.35f, 1.00f, 0.55f}, 8.0f, 5.0f}
        };

        auto cubeMaterial = materials.Load(astra::LocateAsset("assets/materials/cube.material"));
        auto planeMaterial = materials.Load(astra::LocateAsset("assets/materials/plane.material"));
        if (!cubeMaterial) {
            cubeMaterial = materials.CreateDefault();
            cubeMaterial->BaseColor = {0.65f, 0.20f, 0.07f, 1.0f};
            cubeMaterial->Roughness = 0.35f;
            cubeMaterial->Metallic = 0.25f;
        }
        if (!planeMaterial) {
            planeMaterial = materials.CreateDefault();
            planeMaterial->BaseColor = {0.08f, 0.12f, 0.16f, 1.0f};
            planeMaterial->Roughness = 0.8f;
        }

        std::shared_ptr<astra::Model> heroModel;
        if (!options.ModelPath.empty()) {
            heroModel = modelLoader.Load(options.ModelPath);
        }
        const bool proceduralHero = !heroModel;
        if (proceduralHero) {
            heroModel = astra::Model::CreateCube(resources, cubeMaterial);
            astra::Log::Info("Using the procedural PBR cube fallback");
        }

        auto hero = std::make_shared<astra::SceneObject>("demo", heroModel);
        hero->SetPosition({0.0f, 1.0f, 0.0f});
        if (proceduralHero) {
            hero->SetScale({2.0f, 2.0f, 2.0f});
        } else {
            // Normalize a reasonable asset into the fixed demo camera's view.
            float radius = 0.0f;
            const auto& model = hero->GetModel();
            for (std::size_t nodeIndex = 0; nodeIndex < model->Nodes.size(); ++nodeIndex) {
                const int meshIndex = model->Nodes[nodeIndex].Mesh;
                if (meshIndex >= 0 && meshIndex < static_cast<int>(model->Meshes.size()) && model->Meshes[meshIndex].Gpu) {
                    const float nodeScale = astra::MaxScaleComponent(hero->NodeWorld(static_cast<int>(nodeIndex), 1.0f));
                    radius = std::max(radius, model->Meshes[meshIndex].Gpu->Bounds().Radius * nodeScale);
                }
            }
            if (radius > astra::kEpsilon) {
                const float scale = 1.5f / radius;
                hero->SetScale({scale, scale, scale});
            }
        }
        scene.AddObject(hero);

        auto ground = std::make_shared<astra::SceneObject>("ground",
            astra::Model::CreatePlane(resources, planeMaterial));
        ground->CastsShadow = false;
        scene.AddObject(ground);

        // These share one GPU mesh/material and collapse into instanced draws when
        // their selected point-light sets match.
        const astra::Vec3 cratePositions[] = {
            {-3.2f, 0.45f, -1.0f}, {3.2f, 0.45f, -1.0f},
            {-3.2f, 0.45f, 2.0f}, {3.2f, 0.45f, 2.0f}
        };
        for (std::size_t index = 0; index < 4; ++index) {
            auto crate = std::make_shared<astra::SceneObject>("crate" + std::to_string(index),
                astra::Model::CreateCube(resources, cubeMaterial));
            crate->SetPosition(cratePositions[index]);
            crate->SetScale({0.9f, 0.9f, 0.9f});
            crate->SetRotation(astra::FromAxisAngle({0, 1, 0}, astra::Radians(15.0f * static_cast<float>(index))));
            scene.AddObject(crate);
        }
        scene.BeginStep();

        astra::ScriptEngine scripts;
        if (!scripts.Initialize()) {
            throw std::runtime_error("Lua initialization failed");
        }
        scripts.SetInput(&window.GetInput());
        scripts.SetAudio(&audio);
        scripts.RegisterObject("demo", hero);
        if (!scripts.LoadFile(astra::LocateAsset("scripts/demo.lua"))) {
            throw std::runtime_error("Could not load scripts/demo.lua");
        }
        scripts.OnStart();

        astra::Camera camera;
        camera.AspectRatio = static_cast<float>(window.Width()) / static_cast<float>(window.Height());
        camera.Position = {4.5f, 3.2f, -6.5f};
        camera.Target = {0.0f, 0.8f, 0.0f};

        const astra::GpuMemorySnapshot memory = resources.Memory();
        astra::Log::Info("Cached GPU assets: " + std::to_string(memory.CurrentTotal() / (1024 * 1024)) +
            " MiB; renderer targets: " + std::to_string(renderer.TargetMemoryBytes() / (1024 * 1024)) + " MiB");

        constexpr double kFixedDelta = 1.0 / 60.0;
        double accumulator = 0.0;
        double titleElapsed = 0.0;
        std::uint32_t titleFrames = 0;
        astra::Timer timer;
        timer.Reset();

        while (window.IsRunning()) {
            double frameDelta = timer.Tick();
            frameDelta = std::min(frameDelta, 0.25);
            window.PollEvents();

            const std::uint32_t width = window.Width();
            const std::uint32_t height = window.Height();
            if (width == 0 || height == 0) {
                accumulator = 0.0;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            if (width != graphics.Width() || height != graphics.Height()) {
                graphics.Resize(width, height);
                renderer.Resize(width, height);
                camera.AspectRatio = static_cast<float>(width) / static_cast<float>(height);
            }

            accumulator += frameDelta;
            int steps = 0;
            while (accumulator >= kFixedDelta && steps < 5) {
                scene.BeginStep();
                scripts.OnUpdate(static_cast<float>(kFixedDelta));
                scene.Update(static_cast<float>(kFixedDelta));
                window.GetInput().EndLogicalStep();
                accumulator -= kFixedDelta;
                ++steps;
            }
            if (steps == 5 && accumulator >= kFixedDelta) {
                accumulator = 0.0; // Do not spiral after a breakpoint or a long stall.
            }

            audio.SetListener(camera.Position, camera.Forward(), camera.Up);
            const float alpha = static_cast<float>(accumulator / kFixedDelta);
            const astra::RenderStats stats = renderer.Render(scene, camera, alpha, static_cast<float>(timer.Elapsed()));
            graphics.Present(true);

            ++titleFrames;
            titleElapsed += frameDelta;
            if (titleElapsed >= 0.5) {
                const double fps = titleFrames / titleElapsed;
                const auto currentMemory = resources.Memory();
                const std::wstring title = L"Astra | " + std::to_wstring(static_cast<int>(fps + 0.5)) +
                    L" FPS | " + std::to_wstring(stats.DrawCalls) + L" draws | " +
                    std::to_wstring(stats.Instances) + L" instances | " +
                    std::to_wstring(currentMemory.CurrentTotal() / (1024 * 1024)) + L" MiB assets";
                window.SetTitle(title);
                titleFrames = 0;
                titleElapsed = 0.0;
            }
        }
    } catch (const std::exception& exception) {
        astra::Log::Error(exception.what());
        MessageBoxA(nullptr, exception.what(), "Astra error", MB_OK | MB_ICONERROR);
        return 1;
    }
    return 0;
}
