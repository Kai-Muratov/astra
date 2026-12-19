#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "audio/AudioSystem.h"
#include "core/FileSystem.h"
#include "core/Log.h"
#include "core/Timer.h"
#include "core/Window.h"
#include "editor/Editor.h"
#include "graphics/Graphics.h"
#include "graphics/Renderer.h"
#include "graphics/ResourceManager.h"
#include "physics/ScenePhysicsRuntime.h"
#include "scene/Material.h"
#include "scene/Model.h"
#include "scene/Scene.h"
#include "scene/SceneRuntime.h"
#include "scene/SceneSerializer.h"
#include "scripting/ScriptEngine.h"

namespace {

struct Options {
    std::filesystem::path ModelPath;
    std::filesystem::path ScenePath;
    std::uint32_t ShadowSize = 1024;
    bool UseWarp = false;
    bool EnableAudio = true;
    bool GameMode = false;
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
        else if (argument == "--game") {
            options.GameMode = true;
            options.ScenePath = nextValue();
        } else if (argument == "--shadow") options.ShadowSize = static_cast<std::uint32_t>(std::stoul(nextValue()));
        else if (argument == "--warp") options.UseWarp = true;
        else if (argument == "--no-audio") options.EnableAudio = false;
        else if (argument == "--help" || argument == "-h") options.Help = true;
        else throw std::runtime_error("Unknown option: " + argument);
    }
    if (argc == 1) {
        std::ifstream launch(astra::ExecutableDirectory() / "game.launch");
        std::string scene;
        if (std::getline(launch, scene) && !scene.empty()) {
            options.GameMode = true;
            options.ScenePath = astra::ExecutableDirectory() / scene;
        }
    }
    return options;
}

void PrintHelp() {
    std::cout <<
        "Astra DirectX 11 editor\n"
        "  --model <file.obj|file.fbx|file.gltf|file.glb>  Load a central model\n"
        "  --game <file.astscene>        Run a scene without the editor UI\n"
        "  --shadow <512..2048>          Directional shadow map size (default 1024)\n"
        "  --warp                        Use Microsoft's WARP software adapter\n"
        "  --no-audio                    Disable miniaudio initialization\n"
        "  --help                        Show this message\n"
        "Scene: WASD/QE move, RMB look, Alt+LMB orbit, MMB pan, wheel zoom, F focus.\n"
        "Double-click an object in Scene or Hierarchy to fly the editor camera to it.\n"
        "Game: click the Game tab during Play; WASD/mouse/Space are sent to Lua.\n"
        "Stop pauses simulation, not rendering/UI. Exported Game.exe runs without editor UI.\n";
}

struct LogSession {
    LogSession() { astra::Log::Initialize((astra::ExecutableDirectory() / "astra.log").string()); }
    ~LogSession() { astra::Log::Shutdown(); }
};

void StepScenePhysics(astra::ScenePhysicsRuntime& physics, astra::Scene& scene,
    float deltaSeconds, std::string& lastError) {
    std::string error;
    if (!physics.Step(scene, deltaSeconds, error)) {
        if (error != lastError) astra::Log::Error("Physics: " + error);
        lastError = error;
    } else {
        lastError.clear();
    }
}

int RunGame(const Options& options) {
    using namespace astra;
    if (options.ScenePath.empty()) throw std::runtime_error("Game mode requires a scene path");
    const std::filesystem::path gameScenePath =
        std::filesystem::absolute(options.ScenePath).lexically_normal();
    // Do not let an exported game silently load a developer's source tree.
    // Keeping the executable root also supports game.launch scenes in subfolders.
    SetAssetRootOverride(GameAssetRoot(gameScenePath, ExecutableDirectory()));
    Window window;
    if (!window.Create(GetModuleHandleW(nullptr), L"Astra Game - DirectX 11", 1280, 720)) {
        throw std::runtime_error("Win32 game window creation failed");
    }
    Graphics graphics;
    graphics.Initialize(window.Handle(), window.Width(), window.Height(), options.UseWarp);
    ResourceManager resources(graphics);
    Renderer renderer;
    renderer.Initialize(graphics, resources, options.ShadowSize);
    renderer.Resize(window.Width(), window.Height());
    MaterialSystem materials(resources);
    ModelLoader modelLoader(resources);

    AudioSystem audio;
    if (options.EnableAudio && audio.Initialize()) {
        audio.LoadSound("space", LocateAsset("assets/audio/space.wav"), true);
        audio.SetSimulationPaused(false);
    }

    SceneData data;
    std::string error;
    if (!SceneSerializer::Load(gameScenePath, data, error)) {
        throw std::runtime_error("Could not load game scene '" + gameScenePath.string() + "': " + error);
    }
    Scene scene;
    Camera editorCamera;
    Camera gameCamera;
    if (!ApplyScene(data, scene, editorCamera, gameCamera, resources, modelLoader, materials, error)) {
        throw std::runtime_error("Could not create game scene: " + error);
    }

    ScriptEngine scripts;
    if (!scripts.Initialize()) throw std::runtime_error("Lua initialization failed");
    scripts.SetInput(&window.GetInput());
    scripts.SetAudio(&audio);
    scripts.SetInputEnabled(true, true);
    for (const auto& object : scene.Objects) {
        if (object) scripts.RegisterObject(object->Name(), object);
    }
    if (!data.ScriptPath.empty() && !scripts.LoadFile(ResolveProjectPath(data.ScriptPath))) {
        throw std::runtime_error("Could not load game script: " + data.ScriptPath);
    }
    scripts.OnStart();

    ScenePhysicsRuntime physics;
    physics.SetPlaying(true);
    if (!physics.Step(scene, 0.0f, error)) {
        throw std::runtime_error("Could not initialize scene physics: " + error);
    }
    std::string lastPhysicsError;

    constexpr double kFixedDelta = 1.0 / 60.0;
    double accumulator = 0.0;
    Timer timer;
    timer.Reset();
    while (window.IsRunning()) {
        double frameDelta = std::min(timer.Tick(), 0.25);
        window.PollEvents();
        if (!window.IsRunning()) break;
        if (window.GetInput().WasKeyPressed(VK_ESCAPE)) {
            PostMessageW(window.Handle(), WM_CLOSE, 0, 0);
            break;
        }
        const std::uint32_t width = window.Width();
        const std::uint32_t height = window.Height();
        if (width == 0 || height == 0) {
            accumulator = 0.0;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        if (width != graphics.Width() || height != graphics.Height()) graphics.Resize(width, height);
        if (width != renderer.OutputWidth() || height != renderer.OutputHeight()) renderer.Resize(width, height);

        accumulator += frameDelta;
        int steps = 0;
        while (accumulator >= kFixedDelta && steps < 5) {
            scene.BeginStep();
            scripts.OnUpdate(static_cast<float>(kFixedDelta));
            scene.Update(static_cast<float>(kFixedDelta));
            StepScenePhysics(physics, scene, static_cast<float>(kFixedDelta), lastPhysicsError);
            window.GetInput().EndLogicalStep();
            accumulator -= kFixedDelta;
            ++steps;
        }
        if (steps == 0 || (steps == 5 && accumulator >= kFixedDelta)) {
            if (steps == 5) accumulator = 0.0;
            window.GetInput().EndLogicalStep();
        }

        gameCamera.AspectRatio = static_cast<float>(width) / static_cast<float>(height);
        audio.SetListener(gameCamera.Position, gameCamera.Forward(), gameCamera.Up);
        const float alpha = static_cast<float>(accumulator / kFixedDelta);
        renderer.Render(scene, gameCamera, alpha, static_cast<float>(timer.Elapsed()));
        renderer.PresentToBackBuffer();
        graphics.Present(true);
    }
    SetAssetRootOverride({});
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    LogSession logSession;
    try {
        const Options options = ParseOptions(argc, argv);
        if (options.Help) {
            PrintHelp();
            return 0;
        }
        if (options.GameMode) return RunGame(options);

        astra::Window window;
        if (!window.Create(GetModuleHandleW(nullptr), L"Astra Editor - DirectX 11", 1280, 720)) {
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
            // No ambient/music autoplay: the editor starts it only on request.
            audio.SetSimulationPaused(true);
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
        hero->PrimitiveKind = proceduralHero ? "cube" : "";
        hero->SourcePath = proceduralHero ? std::filesystem::path{}
            : astra::ProjectRelativePath(options.ModelPath);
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
        ground->PrimitiveKind = "plane";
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
            crate->PrimitiveKind = "cube";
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
        astra::Camera initialCamera;
        initialCamera.AspectRatio = static_cast<float>(window.Width()) / static_cast<float>(window.Height());
        initialCamera.Position = {4.5f, 3.2f, -6.5f};
        initialCamera.Target = {0.0f, 0.8f, 0.0f};

        astra::Editor editor;
        editor.Initialize(window, graphics, renderer, scene, audio, scripts, initialCamera);
        editor.SetSceneServices(resources, modelLoader, materials);

        const astra::GpuMemorySnapshot memory = resources.Memory();
        astra::Log::Info("Cached GPU assets: " + std::to_string(memory.CurrentTotal() / (1024 * 1024)) +
            " MiB; renderer targets: " + std::to_string(renderer.TargetMemoryBytes() / (1024 * 1024)) + " MiB");

        editor.SetStatistics(0, 0, 0, memory.CurrentTotal(), renderer.TargetMemoryBytes());
        constexpr double kFixedDelta = 1.0 / 60.0;
        double accumulator = 0.0;
        double titleElapsed = 0.0;
        std::uint32_t titleFrames = 0;
        bool simulationStarted = false;
        bool wasPlaying = editor.IsPlaying();
        astra::Timer timer;
        timer.Reset();
        astra::ScenePhysicsRuntime physics;
        std::string lastPhysicsError;

        while (window.IsRunning()) {
            double frameDelta = timer.Tick();
            frameDelta = std::min(frameDelta, 0.25);
            window.PollEvents();
            if (!window.IsRunning()) break;

            const std::uint32_t width = window.Width();
            const std::uint32_t height = window.Height();
            if (width == 0 || height == 0) {
                accumulator = 0.0;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            if (width != graphics.Width() || height != graphics.Height()) {
                // Only the OS swap chain follows the window. The scene target
                // follows the central viewport and is resized after Present.
                graphics.Resize(width, height);
            }

            editor.NewFrame(static_cast<float>(frameDelta));
            editor.Build();
            if (editor.ConsumeSceneResetRequest()) {
                physics.Reset();
                lastPhysicsError.clear();
                simulationStarted = false;
                accumulator = 0.0;
                window.GetInput().EndLogicalStep();
            }
            const bool playing = editor.IsPlaying();
            physics.SetPlaying(playing);
            if (playing != wasPlaying) {
                audio.SetSimulationPaused(!playing);
                wasPlaying = playing;
            }
            if (editor.ConsumeStartRequest() && !simulationStarted) {
                scripts.OnStart();
                simulationStarted = true;
            }

            if (playing) {
                accumulator += frameDelta;
                int steps = 0;
                while (accumulator >= kFixedDelta && steps < 5) {
                    scene.BeginStep();
                    scripts.OnUpdate(static_cast<float>(kFixedDelta));
                    scene.Update(static_cast<float>(kFixedDelta));
                    StepScenePhysics(physics, scene, static_cast<float>(kFixedDelta), lastPhysicsError);
                    window.GetInput().EndLogicalStep();
                    accumulator -= kFixedDelta;
                    ++steps;
                }
                if (steps == 5 && accumulator >= kFixedDelta) {
                    accumulator = 0.0; // Do not spiral after a breakpoint or a long stall.
                }
            } else {
                accumulator = 0.0;
                // Do not carry a click/key press from the editor into a later resume.
                window.GetInput().EndLogicalStep();
            }

            astra::Camera& camera = editor.ActiveCamera();
            const std::uint32_t outputWidth = renderer.OutputWidth();
            const std::uint32_t outputHeight = renderer.OutputHeight();
            if (outputWidth > 0 && outputHeight > 0) {
                camera.AspectRatio = static_cast<float>(outputWidth) / static_cast<float>(outputHeight);
            }
            audio.SetListener(camera.Position, camera.Forward(), camera.Up);
            const float alpha = playing ? static_cast<float>(accumulator / kFixedDelta) : 1.0f;
            const astra::RenderStats stats = renderer.Render(
                scene, camera, alpha, static_cast<float>(timer.Elapsed()));
            const auto currentMemory = resources.Memory();
            editor.SetStatistics(stats.DrawCalls, stats.Instances, stats.CulledItems,
                currentMemory.CurrentTotal(), renderer.TargetMemoryBytes());
            editor.Render();
            graphics.Present(true);

            std::uint32_t viewportWidth = 0;
            std::uint32_t viewportHeight = 0;
            editor.RequestedViewportSize(viewportWidth, viewportHeight);
            if (viewportWidth > 0 && viewportHeight > 0 &&
                (viewportWidth != renderer.OutputWidth() || viewportHeight != renderer.OutputHeight())) {
                // ImGui's current draw list can still reference the old SRV.
                // Recreate targets only after its draw data has been submitted.
                renderer.Resize(viewportWidth, viewportHeight);
            }

            ++titleFrames;
            titleElapsed += frameDelta;
            if (titleElapsed >= 0.5) {
                const double fps = titleFrames / titleElapsed;
                const std::wstring title = L"Astra Editor | " + std::to_wstring(static_cast<int>(fps + 0.5)) +
                    L" FPS | " + std::to_wstring(stats.DrawCalls) + L" scene draws | " +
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
