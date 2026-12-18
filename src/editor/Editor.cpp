#include "editor/Editor.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "audio/AudioSystem.h"
#include "core/FileSystem.h"
#include "core/Input.h"
#include "core/Window.h"
#include "graphics/Graphics.h"
#include "graphics/Renderer.h"
#include "scene/Material.h"
#include "scene/Scene.h"
#include "scripting/ScriptEngine.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND handle, UINT message, WPARAM wParam, LPARAM lParam);

namespace astra {
namespace {

constexpr std::size_t kNoSelection = static_cast<std::size_t>(-1);

ImTextureRef TextureRef(ID3D11ShaderResourceView* view) {
    return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(view)));
}

bool ProjectToScreen(const Camera& camera, const Vec3& world,
    const ImVec2& origin, const ImVec2& size, ImVec2& result) {
    const Vec4 clip = camera.ViewProjection().Transform({world, 1.0f});
    if (clip.w <= 0.0001f) return false;
    const float inverseW = 1.0f / clip.w;
    const float x = clip.x * inverseW;
    const float y = clip.y * inverseW;
    result = {
        origin.x + (x * 0.5f + 0.5f) * size.x,
        origin.y + (0.5f - y * 0.5f) * size.y
    };
    return std::isfinite(result.x) && std::isfinite(result.y);
}

void DrawTextureInfo(const char* label, const std::shared_ptr<Texture>& texture) {
    if (texture) {
        ImGui::TextDisabled("%s: %ux%u, %u mip(s)", label,
            texture->Width(), texture->Height(), texture->MipLevels());
    } else {
        ImGui::TextDisabled("%s: constant/default", label);
    }
}

} // namespace

struct Editor::Impl {
    enum class SelectionKind { None, Object, Sun, PointLight, EditorCamera, GameCamera, Audio };

    Window* OwningWindow = nullptr;
    Graphics* Gfx = nullptr;
    Renderer* ViewRenderer = nullptr;
    Scene* ActiveScene = nullptr;
    AudioSystem* Audio = nullptr;
    ScriptEngine* Scripts = nullptr;
    Input* DeviceInput = nullptr;

    bool ContextCreated = false;
    bool Win32Initialized = false;
    bool Dx11Initialized = false;
    bool FrameActive = false;
    bool LayoutInitialized = false;
    bool Playing = false;
    bool StartRequested = false;
    bool ShowGrid = true;
    bool ViewportHovered = false;
    bool ViewportMouseOwner = false;
    int ActiveViewport = 0; // 0 = Scene/editor camera, 1 = Game/game camera
    Camera Cameras[2];
    std::uint32_t RequestedWidth = 1280;
    std::uint32_t RequestedHeight = 720;

    SelectionKind Selection = SelectionKind::None;
    std::size_t SelectionIndex = kNoSelection;

    std::uint32_t DrawCalls = 0;
    std::uint32_t Instances = 0;
    std::uint32_t CulledItems = 0;
    std::uint64_t AssetBytes = 0;
    std::uint64_t TargetBytes = 0;

    static LRESULT ForwardMessage(HWND handle, UINT message, WPARAM wParam,
        LPARAM lParam, void*) {
        return ImGui_ImplWin32_WndProcHandler(handle, message, wParam, lParam);
    }

    void Initialize(Window& window, Graphics& graphics, Renderer& renderer,
        Scene& scene, AudioSystem& audio, ScriptEngine& scripts, const Camera& initialCamera) {
        OwningWindow = &window;
        Gfx = &graphics;
        ViewRenderer = &renderer;
        ActiveScene = &scene;
        Audio = &audio;
        Scripts = &scripts;
        DeviceInput = &window.GetInput();
        Cameras[0] = initialCamera;
        Cameras[1] = initialCamera;
        RequestedWidth = renderer.OutputWidth();
        RequestedHeight = renderer.OutputHeight();
        if (!ActiveScene->Objects.empty()) {
            Selection = SelectionKind::Object;
            SelectionIndex = 0;
        }

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ContextCreated = true;
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableKeyboard |
            ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_ViewportsEnable);
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;

        ImGui::StyleColorsDark();
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowRounding = 3.0f;
        style.FrameRounding = 2.0f;
        style.GrabRounding = 2.0f;
        style.WindowPadding = {8.0f, 8.0f};
        style.FramePadding = {6.0f, 4.0f};
        style.ItemSpacing = {8.0f, 5.0f};
        ImVec4* colors = style.Colors;
        colors[ImGuiCol_Text] = {0.86f, 0.88f, 0.91f, 1.0f};
        colors[ImGuiCol_TextDisabled] = {0.48f, 0.52f, 0.58f, 1.0f};
        colors[ImGuiCol_WindowBg] = {0.055f, 0.065f, 0.080f, 1.0f};
        colors[ImGuiCol_ChildBg] = {0.045f, 0.053f, 0.065f, 1.0f};
        colors[ImGuiCol_PopupBg] = {0.075f, 0.085f, 0.105f, 1.0f};
        colors[ImGuiCol_Border] = {0.16f, 0.18f, 0.22f, 1.0f};
        colors[ImGuiCol_FrameBg] = {0.10f, 0.12f, 0.15f, 1.0f};
        colors[ImGuiCol_FrameBgHovered] = {0.14f, 0.17f, 0.21f, 1.0f};
        colors[ImGuiCol_FrameBgActive] = {0.18f, 0.22f, 0.27f, 1.0f};
        colors[ImGuiCol_TitleBg] = {0.035f, 0.042f, 0.055f, 1.0f};
        colors[ImGuiCol_TitleBgActive] = {0.075f, 0.095f, 0.13f, 1.0f};
        colors[ImGuiCol_Button] = {0.13f, 0.17f, 0.22f, 1.0f};
        colors[ImGuiCol_ButtonHovered] = {0.18f, 0.25f, 0.32f, 1.0f};
        colors[ImGuiCol_ButtonActive] = {0.22f, 0.31f, 0.40f, 1.0f};
        colors[ImGuiCol_Header] = {0.12f, 0.16f, 0.21f, 1.0f};
        colors[ImGuiCol_HeaderHovered] = {0.17f, 0.23f, 0.30f, 1.0f};
        colors[ImGuiCol_HeaderActive] = {0.20f, 0.28f, 0.36f, 1.0f};
        colors[ImGuiCol_Separator] = {0.16f, 0.19f, 0.24f, 1.0f};
        colors[ImGuiCol_ResizeGrip] = {0.18f, 0.24f, 0.31f, 1.0f};
        colors[ImGuiCol_ResizeGripHovered] = {0.25f, 0.36f, 0.47f, 1.0f};
        colors[ImGuiCol_ResizeGripActive] = {0.30f, 0.44f, 0.58f, 1.0f};
        colors[ImGuiCol_TabHovered] = {0.20f, 0.28f, 0.37f, 1.0f};
        colors[ImGuiCol_TabActive] = {0.13f, 0.19f, 0.27f, 1.0f};
        colors[ImGuiCol_DockingPreview] = {0.20f, 0.45f, 0.65f, 0.70f};

        if (!ImGui_ImplWin32_Init(window.Handle())) {
            throw std::runtime_error("Dear ImGui Win32 backend initialization failed");
        }
        Win32Initialized = true;
        if (!ImGui_ImplDX11_Init(graphics.Device(), graphics.Context())) {
            throw std::runtime_error("Dear ImGui D3D11 backend initialization failed");
        }
        Dx11Initialized = true;
        window.SetMessageHandler(&Impl::ForwardMessage, nullptr);
    }

    void Shutdown() {
        if (OwningWindow) OwningWindow->SetMessageHandler(nullptr, nullptr);
        if (ContextCreated && FrameActive) {
            ImGui::EndFrame();
            FrameActive = false;
        }
        if (Dx11Initialized) {
            ImGui_ImplDX11_Shutdown();
            Dx11Initialized = false;
        }
        if (Win32Initialized) {
            ImGui_ImplWin32_Shutdown();
            Win32Initialized = false;
        }
        if (ContextCreated) {
            ImGui::DestroyContext();
            ContextCreated = false;
        }
        OwningWindow = nullptr;
        Gfx = nullptr;
        ViewRenderer = nullptr;
        ActiveScene = nullptr;
        Audio = nullptr;
        Scripts = nullptr;
        DeviceInput = nullptr;
    }

    void NewFrame(float deltaTime) {
        if (!ContextCreated || FrameActive) return;
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGuiIO& io = ImGui::GetIO();
        if (!(io.DeltaTime > 0.0f) || io.DeltaTime > 0.25f) {
            io.DeltaTime = std::max(0.0001f, std::min(deltaTime, 0.25f));
        }
        ImGui::NewFrame();
        FrameActive = true;
        ViewportHovered = false;
    }

    void BuildDockSpace() {
        const ImGuiID dockspaceId = ImGui::GetID("AstraEditorDockSpace");
        if (!LayoutInitialized) {
            ImGuiViewport* viewport = ImGui::GetMainViewport();
            ImGui::DockBuilderRemoveNode(dockspaceId);
            ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodePos(dockspaceId, viewport->Pos);
            ImGui::DockBuilderSetNodeSize(dockspaceId, viewport->Size);

            ImGuiID toolbar = 0;
            ImGuiID body = 0;
            ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Up, 0.065f, &toolbar, &body);
            ImGuiID hierarchy = 0;
            ImGuiID rightAndCenter = 0;
            ImGui::DockBuilderSplitNode(body, ImGuiDir_Left, 0.20f, &hierarchy, &rightAndCenter);
            ImGuiID inspector = 0;
            ImGuiID center = 0;
            ImGui::DockBuilderSplitNode(rightAndCenter, ImGuiDir_Right, 0.25f, &inspector, &center);

            ImGui::DockBuilderDockWindow("Toolbar", toolbar);
            ImGui::DockBuilderDockWindow("Hierarchy", hierarchy);
            ImGui::DockBuilderDockWindow("Inspector", inspector);
            ImGui::DockBuilderDockWindow("Scene / Game", center);
            ImGui::DockBuilderFinish(dockspaceId);
            LayoutInitialized = true;
        }
        ImGui::DockSpaceOverViewport(dockspaceId, ImGui::GetMainViewport(), ImGuiDockNodeFlags_None);
    }

    void BuildToolbar() {
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoNav;
        if (!ImGui::Begin("Toolbar", nullptr, flags)) {
            ImGui::End();
            return;
        }

        const ImVec4 buttonColor = Playing
            ? ImVec4{0.45f, 0.12f, 0.12f, 1.0f}
            : ImVec4{0.10f, 0.38f, 0.20f, 1.0f};
        ImGui::PushStyleColor(ImGuiCol_Button, buttonColor);
        if (ImGui::Button(Playing ? "Stop" : "Play", {72.0f, 0.0f})) {
            Playing = !Playing;
            if (Playing) StartRequested = true;
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(Playing
                ? "Pause Lua, animation and effects; rendering and editing stay active"
                : "Start or resume simulation; the first Play calls on_start()");
        }
        ImGui::SameLine();
        ImGui::TextDisabled(Playing ? "RUNNING" : "PAUSED");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::Checkbox("Grid", &ShowGrid);
        ImGui::SameLine();
        ImGui::Text("%.0f FPS  |  %u scene draws  |  %u instances  |  %u culled  |  GPU %.1f MiB",
            ImGui::GetIO().Framerate, DrawCalls, Instances, CulledItems,
            static_cast<double>(AssetBytes + TargetBytes) / (1024.0 * 1024.0));
        ImGui::End();
    }

    void Select(SelectionKind kind, std::size_t index = kNoSelection) {
        Selection = kind;
        SelectionIndex = index;
    }

    bool SelectionIs(SelectionKind kind, std::size_t index = kNoSelection) const {
        return Selection == kind && SelectionIndex == index;
    }

    void BuildHierarchy() {
        if (!ImGui::Begin("Hierarchy", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav)) {
            ImGui::End();
            return;
        }
        ImGui::TextDisabled("SCENE");
        ImGui::Separator();
        if (ImGui::TreeNodeEx("Objects", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (std::size_t index = 0; index < ActiveScene->Objects.size(); ++index) {
                const auto& object = ActiveScene->Objects[index];
                ImGui::PushID(static_cast<int>(index));
                const char* name = object ? object->Name().c_str() : "<null>";
                if (ImGui::Selectable(name, SelectionIs(SelectionKind::Object, index))) {
                    Select(SelectionKind::Object, index);
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx("Lighting", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Selectable("Directional Light (Sun)", SelectionIs(SelectionKind::Sun))) {
                Select(SelectionKind::Sun);
            }
            for (std::size_t index = 0; index < ActiveScene->PointLights.size(); ++index) {
                ImGui::PushID(static_cast<int>(index));
                char label[64];
                std::snprintf(label, sizeof(label), "Point Light %zu", index + 1);
                if (ImGui::Selectable(label, SelectionIs(SelectionKind::PointLight, index))) {
                    Select(SelectionKind::PointLight, index);
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx("Cameras", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Selectable("Editor Camera", SelectionIs(SelectionKind::EditorCamera))) {
                Select(SelectionKind::EditorCamera);
            }
            if (ImGui::Selectable("Game Camera", SelectionIs(SelectionKind::GameCamera))) {
                Select(SelectionKind::GameCamera);
            }
            ImGui::TreePop();
        }
        if (ImGui::Selectable("Audio", SelectionIs(SelectionKind::Audio))) {
            Select(SelectionKind::Audio);
        }

        ImGui::Separator();
        if (ActiveScene->PointLights.size() < 16) {
            if (ImGui::Button("+ Point Light")) {
                const Camera& camera = Cameras[ActiveViewport];
                PointLight light;
                light.Position = camera.Position + camera.Forward() * 3.0f;
                ActiveScene->PointLights.push_back(light);
                Select(SelectionKind::PointLight, ActiveScene->PointLights.size() - 1);
            }
        } else {
            ImGui::TextDisabled("16 point lights maximum in the editor");
        }
        ImGui::End();
    }

    void DrawGrid(const Camera& camera, const ImVec2& origin, const ImVec2& size) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImGui::PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);
        for (int line = -10; line <= 10; ++line) {
            const float coordinate = static_cast<float>(line);
            ImVec2 a = {};
            ImVec2 b = {};
            const bool major = line == 0;
            const ImU32 color = major ? IM_COL32(110, 100, 75, 150) : IM_COL32(75, 85, 95, 90);
            if (ProjectToScreen(camera, {coordinate, 0.015f, -10.0f}, origin, size, a) &&
                ProjectToScreen(camera, {coordinate, 0.015f, 10.0f}, origin, size, b)) {
                drawList->AddLine(a, b, color, major ? 1.5f : 1.0f);
            }
            const ImU32 zColor = major ? IM_COL32(75, 100, 140, 150) : IM_COL32(75, 85, 95, 90);
            if (ProjectToScreen(camera, {-10.0f, 0.015f, coordinate}, origin, size, a) &&
                ProjectToScreen(camera, {10.0f, 0.015f, coordinate}, origin, size, b)) {
                drawList->AddLine(a, b, zColor, major ? 1.5f : 1.0f);
            }
        }
        ImGui::PopClipRect();
    }

    void DrawSelectionOverlay(const ImVec2& origin, const ImVec2& size) {
        if (Selection != SelectionKind::Object || SelectionIndex >= ActiveScene->Objects.size()) return;
        const auto& object = ActiveScene->Objects[SelectionIndex];
        if (!object) return;
        ImVec2 point = {};
        if (!ProjectToScreen(Cameras[0], object->GetPosition(), origin, size, point)) return;
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImGui::PushClipRect(origin, {origin.x + size.x, origin.y + size.y}, true);
        drawList->AddCircle(point, 7.0f, IM_COL32(240, 190, 70, 230), 20, 1.5f);
        drawList->AddText({point.x + 10.0f, point.y - 8.0f}, IM_COL32(255, 220, 130, 255),
            object->Name().c_str());
        ImGui::PopClipRect();
    }

    void DrawViewport(int viewportIndex) {
        ActiveViewport = viewportIndex;
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const ImVec2 imageSize = {
            std::max(1.0f, std::floor(available.x)),
            std::max(1.0f, std::floor(available.y))
        };
        RequestedWidth = static_cast<std::uint32_t>(std::max(16.0f, std::min(4096.0f, imageSize.x)));
        RequestedHeight = static_cast<std::uint32_t>(std::max(16.0f, std::min(4096.0f, imageSize.y)));
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ID3D11ShaderResourceView* output = ViewRenderer->Output();
        if (output) {
            ImGui::Image(TextureRef(output), imageSize);
        } else {
            ImGui::Dummy(imageSize);
        }
        ViewportHovered = ImGui::IsItemHovered();

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImGui::PushClipRect(origin, {origin.x + imageSize.x, origin.y + imageSize.y}, true);
        if (!output) {
            drawList->AddRectFilled(origin, {origin.x + imageSize.x, origin.y + imageSize.y},
                IM_COL32(20, 24, 30, 255));
            drawList->AddText({origin.x + 12.0f, origin.y + 12.0f}, IM_COL32(220, 120, 120, 255),
                "Viewport target is unavailable");
        } else {
            if (viewportIndex == 0 && ShowGrid) DrawGrid(Cameras[0], origin, imageSize);
            if (viewportIndex == 0) DrawSelectionOverlay(origin, imageSize);
            char heading[128];
            std::snprintf(heading, sizeof(heading), "%s  |  %s  |  %.0f FPS",
                viewportIndex == 0 ? "SCENE" : "GAME", Playing ? "RUNNING" : "PAUSED",
                ImGui::GetIO().Framerate);
            const ImVec2 headingSize = ImGui::CalcTextSize(heading);
            drawList->AddRectFilled({origin.x + 6.0f, origin.y + 6.0f},
                {origin.x + headingSize.x + 18.0f, origin.y + headingSize.y + 14.0f},
                IM_COL32(10, 14, 20, 190));
            drawList->AddText({origin.x + 12.0f, origin.y + 10.0f}, IM_COL32(220, 230, 240, 255), heading);
            const char* help = viewportIndex == 0
                ? "RMB orbit | MMB pan | Wheel zoom | Click here for WASD"
                : "WASD move | LMB drag rotate | Space positional sound";
            const ImVec2 helpSize = ImGui::CalcTextSize(help);
            drawList->AddRectFilled(
                {origin.x + 6.0f, origin.y + imageSize.y - helpSize.y - 14.0f},
                {origin.x + helpSize.x + 18.0f, origin.y + imageSize.y - 4.0f},
                IM_COL32(10, 14, 20, 190));
            drawList->AddText({origin.x + 12.0f, origin.y + imageSize.y - helpSize.y - 9.0f},
                IM_COL32(200, 210, 220, 255), help);
        }
        ImGui::PopClipRect();
    }

    void BuildViewport() {
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoNav;
        if (!ImGui::Begin("Scene / Game", nullptr, flags)) {
            ImGui::End();
            return;
        }
        if (ImGui::BeginTabBar("ViewportTabs", ImGuiTabBarFlags_None)) {
            if (ImGui::BeginTabItem("Scene")) {
                DrawViewport(0);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Game")) {
                DrawViewport(1);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::End();
    }

    void DrawMaterial(Material& material) {
        ImGui::TextUnformatted(material.Name.c_str());
        ImGui::ColorEdit4("Albedo / tint", &material.BaseColor.x);
        ImGui::DragFloat("Metallic", &material.Metallic, 0.01f, 0.0f, 1.0f);
        ImGui::DragFloat("Roughness", &material.Roughness, 0.01f, 0.0f, 1.0f);
        ImGui::DragFloat("Normal strength", &material.NormalStrength, 0.02f, 0.0f, 4.0f);
        ImGui::DragFloat("AO strength", &material.OcclusionStrength, 0.01f, 0.0f, 1.0f);
        ImGui::ColorEdit3("Emission", &material.Emission.x);
        ImGui::DragFloat("Emission intensity", &material.EmissiveIntensity, 0.05f, 0.0f, 20.0f);
        ImGui::DragFloat2("UV scale", &material.UvScale.x, 0.01f, 0.01f, 16.0f);
        ImGui::DragFloat2("UV offset", &material.UvOffset.x, 0.01f, -16.0f, 16.0f);
        int mode = static_cast<int>(material.Mode);
        const char* modes[] = {"Opaque", "Mask", "Blend"};
        if (ImGui::Combo("Alpha mode", &mode, modes, 3)) {
            material.Mode = static_cast<AlphaMode>(mode);
        }
        ImGui::SliderFloat("Alpha cutoff", &material.AlphaCutoff, 0.0f, 1.0f);
        ImGui::Checkbox("Double sided", &material.DoubleSided);
        DrawTextureInfo("Albedo texture", material.AlbedoTexture);
        DrawTextureInfo("Normal texture", material.NormalTexture);
        DrawTextureInfo("ORM texture", material.OrmTexture);
        DrawTextureInfo("Emissive texture", material.EmissiveTexture);
        material.Metallic = Saturate(material.Metallic);
        material.Roughness = Saturate(material.Roughness);
        material.AlphaCutoff = Saturate(material.AlphaCutoff);
    }

    void DrawObjectInspector(SceneObject& object) {
        ImGui::Text("Object: %s", object.Name().c_str());
        ImGui::Checkbox("Visible", &object.Visible);
        ImGui::Checkbox("Casts shadow", &object.CastsShadow);
        Vec3 position = object.GetPosition();
        if (ImGui::DragFloat3("Position", &position.x, 0.05f)) object.SetPosition(position);
        Vec3 rotation = ToEulerDegrees(object.GetRotation());
        if (ImGui::DragFloat3("Rotation XYZ (deg)", &rotation.x, 0.25f)) {
            object.SetRotation(FromEulerDegrees(rotation));
        }
        Vec3 scale = object.GetScale();
        if (ImGui::DragFloat3("Scale", &scale.x, 0.02f, -100.0f, 100.0f)) object.SetScale(scale);
        Vec4 tint = object.Tint();
        if (ImGui::ColorEdit4("Object tint", &tint.x)) object.SetTint(tint);

        const auto& model = object.GetModel();
        if (model && !model->Animations.empty() &&
            ImGui::CollapsingHeader("Animations", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (std::size_t index = 0; index < model->Animations.size(); ++index) {
                const AnimationClip& clip = model->Animations[index];
                ImGui::PushID(static_cast<int>(index));
                if (ImGui::Button("Play")) object.PlayAnimation(clip.Name);
                ImGui::SameLine();
                ImGui::Text("%s (%.2fs)", clip.Name.empty() ? "<unnamed>" : clip.Name.c_str(), clip.Duration);
                ImGui::PopID();
            }
            if (ImGui::Button("Stop animation")) object.StopAnimation();
        }
        if (model && !model->Materials.empty() &&
            ImGui::CollapsingHeader("Materials", ImGuiTreeNodeFlags_DefaultOpen)) {
            std::vector<Material*> uniqueMaterials;
            for (const auto& material : model->Materials) {
                if (!material) continue;
                if (std::find(uniqueMaterials.begin(), uniqueMaterials.end(), material.get()) == uniqueMaterials.end()) {
                    uniqueMaterials.push_back(material.get());
                }
            }
            for (std::size_t index = 0; index < uniqueMaterials.size(); ++index) {
                ImGui::PushID(static_cast<int>(index));
                if (ImGui::TreeNodeEx(uniqueMaterials[index]->Name.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                    DrawMaterial(*uniqueMaterials[index]);
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::TextDisabled("Loaded materials can be shared between objects.");
        }
    }

    void DrawSunInspector() {
        DirectionalLight& sun = ActiveScene->Sun;
        ImGui::TextUnformatted("Directional Light (Sun)");
        Vec3 direction = sun.Direction;
        if (ImGui::DragFloat3("Direction", &direction.x, 0.02f, -1.0f, 1.0f) &&
            LengthSquared(direction) > kEpsilon) {
            sun.Direction = Normalize(direction);
        }
        ImGui::ColorEdit3("Color", &sun.Color.x);
        ImGui::DragFloat("Intensity", &sun.Intensity, 0.05f, 0.0f, 20.0f);
        ImGui::DragFloat3("Target", &sun.Target.x, 0.05f);
        ImGui::Checkbox("Casts shadow", &sun.CastsShadow);
        ImGui::DragFloat("Shadow extent", &sun.ShadowExtent, 0.1f, 0.5f, 50.0f);
        ImGui::DragFloat("Shadow near", &sun.ShadowNear, 0.01f, 0.01f, 20.0f);
        ImGui::DragFloat("Shadow far", &sun.ShadowFar, 0.1f, 1.0f, 200.0f);
        sun.ShadowFar = std::max(sun.ShadowFar, sun.ShadowNear + 0.1f);
        ImGui::Separator();
        ImGui::TextUnformatted("Hemisphere ambient");
        ImGui::ColorEdit3("Sky color", &ActiveScene->SkyColor.x);
        ImGui::ColorEdit3("Ground color", &ActiveScene->GroundColor.x);
        ImGui::DragFloat("Ambient intensity", &ActiveScene->AmbientIntensity, 0.01f, 0.0f, 4.0f);
        ImGui::ColorEdit3("Clear color", &ActiveScene->ClearColor.x);
    }

    bool DrawPointLightInspector(PointLight& light, std::size_t index) {
        ImGui::Text("Point Light %zu", index + 1);
        ImGui::DragFloat3("Position", &light.Position.x, 0.05f);
        ImGui::ColorEdit3("Color", &light.Color.x);
        ImGui::DragFloat("Intensity", &light.Intensity, 0.05f, 0.0f, 100.0f);
        ImGui::DragFloat("Range", &light.Range, 0.05f, 0.05f, 100.0f);
        ImGui::TextDisabled("Forward selection uses at most four nearest lights per object.");
        if (ImGui::Button("Remove light")) return true;
        return false;
    }

    void DrawCameraInspector(Camera& camera, bool editorCamera) {
        ImGui::TextUnformatted(editorCamera ? "Editor Camera (Scene tab)" : "Game Camera (Game tab)");
        ImGui::DragFloat3("Position", &camera.Position.x, 0.05f);
        ImGui::DragFloat3("Target", &camera.Target.x, 0.05f);
        ImGui::SliderFloat("Field of view", &camera.FieldOfViewDegrees, 20.0f, 120.0f);
        ImGui::DragFloat("Near plane", &camera.NearPlane, 0.01f, 0.01f, 10.0f);
        ImGui::DragFloat("Far plane", &camera.FarPlane, 0.1f, 1.0f, 500.0f);
        camera.FarPlane = std::max(camera.FarPlane, camera.NearPlane + 0.1f);
        ImGui::TextDisabled("Aspect ratio follows the offscreen viewport: %.3f", camera.AspectRatio);
        if (editorCamera) {
            ImGui::TextDisabled("RMB orbit, MMB pan and wheel zoom override these values.");
        }
    }

    void DrawAudioInspector() {
        ImGui::TextUnformatted("Audio");
        ImGui::TextDisabled("Ambient autoplay is disabled. Music starts only on request.");
        if (!Audio->IsInitialized()) {
            ImGui::TextDisabled("miniaudio is unavailable (or --no-audio was used).");
            return;
        }
        float volume = Audio->MusicVolume();
        if (ImGui::SliderFloat("Music volume", &volume, 0.0f, 1.0f)) {
            Audio->SetMusicVolume(volume);
        }
        if (ImGui::Button("Play / restart music")) {
            Audio->PlayMusic(LocateAsset("assets/audio/ambient.wav"), true, volume);
        }
        ImGui::SameLine();
        if (ImGui::Button("Stop music")) Audio->StopMusic();
        ImGui::Text("Music status: %s", Audio->IsMusicPlaying() ? "playing" : "stopped");
        ImGui::Separator();
        if (ImGui::Button("Play positional test sound")) {
            Vec3 position = Cameras[ActiveViewport].Position + Cameras[ActiveViewport].Forward() * 2.0f;
            if (Selection == SelectionKind::Object && SelectionIndex < ActiveScene->Objects.size() &&
                ActiveScene->Objects[SelectionIndex]) {
                position = ActiveScene->Objects[SelectionIndex]->GetPosition();
            }
            Audio->PlaySound("space", position);
        }
        ImGui::TextDisabled("Space triggers the same effect during Play.");
        ImGui::TextDisabled("Stop pauses effects at their PCM cursor; music is independent.");
    }

    void BuildInspector() {
        if (!ImGui::Begin("Inspector", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav)) {
            ImGui::End();
            return;
        }
        switch (Selection) {
        case SelectionKind::Object:
            if (SelectionIndex < ActiveScene->Objects.size() && ActiveScene->Objects[SelectionIndex]) {
                DrawObjectInspector(*ActiveScene->Objects[SelectionIndex]);
            } else {
                ImGui::TextDisabled("Select an object in Hierarchy.");
            }
            break;
        case SelectionKind::Sun:
            DrawSunInspector();
            break;
        case SelectionKind::PointLight:
            if (SelectionIndex < ActiveScene->PointLights.size()) {
                if (DrawPointLightInspector(ActiveScene->PointLights[SelectionIndex], SelectionIndex)) {
                    ActiveScene->PointLights.erase(ActiveScene->PointLights.begin() + static_cast<std::ptrdiff_t>(SelectionIndex));
                    Select(SelectionKind::None);
                }
            }
            break;
        case SelectionKind::EditorCamera:
            DrawCameraInspector(Cameras[0], true);
            break;
        case SelectionKind::GameCamera:
            DrawCameraInspector(Cameras[1], false);
            break;
        case SelectionKind::Audio:
            DrawAudioInspector();
            break;
        case SelectionKind::None:
        default:
            ImGui::TextDisabled("Select an object, light, camera or Audio in Hierarchy.");
            ImGui::Separator();
            ImGui::Text("Renderer targets: %.2f MiB", static_cast<double>(TargetBytes) / (1024.0 * 1024.0));
            ImGui::Text("Cached GPU assets: %.2f MiB", static_cast<double>(AssetBytes) / (1024.0 * 1024.0));
            ImGui::Text("Viewport request: %ux%u", RequestedWidth, RequestedHeight);
            break;
        }
        ImGui::End();
    }

    void UpdateEditorCamera(bool mouseAllowed) {
        if (ActiveViewport != 0 || !DeviceInput) return;
        Camera& camera = Cameras[0];
        const Vec2 delta = mouseAllowed ? DeviceInput->MouseDelta() : Vec2{};
        Vec3 offset = camera.Position - camera.Target;
        float radius = std::max(0.1f, Length(offset));
        if (mouseAllowed && DeviceInput->IsMouseDown(1) && (delta.x != 0.0f || delta.y != 0.0f)) {
            float yaw = std::atan2(offset.x, offset.z);
            float pitch = std::asin(std::max(-1.0f, std::min(1.0f, offset.y / radius)));
            yaw -= delta.x * 0.005f;
            pitch = std::max(-1.45f, std::min(1.45f, pitch + delta.y * 0.005f));
            const float horizontal = radius * std::cos(pitch);
            offset = {horizontal * std::sin(yaw), radius * std::sin(pitch), horizontal * std::cos(yaw)};
            camera.Position = camera.Target + offset;
        } else if (mouseAllowed && DeviceInput->IsMouseDown(2) && (delta.x != 0.0f || delta.y != 0.0f)) {
            const Vec3 forward = camera.Forward();
            const Vec3 right = Normalize(Cross(forward, camera.Up));
            const Vec3 up = Normalize(Cross(right, forward));
            const float scale = radius * 0.0015f;
            const Vec3 movement = right * (-delta.x * scale) + up * (delta.y * scale);
            camera.Position += movement;
            camera.Target += movement;
        }
        if (mouseAllowed && ViewportHovered && DeviceInput->MouseWheel() != 0) {
            offset = camera.Position - camera.Target;
            radius = std::max(0.1f, Length(offset));
            const float steps = static_cast<float>(DeviceInput->MouseWheel()) / 120.0f;
            const float newRadius = std::max(0.4f, std::min(100.0f, radius * std::pow(0.9f, steps)));
            camera.Position = camera.Target + offset * (newRadius / radius);
        }
        // WASD belongs to the Lua demo, not a second camera controller.
    }

    void Build() {
        if (!FrameActive) return;
        BuildDockSpace();
        BuildToolbar();
        BuildHierarchy();
        BuildViewport();
        BuildInspector();

        ImGuiIO& io = ImGui::GetIO();
        if (ViewportMouseOwner && !ImGui::IsAnyMouseDown()) ViewportMouseOwner = false;
        const bool clickedViewport = ViewportHovered &&
            (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2));
        if (clickedViewport) ViewportMouseOwner = true;
        const bool mouseCaptureBlocked = io.WantCaptureMouse &&
            !ViewportHovered && !ViewportMouseOwner;
        const bool mouseAllowed = !io.WantTextInput && !mouseCaptureBlocked &&
            (ViewportMouseOwner || (ViewportHovered && !ImGui::IsAnyMouseDown()));
        // Scene is itself an ImGui window, so io.WantCaptureMouse alone would
        // disable the viewport. Mouse ownership below is viewport-specific;
        // keyboard input is deliberately limited to the hovered viewport.
        const bool keyboardAllowed = ViewportHovered &&
            !io.WantTextInput && !io.WantCaptureKeyboard;
        UpdateEditorCamera(mouseAllowed);
        Scripts->SetInputEnabled(Playing && keyboardAllowed, Playing && mouseAllowed);
    }

    void Render() {
        if (!FrameActive) return;
        ImGui::Render();
        FrameActive = false;
        ID3D11DeviceContext* context = Gfx->Context();
        ID3D11RenderTargetView* backBuffer = Gfx->BackBuffer();
        context->OMSetRenderTargets(1, &backBuffer, nullptr);
        const float clearColor[4] = {0.025f, 0.030f, 0.040f, 1.0f};
        context->ClearRenderTargetView(backBuffer, clearColor);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }
};

Editor::Editor() : m_impl(std::make_unique<Impl>()) {
}

Editor::~Editor() {
    Shutdown();
}

void Editor::Initialize(Window& window, Graphics& graphics, Renderer& renderer,
    Scene& scene, AudioSystem& audio, ScriptEngine& scripts, const Camera& initialCamera) {
    m_impl->Initialize(window, graphics, renderer, scene, audio, scripts, initialCamera);
}

void Editor::Shutdown() {
    m_impl->Shutdown();
}

void Editor::NewFrame(float deltaTime) {
    m_impl->NewFrame(deltaTime);
}

void Editor::Build() {
    m_impl->Build();
}

void Editor::Render() {
    m_impl->Render();
}

bool Editor::IsPlaying() const {
    return m_impl->Playing;
}

bool Editor::ConsumeStartRequest() {
    const bool requested = m_impl->StartRequested;
    m_impl->StartRequested = false;
    return requested;
}

Camera& Editor::ActiveCamera() {
    return m_impl->Cameras[m_impl->ActiveViewport];
}

const Camera& Editor::ActiveCamera() const {
    return m_impl->Cameras[m_impl->ActiveViewport];
}

void Editor::RequestedViewportSize(std::uint32_t& width, std::uint32_t& height) const {
    width = m_impl->RequestedWidth;
    height = m_impl->RequestedHeight;
}

void Editor::SetStatistics(std::uint32_t drawCalls, std::uint32_t instances,
    std::uint32_t culledItems, std::uint64_t assetBytes, std::uint64_t targetBytes) {
    m_impl->DrawCalls = drawCalls;
    m_impl->Instances = instances;
    m_impl->CulledItems = culledItems;
    m_impl->AssetBytes = assetBytes;
    m_impl->TargetBytes = targetBytes;
}

} // namespace astra
