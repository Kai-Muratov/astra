#include "editor/Editor.h"
#include "editor/EditorCamera.h"
#include "editor/GizmoMath.h"

#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "audio/AudioSystem.h"
#include "editor/AssetCatalog.h"
#include "editor/ScriptDocument.h"
#include "editor/GameExporter.h"
#include "editor/ViewportMath.h"
#include "core/FileSystem.h"
#include "core/Input.h"
#include "core/Window.h"
#include "graphics/Graphics.h"
#include "graphics/Renderer.h"
#include "graphics/ResourceManager.h"
#include "scene/Material.h"
#include "scene/Scene.h"
#include "scene/ScenePhysics.h"
#include "scene/SceneRuntime.h"
#include "scene/SceneSerializer.h"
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

bool SameFile(const std::filesystem::path& left, const std::filesystem::path& right) {
    if (left.empty() || right.empty()) return false;
    std::error_code code;
    const bool same = std::filesystem::equivalent(left, right, code);
    return !code && same;
}

int ResizeScriptText(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* text = static_cast<std::string*>(data->UserData);
        text->reserve(static_cast<std::size_t>(data->BufSize));
        text->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = text->data();
    }
    return 0;
}

bool ScriptInputTextMultiline(const char* label, std::string& text, const ImVec2& size) {
    const ImGuiInputTextFlags flags = ImGuiInputTextFlags_AllowTabInput |
        ImGuiInputTextFlags_CallbackResize;
    return ImGui::InputTextMultiline(label, text.data(), text.capacity() + 1,
        size, flags, &ResizeScriptText, &text);
}

bool ProjectToScreen(const Camera& camera, const Vec3& world,
    const ImVec2& origin, const ImVec2& size, ImVec2& result) {
    Vec2 projected{};
    if (!ProjectWorldToScreen(camera, world, {origin.x, origin.y}, {size.x, size.y}, projected)) {
        return false;
    }
    result = {projected.x, projected.y};
    return true;
}

std::shared_ptr<Model> CloneModel(const std::shared_ptr<Model>& source) {
    if (!source) return nullptr;
    auto clone = std::make_shared<Model>(*source);
    for (auto& material : clone->Materials) {
        if (material) material = std::make_shared<Material>(*material);
    }
    return clone;
}

std::filesystem::path CurrentExecutablePath() {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) {
        buffer.resize(length);
        return std::filesystem::path(buffer);
    }
    return ExecutableDirectory() / "astra.exe";
}

void DrawTextureInfo(const char* label, const std::shared_ptr<Texture>& texture) {
    if (texture) {
        ImGui::TextDisabled("%s: %ux%u, %u mip(s)", label,
            texture->Width(), texture->Height(), texture->MipLevels());
    } else {
        ImGui::TextDisabled("%s: constant/default", label);
    }
}

ImVec4 AssetIconColor(AssetKind kind) {
    switch (kind) {
    case AssetKind::Directory: return {0.95f, 0.68f, 0.25f, 1.0f};
    case AssetKind::Model: return {0.95f, 0.52f, 0.25f, 1.0f};
    case AssetKind::Image: return {0.30f, 0.80f, 0.55f, 1.0f};
    case AssetKind::Scene: return {0.35f, 0.60f, 0.95f, 1.0f};
    case AssetKind::Script: return {0.72f, 0.50f, 0.90f, 1.0f};
    case AssetKind::Material: return {0.90f, 0.45f, 0.65f, 1.0f};
    case AssetKind::Audio: return {0.25f, 0.75f, 0.80f, 1.0f};
    case AssetKind::File:
    default: return {0.60f, 0.65f, 0.70f, 1.0f};
    }
}

const char* AssetIconLabel(AssetKind kind) {
    switch (kind) {
    case AssetKind::Model: return "3D";
    case AssetKind::Image: return "IMG";
    case AssetKind::Scene: return "SCN";
    case AssetKind::Script: return "LUA";
    case AssetKind::Material: return "MAT";
    case AssetKind::Audio: return "WAV";
    case AssetKind::File: return "FILE";
    case AssetKind::Directory:
    default: return "";
    }
}

void DrawAssetTypeIcon(AssetKind kind, ImDrawList* drawList,
    const ImVec2& minimum, const ImVec2& maximum) {
    const ImVec4 tint = AssetIconColor(kind);
    const ImVec2 center{(minimum.x + maximum.x) * 0.5f, (minimum.y + maximum.y) * 0.5f};
    const float side = std::max(12.0f, std::min(maximum.x - minimum.x, maximum.y - minimum.y) * 0.82f);
    const ImVec2 iconMinimum{center.x - side * 0.5f, center.y - side * 0.5f};
    const ImVec2 iconMaximum{center.x + side * 0.5f, center.y + side * 0.5f};
    const ImU32 fill = ImGui::GetColorU32({tint.x * 0.20f, tint.y * 0.20f, tint.z * 0.20f, 0.95f});
    const ImU32 border = ImGui::GetColorU32(tint);
    drawList->AddRectFilled(iconMinimum, iconMaximum, fill, 5.0f);
    drawList->AddRect(iconMinimum, iconMaximum, border, 5.0f, 1.0f);

    if (kind == AssetKind::Directory) {
        const float width = side * 0.68f;
        const float height = side * 0.46f;
        const ImVec2 folderMinimum{center.x - width * 0.5f, center.y - height * 0.42f};
        const ImVec2 folderMaximum{center.x + width * 0.5f, center.y + height * 0.58f};
        drawList->AddRectFilled({folderMinimum.x, folderMinimum.y - side * 0.10f},
            {folderMinimum.x + width * 0.46f, folderMinimum.y + side * 0.08f}, border, 2.0f);
        drawList->AddRectFilled(folderMinimum, folderMaximum, border, 2.0f);
        return;
    }

    const char* label = AssetIconLabel(kind);
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    drawList->AddText({center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f},
        IM_COL32(235, 240, 245, 255), label);
}

struct ModelMetadata {
    std::size_t Nodes = 0;
    std::size_t Meshes = 0;
    std::size_t Primitives = 0;
    std::size_t Vertices = 0;
    std::size_t Triangles = 0;
    std::size_t Materials = 0;
    std::size_t Skins = 0;
    std::size_t Joints = 0;
    std::size_t Animations = 0;
    std::uint64_t MeshBytes = 0;
};

ModelMetadata CalculateModelMetadata(const Model& model) {
    ModelMetadata metadata;
    metadata.Nodes = model.Nodes.size();
    metadata.Meshes = model.Meshes.size();
    metadata.Materials = model.Materials.size();
    metadata.Skins = model.Skins.size();
    metadata.Animations = model.Animations.size();
    for (const auto& mesh : model.Meshes) {
        if (!mesh.Gpu) continue;
        metadata.Primitives += mesh.Gpu->Primitives().size();
        metadata.Vertices += mesh.Gpu->VertexCount();
        metadata.MeshBytes += mesh.Gpu->MemoryBytes();
        for (const auto& primitive : mesh.Gpu->Primitives()) {
            metadata.Triangles += primitive.IndexCount / 3u;
        }
    }
    for (const auto& skin : model.Skins) metadata.Joints += skin.Joints.size();
    return metadata;
}

} // namespace

struct Editor::Impl {
    enum class SelectionKind { None, Object, Sun, PointLight, EditorCamera, GameCamera, Audio, Asset };

    Window* OwningWindow = nullptr;
    Graphics* Gfx = nullptr;
    Renderer* ViewRenderer = nullptr;
    Scene* ActiveScene = nullptr;
    AudioSystem* Audio = nullptr;
    ScriptEngine* Scripts = nullptr;
    Input* DeviceInput = nullptr;
    ResourceManager* Resources = nullptr;
    ModelLoader* Models = nullptr;
    MaterialSystem* Materials = nullptr;

    AssetCatalog Catalog;
    std::unordered_map<std::string, std::shared_ptr<Texture>> AssetThumbnails;
    std::unordered_set<std::string> AssetThumbnailFailures;
    std::filesystem::path ProjectRoot;
    std::filesystem::path CurrentScenePath;
    std::filesystem::path AssetDirectory;
    std::filesystem::path SelectedAssetPath;
    AssetKind SelectedAssetKind = AssetKind::File;
    std::string StatusMessage = "Ready";
    bool StatusError = false;
    bool Dirty = false;
    bool SceneResetRequested = false;
    char AssetFilter[128]{};
    int AssetKindFilter = 0;

    std::unique_ptr<Renderer> PreviewRenderer;
    Scene PreviewScene;
    Camera PreviewCamera;
    std::shared_ptr<SceneObject> PreviewObject;
    std::filesystem::path PreviewPath;
    AssetKind PreviewKind = AssetKind::File;
    std::shared_ptr<Texture> PreviewImage;
    bool PreviewVisible = false;
    bool PreviewPlaying = true;
    int PreviewClipIndex = 0;
    float PreviewTime = 0.0f;
    float PreviewYaw = 0.65f;
    float PreviewPitch = 0.35f;
    float PreviewDistance = 4.5f;

    ScriptDocument Script;
    bool ScriptEditorVisible = false;
    bool ScriptEditorFocusRequested = false;
    bool ScriptEditorFocused = false;
    ImGuiID PreviewDockId = 0;

    bool ContextCreated = false;
    bool Win32Initialized = false;
    bool Dx11Initialized = false;
    bool FrameActive = false;
    float FrameDelta = 1.0f / 60.0f;
    bool LayoutInitialized = false;
    bool Playing = false;
    bool StartRequested = false;
    bool ShowGrid = true;
    bool ViewportHovered = false;
    bool ViewportMouseOwner = false;
    int ActiveViewport = 0; // 0 = Scene/editor camera, 1 = Game/game camera
    Camera Cameras[2];
    EditorCameraFlight CameraFlight;
    std::uint32_t RequestedWidth = 1280;
    std::uint32_t RequestedHeight = 720;
    ImVec2 ViewportOrigin{};
    ImVec2 ViewportSize{1.0f, 1.0f};

    GizmoMode ActiveGizmoMode = GizmoMode::Translate;
    GizmoDragState GizmoDrag{};
    std::size_t GizmoDragObject = kNoSelection;
    bool GizmoInteractedThisFrame = false;
    GizmoAxis HoveredGizmoAxis = GizmoAxis::None;
    bool GizmoGeometryValid = false;
    Vec2 GizmoScreenCenter{};
    std::array<GizmoScreenSegment, 3> GizmoTranslateSegments{};
    std::array<std::vector<GizmoScreenSegment>, 3> GizmoRotateSegments{};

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
        const std::filesystem::path assetRoot = LocateAsset("assets");
        ProjectRoot = assetRoot.has_parent_path() ? assetRoot.parent_path() : ExecutableDirectory();
        std::string catalogError;
        if (!Catalog.SetRoot(ProjectRoot, catalogError)) {
            StatusMessage = catalogError;
            StatusError = true;
        }
        AssetDirectory.clear();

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
        AssetThumbnails.clear();
        AssetThumbnailFailures.clear();
        if (Audio) Audio->UnloadPreview();
        PreviewObject.reset();
        PreviewImage.reset();
        PreviewRenderer.reset();
        PreviewScene = Scene{};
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
        Resources = nullptr;
        Models = nullptr;
        Materials = nullptr;
    }

    void SetSceneServices(ResourceManager& resources, ModelLoader& modelLoader,
        MaterialSystem& materials) {
        Resources = &resources;
        Models = &modelLoader;
        Materials = &materials;
    }

    void NewFrame(float deltaTime) {
        if (!ContextCreated || FrameActive) return;
        FrameDelta = std::max(0.0001f, std::min(deltaTime, 0.25f));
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
            ImGuiID centerAndBottom = 0;
            ImGui::DockBuilderSplitNode(rightAndCenter, ImGuiDir_Right, 0.25f, &inspector, &centerAndBottom);
            ImGuiID center = 0;
            ImGuiID bottom = 0;
            ImGui::DockBuilderSplitNode(centerAndBottom, ImGuiDir_Down, 0.30f, &bottom, &center);
            ImGuiID assets = 0;
            ImGuiID preview = 0;
            ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Left, 0.68f, &assets, &preview);
            PreviewDockId = preview;

            ImGui::DockBuilderDockWindow("Toolbar", toolbar);
            ImGui::DockBuilderDockWindow("Hierarchy", hierarchy);
            ImGui::DockBuilderDockWindow("Inspector", inspector);
            ImGui::DockBuilderDockWindow("Scene / Game", center);
            ImGui::DockBuilderDockWindow("Asset Browser", assets);
            ImGui::DockBuilderDockWindow("Preview", preview);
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

        if (ImGui::Button("New")) NewScene();
        ImGui::SameLine();
        if (ImGui::Button("Open")) OpenScene();
        ImGui::SameLine();
        if (ImGui::Button("Save")) SaveScene();
        ImGui::SameLine();
        if (ImGui::Button("Save As")) SaveSceneAs();
        ImGui::SameLine();
        if (ImGui::Button("Build Game")) BuildGame();
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();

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
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        int gizmoMode = static_cast<int>(ActiveGizmoMode);
        ImGui::BeginDisabled(GizmoDrag.Active);
        ImGui::RadioButton("Translate", &gizmoMode, static_cast<int>(GizmoMode::Translate));
        ImGui::SameLine();
        ImGui::RadioButton("Rotate", &gizmoMode, static_cast<int>(GizmoMode::Rotate));
        ImGui::EndDisabled();
        ActiveGizmoMode = static_cast<GizmoMode>(gizmoMode);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Scene gizmo: drag world X/Y/Z arrows to translate or rings to rotate");
        }
        ImGui::SameLine();
        ImGui::Text("%.0f FPS", ImGui::GetIO().Framerate);
        ImGui::SameLine();
        ImGui::TextDisabled(Dirty ? "* modified" : "saved");
        if (ImGui::IsItemHovered() && !StatusMessage.empty()) ImGui::SetTooltip("%s", StatusMessage.c_str());
        ImGui::End();
    }

    void Select(SelectionKind kind, std::size_t index = kNoSelection) {
        CameraFlight.Cancel();
        Selection = kind;
        SelectionIndex = index;
    }

    bool SelectionIs(SelectionKind kind, std::size_t index = kNoSelection) const {
        return Selection == kind && SelectionIndex == index;
    }

    void SetStatus(const std::string& message, bool error = false) {
        StatusMessage = message;
        StatusError = error;
    }

    std::string UniqueName(const std::string& requested) const {
        std::string base = requested.empty() ? "Object" : requested;
        std::string candidate = base;
        int suffix = 1;
        auto exists = [&](const std::string& name) {
            for (const auto& object : ActiveScene->Objects) {
                if (object && object->Name() == name) return true;
            }
            return false;
        };
        while (exists(candidate)) candidate = base + " " + std::to_string(suffix++);
        return candidate;
    }

    bool ChooseFile(bool save, const wchar_t* filter, const wchar_t* defaultExtension,
        std::filesystem::path& result) {
        wchar_t filename[32768]{};
        if (!result.empty()) {
            const std::wstring initial = result.wstring();
            std::wcsncpy(filename, initial.c_str(), 32767);
        }
        const std::wstring initialDirectory = ProjectRoot.wstring();
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = OwningWindow ? OwningWindow->Handle() : nullptr;
        dialog.lpstrFile = filename;
        dialog.nMaxFile = 32768;
        dialog.lpstrFilter = filter;
        dialog.lpstrInitialDir = initialDirectory.c_str();
        dialog.lpstrDefExt = defaultExtension;
        dialog.lpstrTitle = save ? L"Save Astra scene" : L"Open Astra asset";
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
            (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        const BOOL accepted = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
        if (!accepted) return false;
        result = std::filesystem::path(filename);
        return true;
    }

    bool ChooseFolder(std::filesystem::path& result) {
        BROWSEINFOW dialog{};
        dialog.hwndOwner = OwningWindow ? OwningWindow->Handle() : nullptr;
        dialog.lpszTitle = L"Choose an empty or existing game export folder";
        dialog.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&dialog);
        if (!selected) return false;
        wchar_t path[32768]{};
        const BOOL converted = SHGetPathFromIDListW(selected, path);
        CoTaskMemFree(selected);
        if (!converted) return false;
        result = std::filesystem::path(path);
        return true;
    }

    void OpenScript(const std::filesystem::path& path) {
        if (AssetCatalog::Classify(path) != AssetKind::Script) {
            SetStatus("Script Editor accepts Lua .lua files: " + path.string(), true);
            return;
        }
        const bool sameOpen = Script.IsOpen() &&
            (Script.Path() == path || SameFile(Script.Path(), path));
        if (Script.IsOpen() && Script.Dirty() && !sameOpen) {
            SetStatus("Save or Discard & Reload the current script before opening another file", true);
            return;
        }
        if (!sameOpen) {
            std::string error;
            if (!Script.Open(path, error)) {
                SetStatus(error, true);
                return;
            }
        }
        ScriptEditorVisible = true;
        ScriptEditorFocusRequested = true;
        SelectedAssetPath = path;
        SelectedAssetKind = AssetKind::Script;
        Select(SelectionKind::Asset);
        SetStatus("Script ready: " + path.filename().string());
    }

    bool SaveScript() {
        if (!Script.IsOpen()) return false;
        std::string error;
        if (!Script.Save(error)) {
            SetStatus(error, true);
            return false;
        }
        SetStatus("Saved script " + Script.Path().filename().string());
        return true;
    }

    bool SceneUsesOpenScript() const {
        return Script.IsOpen() && !ActiveScene->ScriptPath.empty() &&
            SameFile(ResolveProjectPath(ActiveScene->ScriptPath), Script.Path());
    }

    bool ReloadScripts() {
        SceneResetRequested = true;
        StartRequested = Playing;
        if (!Scripts->Reset()) {
            SetStatus("Could not reset the Lua state", true);
            return false;
        }
        Scripts->SetInput(DeviceInput);
        Scripts->SetAudio(Audio);
        for (const auto& object : ActiveScene->Objects) {
            if (object) Scripts->RegisterObject(object->Name(), object);
        }
        if (!ActiveScene->ScriptPath.empty() &&
            !Scripts->LoadFile(ResolveProjectPath(ActiveScene->ScriptPath))) {
            SetStatus("Scene loaded, but script failed: " + ActiveScene->ScriptPath, true);
            return false;
        }
        return true;
    }

    void RegisterAllObjects() {
        Scripts->ClearObjects();
        for (const auto& object : ActiveScene->Objects) {
            if (object) Scripts->RegisterObject(object->Name(), object);
        }
    }

    void CreatePrimitive(const std::string& kind) {
        if (!Resources || !Materials) {
            SetStatus("Scene services are not initialized", true);
            return;
        }
        auto material = Materials->CreateDefault();
        material->Name = kind == "plane" ? "Plane PBR" : "Cube PBR";
        material->BaseColor = kind == "plane"
            ? Vec4{0.18f, 0.20f, 0.23f, 1.0f}
            : Vec4{0.55f, 0.58f, 0.62f, 1.0f};
        material->Roughness = kind == "plane" ? 0.8f : 0.45f;
        auto model = kind == "plane"
            ? Model::CreatePlane(*Resources, material)
            : Model::CreateCube(*Resources, material);
        const std::string baseName = kind == "plane" ? "Plane" : "Cube";
        auto object = std::make_shared<SceneObject>(UniqueName(baseName), model);
        object->PrimitiveKind = kind;
        const Camera& camera = Cameras[0];
        Vec3 placement = camera.Position + camera.Forward() * 4.0f;
        if (kind == "plane") placement.y = 0.0f;
        object->SetPosition(placement);
        ActiveScene->AddObject(object);
        Scripts->RegisterObject(object->Name(), object);
        Select(SelectionKind::Object, ActiveScene->Objects.size() - 1);
        Dirty = true;
        SetStatus("Created " + object->Name() + "; edit Position/Rotation/Scale in Inspector");
    }

    void CreateModel(const std::filesystem::path& path, const Vec3* placementOverride = nullptr) {
        if (!Models) {
            SetStatus("Model loader is not initialized", true);
            return;
        }
        auto loaded = Models->Load(path);
        if (!loaded) {
            SetStatus("Could not import model: " + path.string(), true);
            return;
        }
        auto object = std::make_shared<SceneObject>(
            UniqueName(path.stem().string().empty() ? "Model" : path.stem().string()), CloneModel(loaded));
        object->SourcePath = ProjectRelativePath(path);
        Vec3 center{};
        float radius = 1.0f;
        float scale = 1.0f;
        if (ObjectBounds(*object, center, radius) && radius > kEpsilon) scale = 1.5f / radius;
        object->SetScale({scale, scale, scale});
        const Vec3 placement = placementOverride
            ? *placementOverride : Cameras[0].Position + Cameras[0].Forward() * 4.0f;
        object->SetPosition(placement - center * scale);
        ActiveScene->AddObject(object);
        Scripts->RegisterObject(object->Name(), object);
        Select(SelectionKind::Object, ActiveScene->Objects.size() - 1);
        Dirty = true;
        SetStatus("Placed " + object->Name() + " from " + path.filename().string());
        FocusSelection();
    }

    void ImportModelDialog() {
        std::filesystem::path path;
        if (ChooseFile(false,
            L"3D models (*.obj;*.fbx;*.gltf;*.glb)\0*.obj;*.fbx;*.gltf;*.glb\0All files (*.*)\0*.*\0\0",
            nullptr, path)) {
            CreateModel(path);
        }
    }

    void DuplicateSelected() {
        if (Selection != SelectionKind::Object || SelectionIndex >= ActiveScene->Objects.size() ||
            !ActiveScene->Objects[SelectionIndex]) return;
        const auto& source = ActiveScene->Objects[SelectionIndex];
        auto object = std::make_shared<SceneObject>(UniqueName(source->Name()), CloneModel(source->GetModel()));
        object->SetPosition(source->GetPosition() + Vec3{1.5f, 0.0f, 0.0f});
        object->SetRotation(source->GetRotation());
        object->SetScale(source->GetScale());
        object->SetTint(source->Tint());
        object->Visible = source->Visible;
        object->CastsShadow = source->CastsShadow;
        object->Physics = source->Physics;
        object->SourcePath = source->SourcePath;
        object->PrimitiveKind = source->PrimitiveKind;
        ActiveScene->AddObject(object);
        Scripts->RegisterObject(object->Name(), object);
        Select(SelectionKind::Object, ActiveScene->Objects.size() - 1);
        Dirty = true;
        SetStatus("Duplicated " + source->Name() + " with independent materials");
    }

    void DeleteSelected() {
        if (Selection == SelectionKind::Object && SelectionIndex < ActiveScene->Objects.size()) {
            const std::string name = ActiveScene->Objects[SelectionIndex]
                ? ActiveScene->Objects[SelectionIndex]->Name() : "Object";
            ActiveScene->Objects.erase(ActiveScene->Objects.begin() + static_cast<std::ptrdiff_t>(SelectionIndex));
            RegisterAllObjects();
            Select(SelectionKind::None);
            Dirty = true;
            SetStatus("Deleted " + name);
        } else if (Selection == SelectionKind::PointLight && SelectionIndex < ActiveScene->PointLights.size()) {
            ActiveScene->PointLights.erase(ActiveScene->PointLights.begin() + static_cast<std::ptrdiff_t>(SelectionIndex));
            Select(SelectionKind::None);
            Dirty = true;
            SetStatus("Deleted point light");
        }
    }

    void NewScene() {
        if (Dirty) {
            const int choice = MessageBoxW(OwningWindow->Handle(),
                L"Save changes before creating a new scene?", L"Astra",
                MB_YESNOCANCEL | MB_ICONQUESTION);
            if (choice == IDCANCEL) return;
            if (choice == IDYES && !SaveScene()) return;
        }
        SceneData data;
        data.ScriptPath.clear();
        data.EditorCamera = Cameras[0];
        data.GameCamera = Cameras[1];
        std::string error;
        if (!ApplyScene(data, *ActiveScene, Cameras[0], Cameras[1],
            *Resources, *Models, *Materials, error)) {
            SetStatus(error, true);
            return;
        }
        CurrentScenePath.clear();
        Playing = false;
        StartRequested = false;
        Select(SelectionKind::None);
        ReloadScripts();
        Dirty = false;
        SetStatus("Created a new empty scene with procedural sky");
    }

    void OpenSceneFile(const std::filesystem::path& path) {
        SceneData data;
        std::string error;
        if (!SceneSerializer::Load(path, data, error) ||
            !ApplyScene(data, *ActiveScene, Cameras[0], Cameras[1],
                *Resources, *Models, *Materials, error)) {
            SetStatus("Open failed; current scene was preserved: " + error, true);
            return;
        }
        CurrentScenePath = path;
        Playing = false;
        StartRequested = false;
        Select(SelectionKind::None);
        const bool scriptOk = ReloadScripts();
        Dirty = false;
        if (scriptOk) SetStatus("Opened " + path.filename().string());
    }

    void RequestOpenScene(const std::filesystem::path& path) {
        if (Dirty) {
            const int choice = MessageBoxW(OwningWindow->Handle(),
                L"Save changes before opening another scene?", L"Astra",
                MB_YESNOCANCEL | MB_ICONQUESTION);
            if (choice == IDCANCEL) return;
            if (choice == IDYES && !SaveScene()) return;
        }
        OpenSceneFile(path);
    }

    void OpenScene() {
        std::filesystem::path path = CurrentScenePath;
        if (ChooseFile(false, L"Astra scene (*.astscene)\0*.astscene\0All files (*.*)\0*.*\0\0",
            L"astscene", path)) {
            RequestOpenScene(path);
        }
    }

    bool SaveScene() {
        std::filesystem::path path = CurrentScenePath;
        if (path.empty() && !ChooseFile(true,
            L"Astra scene (*.astscene)\0*.astscene\0All files (*.*)\0*.*\0\0",
            L"astscene", path)) return false;
        const SceneData data = CaptureScene(*ActiveScene, Cameras[0], Cameras[1]);
        std::string error;
        if (!SceneSerializer::Save(path, data, error)) {
            SetStatus("Save failed: " + error, true);
            return false;
        }
        CurrentScenePath = path;
        ActiveScene->ScriptPath = data.ScriptPath;
        Dirty = false;
        SetStatus("Saved " + path.filename().string());
        return true;
    }

    void SaveSceneAs() {
        std::filesystem::path path = CurrentScenePath;
        if (path.empty()) path = ProjectRoot / "scenes" / "scene.astscene";
        if (!ChooseFile(true, L"Astra scene (*.astscene)\0*.astscene\0All files (*.*)\0*.*\0\0",
            L"astscene", path)) return;
        CurrentScenePath = path;
        SaveScene();
    }

    void BuildGame() {
        std::filesystem::path output;
        if (!ChooseFolder(output)) return;
        GameExportRequest request;
        request.ExecutablePath = CurrentExecutablePath();
        request.ProjectRoot = ProjectRoot;
        request.OutputDirectory = output;
        request.Scene = CaptureScene(*ActiveScene, Cameras[0], Cameras[1]);
        GameExportResult result = GameExporter::Export(request);
        if (!result.Success) {
            SetStatus("Build Game failed: " + result.Error, true);
            return;
        }
        std::string message = "Built runnable game in " + output.string() + " (" +
            std::to_string(result.Files.size()) + " files)";
        if (!result.Warnings.empty()) message += "; warnings: " + result.Warnings.front();
        SetStatus(message, !result.Warnings.empty());
    }

    void BuildHierarchy() {
        if (!ImGui::Begin("Hierarchy", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoNav)) {
            ImGui::End();
            return;
        }
        ImGui::TextDisabled("SCENE");
        ImGui::Separator();
        if (ImGui::Button("+ Cube")) CreatePrimitive("cube");
        ImGui::SameLine();
        if (ImGui::Button("+ Plane")) CreatePrimitive("plane");
        ImGui::SameLine();
        if (ImGui::Button("+ Model")) ImportModelDialog();
        if (ImGui::Button("Duplicate")) DuplicateSelected();
        ImGui::SameLine();
        if (ImGui::Button("Delete")) DeleteSelected();
        ImGui::Separator();
        if (ImGui::TreeNodeEx("Objects", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (std::size_t index = 0; index < ActiveScene->Objects.size(); ++index) {
                const auto& object = ActiveScene->Objects[index];
                ImGui::PushID(static_cast<int>(index));
                const char* name = object ? object->Name().c_str() : "<null>";
                if (ImGui::Selectable(name, SelectionIs(SelectionKind::Object, index),
                    ImGuiSelectableFlags_AllowDoubleClick)) {
                    Select(SelectionKind::Object, index);
                    if (object && ImGui::IsMouseDoubleClicked(0)) FocusSelection(true);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Double-click to fly to %s", name);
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
        const Mat4 view = camera.View();
        auto drawLine = [&](Vec3 start, Vec3 end, ImU32 color, float thickness) {
            // Clip in view space before projecting. Otherwise one endpoint
            // behind the camera invalidates the entire grid line.
            if (!ClipLineToNearPlane(view, camera.NearPlane, start, end)) return;
            ImVec2 a = {};
            ImVec2 b = {};
            if (ProjectToScreen(camera, start, origin, size, a) &&
                ProjectToScreen(camera, end, origin, size, b)) {
                drawList->AddLine(a, b, color, thickness);
            }
        };

        constexpr float extent = 20.0f;
        for (int line = -20; line <= 20; ++line) {
            if (line == 0) continue; // World axes are drawn separately below.
            const float coordinate = static_cast<float>(line);
            const bool major = line % 5 == 0;
            const ImU32 color = major ? IM_COL32(105, 115, 125, 135) : IM_COL32(75, 85, 95, 80);
            const float thickness = major ? 1.25f : 1.0f;
            drawLine({coordinate, 0.015f, -extent}, {coordinate, 0.015f, extent}, color, thickness);
            drawLine({-extent, 0.015f, coordinate}, {extent, 0.015f, coordinate}, color, thickness);
        }
        drawLine({-extent, 0.02f, 0.0f}, {extent, 0.02f, 0.0f}, IM_COL32(220, 85, 85, 220), 2.0f);
        drawLine({0.0f, 0.02f, -extent}, {0.0f, 0.02f, extent}, IM_COL32(75, 140, 235, 220), 2.0f);
        ImVec2 axisLabel = {};
        if (ProjectToScreen(camera, {extent, 0.02f, 0.0f}, origin, size, axisLabel)) {
            drawList->AddText({axisLabel.x + 4.0f, axisLabel.y - 14.0f}, IM_COL32(240, 110, 110, 255), "X");
        }
        if (ProjectToScreen(camera, {0.0f, 0.02f, extent}, origin, size, axisLabel)) {
            drawList->AddText({axisLabel.x + 4.0f, axisLabel.y - 14.0f}, IM_COL32(110, 165, 255, 255), "Z");
        }
        ImGui::PopClipRect();
    }

    static const char* GizmoAxisName(GizmoAxis axis) {
        switch (axis) {
        case GizmoAxis::X: return "X";
        case GizmoAxis::Y: return "Y";
        case GizmoAxis::Z: return "Z";
        case GizmoAxis::None:
        default: return "";
        }
    }

    static ImU32 GizmoAxisColor(GizmoAxis axis, bool highlighted) {
        switch (axis) {
        case GizmoAxis::X:
            return highlighted ? IM_COL32(255, 145, 145, 255) : IM_COL32(235, 75, 85, 255);
        case GizmoAxis::Y:
            return highlighted ? IM_COL32(145, 255, 175, 255) : IM_COL32(80, 210, 120, 255);
        case GizmoAxis::Z:
            return highlighted ? IM_COL32(145, 200, 255, 255) : IM_COL32(70, 140, 245, 255);
        case GizmoAxis::None:
        default: return IM_COL32(255, 255, 255, 255);
        }
    }

    void BuildGizmoGeometry(const ImVec2& origin, const ImVec2& size) {
        GizmoGeometryValid = false;
        for (GizmoScreenSegment& segment : GizmoTranslateSegments) segment = {};
        for (auto& segments : GizmoRotateSegments) segments.clear();
        if (Selection != SelectionKind::Object || SelectionIndex >= ActiveScene->Objects.size()) return;
        const auto& object = ActiveScene->Objects[SelectionIndex];
        if (!object) return;

        const Camera& camera = Cameras[0];
        const Vec3 center = object->GetPosition();
        const Mat4 view = camera.View();
        const float depth = -view.Transform({center, 1.0f}).z;
        if (depth <= camera.NearPlane) return;
        if (!ProjectWorldToScreen(camera, center, {origin.x, origin.y}, {size.x, size.y},
            GizmoScreenCenter)) return;
        const float worldPerPixel = 2.0f * depth *
            std::tan(Radians(camera.FieldOfViewDegrees) * 0.5f) / std::max(1.0f, size.y);
        if (!(worldPerPixel > 0.0f) || !std::isfinite(worldPerPixel)) return;
        const float axisLength = 78.0f * worldPerPixel;
        const float ringRadius = 56.0f * worldPerPixel;

        for (int index = 0; index < 3; ++index) {
            const GizmoAxis axis = static_cast<GizmoAxis>(index);
            const Vec3 direction = GizmoAxisVector(axis);
            Vec3 start = center;
            Vec3 end = center + direction * axisLength;
            if (!ClipLineToNearPlane(view, camera.NearPlane, start, end)) continue;
            Vec2 screenStart{};
            Vec2 screenEnd{};
            if (ProjectWorldToScreen(camera, start, {origin.x, origin.y}, {size.x, size.y}, screenStart) &&
                ProjectWorldToScreen(camera, end, {origin.x, origin.y}, {size.x, size.y}, screenEnd)) {
                GizmoTranslateSegments[index] = {screenStart, screenEnd, true};
            }
        }

        constexpr int kRingSlices = 48;
        for (int index = 0; index < 3; ++index) {
            const Vec3 axis = GizmoAxisVector(static_cast<GizmoAxis>(index));
            const Vec3 helper = std::fabs(axis.y) < 0.9f
                ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            const Vec3 u = Normalize(Cross(axis, helper));
            const Vec3 v = Normalize(Cross(axis, u));
            auto ringPoint = [&](int slice) {
                const float angle = 2.0f * kPi * static_cast<float>(slice) /
                    static_cast<float>(kRingSlices);
                return center + (u * std::cos(angle) + v * std::sin(angle)) * ringRadius;
            };
            auto& segments = GizmoRotateSegments[index];
            segments.reserve(kRingSlices);
            for (int slice = 0; slice < kRingSlices; ++slice) {
                Vec3 start = ringPoint(slice);
                Vec3 end = ringPoint(slice + 1);
                if (!ClipLineToNearPlane(view, camera.NearPlane, start, end)) continue;
                Vec2 screenStart{};
                Vec2 screenEnd{};
                if (ProjectWorldToScreen(camera, start, {origin.x, origin.y},
                    {size.x, size.y}, screenStart) &&
                    ProjectWorldToScreen(camera, end, {origin.x, origin.y},
                    {size.x, size.y}, screenEnd)) {
                    segments.push_back({screenStart, screenEnd, true});
                }
            }
        }
        GizmoGeometryValid = true;
    }

    void DrawGizmo() {
        if (!GizmoGeometryValid) return;
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImGui::PushClipRect(ViewportOrigin,
            {ViewportOrigin.x + ViewportSize.x, ViewportOrigin.y + ViewportSize.y}, true);
        const auto imPoint = [](const Vec2& point) { return ImVec2{point.x, point.y}; };
        const GizmoAxis highlighted = GizmoDrag.Active ? GizmoDrag.Axis : HoveredGizmoAxis;
        if (ActiveGizmoMode == GizmoMode::Translate) {
            for (int index = 0; index < 3; ++index) {
                const GizmoScreenSegment& segment = GizmoTranslateSegments[index];
                if (!segment.Visible) continue;
                const GizmoAxis axis = static_cast<GizmoAxis>(index);
                const bool active = highlighted == axis;
                const ImU32 color = GizmoAxisColor(axis, active);
                const ImVec2 start = imPoint(segment.Start);
                const ImVec2 end = imPoint(segment.End);
                drawList->AddLine(start, end, color, active ? 3.0f : 2.0f);
                const float dx = end.x - start.x;
                const float dy = end.y - start.y;
                const float length = std::sqrt(dx * dx + dy * dy);
                if (length > 2.0f) {
                    const float dirX = dx / length;
                    const float dirY = dy / length;
                    const ImVec2 base{end.x - dirX * 12.0f, end.y - dirY * 12.0f};
                    const ImVec2 side{-dirY * 5.0f, dirX * 5.0f};
                    drawList->AddTriangleFilled(end,
                        {base.x + side.x, base.y + side.y},
                        {base.x - side.x, base.y - side.y}, color);
                    drawList->AddText({end.x + 7.0f, end.y - 14.0f}, color, GizmoAxisName(axis));
                }
            }
        } else {
            for (int index = 0; index < 3; ++index) {
                const GizmoAxis axis = static_cast<GizmoAxis>(index);
                const bool active = highlighted == axis;
                const ImU32 color = GizmoAxisColor(axis, active);
                bool labelDrawn = false;
                for (const GizmoScreenSegment& segment : GizmoRotateSegments[index]) {
                    if (!segment.Visible) continue;
                    drawList->AddLine(imPoint(segment.Start), imPoint(segment.End), color,
                        active ? 3.0f : 2.0f);
                    if (!labelDrawn) {
                        drawList->AddText({segment.End.x + 5.0f, segment.End.y - 13.0f},
                            color, GizmoAxisName(axis));
                        labelDrawn = true;
                    }
                }
            }
        }
        const ImVec2 center = imPoint(GizmoScreenCenter);
        drawList->AddCircle(center, 4.0f, IM_COL32(240, 240, 240, 230), 12, 1.5f);
        if (Selection == SelectionKind::Object && SelectionIndex < ActiveScene->Objects.size() &&
            ActiveScene->Objects[SelectionIndex]) {
            drawList->AddText({center.x + 10.0f, center.y - 18.0f},
                IM_COL32(255, 220, 130, 255), ActiveScene->Objects[SelectionIndex]->Name().c_str());
        }
        if (GizmoDrag.Active) {
            const std::string label = std::string(ActiveGizmoMode == GizmoMode::Translate ?
                "Translate " : "Rotate ") + GizmoAxisName(GizmoDrag.Axis);
            drawList->AddText({center.x + 10.0f, center.y + 8.0f},
                IM_COL32(255, 225, 145, 255), label.c_str());
        }
        ImGui::PopClipRect();
    }

    void UpdateGizmoInteraction() {
        HoveredGizmoAxis = GizmoAxis::None;
        const ImVec2 mouseImage = ImGui::GetMousePos();
        const Vec2 mouse{mouseImage.x, mouseImage.y};
        if (GizmoDrag.Active) {
            GizmoInteractedThisFrame = true;
            if (GizmoDragObject >= ActiveScene->Objects.size() ||
                Selection != SelectionKind::Object || SelectionIndex != GizmoDragObject ||
                !ActiveScene->Objects[GizmoDragObject]) {
                GizmoDrag.Active = false;
                GizmoDragObject = kNoSelection;
                SetStatus("Gizmo drag cancelled because the selected object changed", true);
                return;
            }
            auto& object = ActiveScene->Objects[GizmoDragObject];
            Vec3 rayOrigin{};
            Vec3 rayDirection{};
            if (ScreenPointToRay(Cameras[0], mouse,
                {ViewportOrigin.x, ViewportOrigin.y}, {ViewportSize.x, ViewportSize.y},
                rayOrigin, rayDirection)) {
                Vec3 position = object->GetPosition();
                Quat rotation = object->GetRotation();
                if (UpdateGizmoDrag(GizmoDrag, rayOrigin, rayDirection, position, rotation)) {
                    const Vec3 oldPosition = object->GetPosition();
                    const Quat oldRotation = object->GetRotation();
                    const bool positionChanged = LengthSquared(oldPosition - position) > 1.0e-12f;
                    const bool rotationChanged = std::fabs(Dot(oldRotation, rotation)) < 0.999999f;
                    if (positionChanged || rotationChanged) {
                        object->SetPosition(position);
                        object->SetRotation(rotation);
                        Dirty = true;
                    }
                }
            }
            if (ImGui::IsMouseReleased(0) || !ImGui::IsMouseDown(0)) {
                const std::string action = GizmoDrag.Mode == GizmoMode::Translate ?
                    "Translate " : "Rotate ";
                GizmoDrag.Active = false;
                GizmoDragObject = kNoSelection;
                SetStatus(action + GizmoAxisName(GizmoDrag.Axis) + " drag finished");
            }
            return;
        }

        GizmoDragObject = kNoSelection;
        if (!GizmoGeometryValid || !ViewportHovered ||
            (DeviceInput && DeviceInput->IsKeyDown(VK_MENU))) return;
        const float centerX = mouse.x - GizmoScreenCenter.x;
        const float centerY = mouse.y - GizmoScreenCenter.y;
        if (centerX * centerX + centerY * centerY < 36.0f) return;

        int hitAxis = static_cast<int>(GizmoAxis::None);
        if (ActiveGizmoMode == GizmoMode::Translate) {
            hitAxis = HitTestGizmoSegments(mouse, GizmoTranslateSegments, 9.0f);
        } else {
            float bestDistance = 7.0f * 7.0f;
            for (int index = 0; index < 3; ++index) {
                for (const GizmoScreenSegment& segment : GizmoRotateSegments[index]) {
                    if (!segment.Visible) continue;
                    const float distance = DistanceSquaredToSegment(
                        mouse, segment.Start, segment.End);
                    if (distance <= bestDistance) {
                        bestDistance = distance;
                        hitAxis = index;
                    }
                }
            }
        }
        HoveredGizmoAxis = static_cast<GizmoAxis>(hitAxis);
        if (HoveredGizmoAxis == GizmoAxis::None || !ImGui::IsMouseClicked(0)) return;

        Vec3 rayOrigin{};
        Vec3 rayDirection{};
        if (!ScreenPointToRay(Cameras[0], mouse,
            {ViewportOrigin.x, ViewportOrigin.y}, {ViewportSize.x, ViewportSize.y},
            rayOrigin, rayDirection)) return;
        const auto& object = ActiveScene->Objects[SelectionIndex];
        if (BeginGizmoDrag(GizmoDrag, ActiveGizmoMode, HoveredGizmoAxis,
            object->GetPosition(), object->GetPosition(), object->GetRotation(),
            rayOrigin, rayDirection, Cameras[0].Position)) {
            GizmoDragObject = SelectionIndex;
            GizmoInteractedThisFrame = true;
            CameraFlight.Cancel();
            ViewportMouseOwner = false;
        }
    }

    void DrawViewport(int viewportIndex) {
        ActiveViewport = viewportIndex;
        if (viewportIndex != 0) {
            GizmoGeometryValid = false;
            GizmoDrag.Active = false;
            GizmoDragObject = kNoSelection;
        }
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const ImVec2 imageSize = {
            std::max(1.0f, std::floor(available.x)),
            std::max(1.0f, std::floor(available.y))
        };
        RequestedWidth = static_cast<std::uint32_t>(std::max(16.0f, std::min(4096.0f, imageSize.x)));
        RequestedHeight = static_cast<std::uint32_t>(std::max(16.0f, std::min(4096.0f, imageSize.y)));
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ViewportOrigin = origin;
        ViewportSize = imageSize;
        ID3D11ShaderResourceView* output = ViewRenderer->Output();
        if (output) {
            ImGui::Image(TextureRef(output), imageSize);
        } else {
            ImGui::Dummy(imageSize);
        }
        if (viewportIndex == 0 && ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASTRA_ASSET_PATH")) {
                const char* path = static_cast<const char*>(payload->Data);
                if (path && AssetCatalog::Classify(path) == AssetKind::Model) {
                    Vec3 rayOrigin{};
                    Vec3 rayDirection{};
                    bool placed = false;
                    if (ScreenRay(ImGui::GetMousePos(), rayOrigin, rayDirection) &&
                        std::fabs(rayDirection.y) > kEpsilon) {
                        const float distance = -rayOrigin.y / rayDirection.y;
                        if (distance >= 0.0f) {
                            Vec3 placement = rayOrigin + rayDirection * distance;
                            // CreateModel normalizes the model radius to 1.5;
                            // keep its bounds above the ground instead of half-buried.
                            placement.y = 1.5f;
                            CreateModel(path, &placement);
                            placed = true;
                        }
                    }
                    if (!placed) CreateModel(path);
                }
            }
            ImGui::EndDragDropTarget();
        }
        ViewportHovered = ImGui::IsItemHovered();

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        ImGui::PushClipRect(origin, {origin.x + imageSize.x, origin.y + imageSize.y}, true);
        if (!output) {
            if (viewportIndex == 0) {
                GizmoGeometryValid = false;
                GizmoDrag.Active = false;
                GizmoDragObject = kNoSelection;
            }
            drawList->AddRectFilled(origin, {origin.x + imageSize.x, origin.y + imageSize.y},
                IM_COL32(20, 24, 30, 255));
            drawList->AddText({origin.x + 12.0f, origin.y + 12.0f}, IM_COL32(220, 120, 120, 255),
                "Viewport target is unavailable");
        } else {
            if (viewportIndex == 0 && ShowGrid) DrawGrid(Cameras[0], origin, imageSize);
            if (viewportIndex == 0) {
                BuildGizmoGeometry(origin, imageSize);
                UpdateGizmoInteraction();
                if (GizmoInteractedThisFrame) {
                    // The object is rendered after Editor::Build. Reproject the
                    // overlay after a drag update so mesh and gizmo share the
                    // same transform in this frame instead of lagging by one.
                    BuildGizmoGeometry(origin, imageSize);
                }
                DrawGizmo();
            }
            char heading[128];
            std::snprintf(heading, sizeof(heading), "%s  |  %s  |  %s  |  %.0f FPS",
                viewportIndex == 0 ? "SCENE" : "GAME",
                viewportIndex == 0 ? (ActiveGizmoMode == GizmoMode::Translate ?
                    "Translate" : "Rotate") : "Runtime",
                Playing ? "RUNNING" : "PAUSED", ImGui::GetIO().Framerate);
            const ImVec2 headingSize = ImGui::CalcTextSize(heading);
            drawList->AddRectFilled({origin.x + 6.0f, origin.y + 6.0f},
                {origin.x + headingSize.x + 18.0f, origin.y + headingSize.y + 14.0f},
                IM_COL32(10, 14, 20, 190));
            drawList->AddText({origin.x + 12.0f, origin.y + 10.0f}, IM_COL32(220, 230, 240, 255), heading);
            const char* help = viewportIndex == 0
                ? "LMB select/gizmo | WASD/QE | RMB look | Alt+LMB orbit | MMB pan | Wheel | F focus"
                : "Game input: WASD move | LMB drag rotate | Space positional sound";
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

    void DrawTexturePicker(const char* label, std::shared_ptr<Texture>& texture,
        std::filesystem::path& source, bool srgb) {
        ImGui::PushID(label);
        DrawTextureInfo(label, texture);
        if (ImGui::Button("Choose...")) {
            std::filesystem::path path = source;
            if (ChooseFile(false,
                L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.dds)\0*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.dds\0All files (*.*)\0*.*\0\0",
                nullptr, path)) {
                auto loaded = Resources ? Resources->LoadTexture(path, srgb) : nullptr;
                if (loaded) {
                    texture = std::move(loaded);
                    source = ProjectRelativePath(path);
                    Dirty = true;
                    SetStatus("Updated " + std::string(label) + ": " + path.filename().string());
                } else {
                    SetStatus("Could not load texture: " + path.string(), true);
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Clear")) {
            texture.reset();
            source.clear();
            Dirty = true;
            SetStatus("Cleared " + std::string(label));
        }
        if (!source.empty()) ImGui::TextDisabled("%s", source.generic_string().c_str());
        ImGui::PopID();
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
        DrawTexturePicker("Albedo texture", material.AlbedoTexture, material.AlbedoSource, true);
        DrawTexturePicker("Normal texture", material.NormalTexture, material.NormalSource, false);
        DrawTexturePicker("ORM texture", material.OrmTexture, material.OrmSource, false);
        DrawTexturePicker("Emissive texture", material.EmissiveTexture, material.EmissiveSource, true);
        material.Metallic = Saturate(material.Metallic);
        material.Roughness = Saturate(material.Roughness);
        material.AlphaCutoff = Saturate(material.AlphaCutoff);
    }

    void DrawModelMetadata(const Model& model, const std::filesystem::path& source,
        const SceneObject* object, bool defaultOpen, bool includeFileDetails = true) {
        const ImGuiTreeNodeFlags flags = defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0;
        if (!ImGui::CollapsingHeader("Model metadata", flags)) return;
        const ModelMetadata metadata = CalculateModelMetadata(model);
        ImGui::TextDisabled("Nodes: %zu | Meshes: %zu | Primitives: %zu",
            metadata.Nodes, metadata.Meshes, metadata.Primitives);
        ImGui::TextDisabled("Vertices: %zu | Triangles: %zu", metadata.Vertices, metadata.Triangles);
        ImGui::TextDisabled("Materials: %zu | Skins: %zu | Joints: %zu",
            metadata.Materials, metadata.Skins, metadata.Joints);
        const std::string meshBytes = FormatByteSize(metadata.MeshBytes);
        ImGui::TextDisabled("Animation clips: %zu | Mesh GPU memory: %s",
            metadata.Animations, meshBytes.c_str());

        if (includeFileDetails) {
            if (source.empty()) {
                ImGui::TextDisabled("Source: procedural geometry");
            } else {
                ImGui::TextDisabled("Source: %s", source.generic_string().c_str());
                std::error_code code;
                const std::filesystem::path resolved = ResolveProjectPath(source);
                const std::uintmax_t size = std::filesystem::file_size(resolved, code);
                if (!code) {
                    const std::string fileSize = FormatByteSize(static_cast<std::uint64_t>(size));
                    ImGui::TextDisabled("File size: %s", fileSize.c_str());
                } else {
                    ImGui::TextDisabled("File size: unavailable (%s)", code.message().c_str());
                }
            }
        }
        if (object) {
            Vec3 center{};
            float radius = 0.0f;
            if (ObjectBounds(*object, center, radius)) {
                ImGui::TextDisabled("World bounds center: %.3f, %.3f, %.3f", center.x, center.y, center.z);
                ImGui::TextDisabled("World bounds radius: %.3f", radius);
            }
        }
        if (!model.Animations.empty()) {
            ImGui::TextDisabled("Clip details:");
            const std::size_t visibleClips = std::min<std::size_t>(model.Animations.size(), 8);
            for (std::size_t index = 0; index < visibleClips; ++index) {
                const auto& clip = model.Animations[index];
                ImGui::TextDisabled("  %s | %.3f s | %zu channel(s)",
                    clip.Name.empty() ? "<unnamed>" : clip.Name.c_str(), clip.Duration, clip.Channels.size());
            }
            if (visibleClips < model.Animations.size()) {
                ImGui::TextDisabled("  ... %zu more clip(s)", model.Animations.size() - visibleClips);
            }
        }
    }

    void DrawPhysicsInspector(SceneObject& object) {
        if (!ImGui::CollapsingHeader("Physics", ImGuiTreeNodeFlags_DefaultOpen)) return;
        ScenePhysicsData value = object.Physics;
        bool changed = ImGui::Checkbox("Enabled (simulate during Play)", &value.Enabled);
        int motion = static_cast<int>(value.Motion);
        const char* motionNames[] = {"Static", "Dynamic"};
        if (ImGui::Combo("Motion", &motion, motionNames, 2)) {
            value.Motion = static_cast<PhysicsMotion>(motion);
            changed = true;
        }
        int shape = static_cast<int>(value.Shape);
        const char* shapeNames[] = {"Box", "Sphere"};
        if (ImGui::Combo("Collision shape", &shape, shapeNames, 2)) {
            value.Shape = static_cast<PhysicsShape>(shape);
            changed = true;
        }
        if (value.Shape == PhysicsShape::Box) {
            changed |= ImGui::DragFloat3("Half extents (local)", &value.HalfExtents.x,
                0.01f, 0.001f, 10000.0f);
            ImGui::TextDisabled("Box scale is component-wise and uses absolute values.");
        } else {
            changed |= ImGui::DragFloat("Radius (local)", &value.Radius,
                0.01f, 0.001f, 10000.0f);
            ImGui::TextDisabled("Sphere object scale must be uniform.");
        }
        changed |= ImGui::DragFloat("Friction", &value.Friction, 0.01f, 0.0f, 10.0f);
        changed |= ImGui::DragFloat("Restitution", &value.Restitution, 0.01f, 0.0f, 10.0f);
        ImGui::BeginDisabled(value.Motion != PhysicsMotion::Dynamic);
        changed |= ImGui::DragFloat("Mass (kg)", &value.Mass, 0.05f, 0.001f, 100000.0f);
        changed |= ImGui::DragFloat("Linear damping", &value.LinearDamping, 0.01f, 0.0f, 100.0f);
        changed |= ImGui::DragFloat("Angular damping", &value.AngularDamping, 0.01f, 0.0f, 100.0f);
        changed |= ImGui::Checkbox("Allow sleeping", &value.AllowSleeping);
        ImGui::EndDisabled();

        if (changed) {
            const auto positive = [](float scalar, float fallback) {
                return std::isfinite(scalar) ? std::max(0.001f, scalar) : fallback;
            };
            const auto nonNegative = [](float scalar) {
                return std::isfinite(scalar) ? std::max(0.0f, scalar) : 0.0f;
            };
            value.HalfExtents.x = positive(value.HalfExtents.x, 0.5f);
            value.HalfExtents.y = positive(value.HalfExtents.y, 0.5f);
            value.HalfExtents.z = positive(value.HalfExtents.z, 0.5f);
            value.Radius = positive(value.Radius, 0.5f);
            value.Mass = positive(value.Mass, 1.0f);
            value.Friction = nonNegative(value.Friction);
            value.Restitution = nonNegative(value.Restitution);
            value.LinearDamping = nonNegative(value.LinearDamping);
            value.AngularDamping = nonNegative(value.AngularDamping);
            object.Physics = value;
            Dirty = true;
        }
        std::string validationError;
        if (!ValidateScenePhysics(object.Physics, validationError)) {
            ImGui::TextColored({1.0f, 0.35f, 0.30f, 1.0f}, "%s", validationError.c_str());
        }
        if (object.Physics.Enabled) {
            const Vec3 scale = object.GetScale();
            const float x = std::fabs(scale.x);
            const float y = std::fabs(scale.y);
            const float z = std::fabs(scale.z);
            const float largest = std::max(x, std::max(y, z));
            const bool validScale = std::isfinite(x) && std::isfinite(y) && std::isfinite(z) &&
                x > 0.0f && y > 0.0f && z > 0.0f;
            if (!validScale) {
                ImGui::TextColored({1.0f, 0.35f, 0.30f, 1.0f}, "%s",
                    "Physics requires finite, non-zero object scale.");
            } else if (object.Physics.Shape == PhysicsShape::Sphere) {
                const float tolerance = largest * 1.0e-5f;
                if (std::fabs(x - y) > tolerance || std::fabs(x - z) > tolerance ||
                    std::fabs(y - z) > tolerance) {
                    ImGui::TextColored({1.0f, 0.35f, 0.30f, 1.0f}, "%s",
                        "Sphere physics requires uniform object scale.");
                }
            }
        }
        if (!object.Physics.Enabled) {
            ImGui::TextDisabled("Render only; no physics body is created.");
        } else if (Playing) {
            ImGui::TextDisabled("Changes apply on the next fixed physics step.");
        } else {
            ImGui::TextDisabled("The body is created lazily on the next Play step.");
        }
        if (object.Physics.Motion == PhysicsMotion::Dynamic) {
            ImGui::TextDisabled("%s",
                "Jolt drives Position/Rotation during Play; edits are pushed on resync.");
        } else {
            ImGui::TextDisabled("%s", "The static collider follows editor and script transforms.");
        }
    }

    void DrawObjectInspector(SceneObject& object) {
        char name[256]{};
        std::snprintf(name, sizeof(name), "%s", object.Name().c_str());
        if (ImGui::InputText("Name", name, sizeof(name), ImGuiInputTextFlags_EnterReturnsTrue)) {
            const std::string requested = name;
            if (!requested.empty() && requested != object.Name()) {
                object.SetName(UniqueName(requested));
                RegisterAllObjects();
                Dirty = true;
            }
        }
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
        DrawPhysicsInspector(object);

        const auto& model = object.GetModel();
        if (model) DrawModelMetadata(*model, object.SourcePath, &object, true);
        if (model && !model->Animations.empty() &&
            ImGui::CollapsingHeader("Animations", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (std::size_t index = 0; index < model->Animations.size(); ++index) {
                const AnimationClip& clip = model->Animations[index];
                ImGui::PushID(static_cast<int>(index));
                if (ImGui::Button("Play")) object.PlayAnimationAt(static_cast<int>(index));
                ImGui::SameLine();
                ImGui::Text("%s (%.2fs)", clip.Name.empty() ? "<unnamed>" : clip.Name.c_str(), clip.Duration);
                ImGui::PopID();
            }
            const int active = object.ActiveAnimation();
            if (active >= 0 && active < static_cast<int>(model->Animations.size())) {
                float time = object.AnimationTime();
                const float duration = model->Animations[active].Duration;
                if (ImGui::SliderFloat("Animation time", &time, 0.0f, std::max(0.001f, duration))) {
                    object.SetAnimationTime(time);
                }
                ImGui::TextDisabled("Clip duration: %.3f s", duration);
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
        ImGui::Separator();
        ImGui::TextUnformatted("Skybox");
        ImGui::Checkbox("Enabled", &ActiveScene->SkyboxEnabled);
        ImGui::DragFloat("Intensity", &ActiveScene->SkyboxIntensity, 0.02f, 0.0f, 8.0f);
        ImGui::DragFloat("Rotation (degrees)", &ActiveScene->SkyboxRotationDegrees, 0.5f, -360.0f, 360.0f);
        ImGui::TextDisabled("Panorama: %s", ActiveScene->SkyboxPath.empty()
            ? "procedural gradient" : ActiveScene->SkyboxPath.generic_string().c_str());
        if (ImGui::Button("Choose panorama...")) {
            std::filesystem::path path = ActiveScene->SkyboxPath;
            if (ChooseFile(false,
                L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.dds)\0*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.dds\0All files (*.*)\0*.*\0\0",
                nullptr, path)) {
                ActiveScene->SkyboxPath = ProjectRelativePath(path);
                ActiveScene->SkyboxEnabled = true;
                Dirty = true;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Use procedural sky")) {
            ActiveScene->SkyboxPath.clear();
            ActiveScene->SkyboxEnabled = true;
            Dirty = true;
        }
        ImGui::TextDisabled("Panorama images use equirectangular longitude/latitude mapping.");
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
            ImGui::TextDisabled("WASD/QE, RMB look, Alt+LMB orbit, MMB pan, wheel and F override these values.");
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

    void DrawAssetInspector() {
        ImGui::TextUnformatted("Asset");
        if (SelectedAssetPath.empty()) {
            ImGui::TextDisabled("Select an asset in Asset Browser.");
            return;
        }
        const std::string kindName = AssetCatalog::KindName(SelectedAssetKind);
        const std::string displayName = SelectedAssetPath.filename().generic_string();
        const std::string displayPath = SelectedAssetPath.generic_string();
        ImGui::Text("Type: %s", kindName.c_str());
        ImGui::TextDisabled("Name: %s", displayName.c_str());
        ImGui::TextDisabled("Path: %s", displayPath.c_str());
        if (SelectedAssetKind != AssetKind::Directory) {
            std::error_code code;
            const std::uintmax_t size = std::filesystem::file_size(SelectedAssetPath, code);
            if (!code) {
                const std::string fileSize = FormatByteSize(static_cast<std::uint64_t>(size));
                ImGui::TextDisabled("File size: %s", fileSize.c_str());
            } else {
                ImGui::TextDisabled("File size: unavailable (%s)", code.message().c_str());
            }
        }

        const bool previewing = PreviewVisible && PreviewPath == SelectedAssetPath;
        if (AssetCatalog::IsPreviewable(SelectedAssetKind, SelectedAssetPath)) {
            if (ImGui::Button(previewing ? "Reload Preview" : "Open Preview")) {
                OpenPreview(SelectedAssetPath, SelectedAssetKind);
            }
        }
        if (SelectedAssetKind == AssetKind::Model && ImGui::Button("Place in Scene")) {
            CreateModel(SelectedAssetPath);
        }
        if (SelectedAssetKind == AssetKind::Image && ImGui::Button("Set as Skybox")) {
            ActiveScene->SkyboxPath = ProjectRelativePath(SelectedAssetPath);
            ActiveScene->SkyboxEnabled = true;
            Dirty = true;
            SetStatus("Skybox set to " + SelectedAssetPath.filename().string());
        }
        if (SelectedAssetKind == AssetKind::Scene && ImGui::Button("Open Scene")) {
            RequestOpenScene(SelectedAssetPath);
        }
        if (SelectedAssetKind == AssetKind::Script && ImGui::Button("Edit Script")) {
            OpenScript(SelectedAssetPath);
        }
        if (SelectedAssetKind == AssetKind::Material &&
            !AssetCatalog::IsPreviewable(SelectedAssetKind, SelectedAssetPath)) {
            ImGui::TextWrapped("Wavefront .mtl is an OBJ dependency. Sphere Preview supports Astra .material files.");
        }

        ImGui::Separator();
        if (SelectedAssetKind == AssetKind::Model) {
            const std::shared_ptr<Model> model = previewing && PreviewObject ?
                PreviewObject->GetModel() : nullptr;
            if (model) {
                DrawModelMetadata(*model, PreviewPath, PreviewObject.get(), true, false);
            } else {
                ImGui::TextDisabled("Model metadata is unavailable until Preview loads the asset.");
            }
        } else if (SelectedAssetKind == AssetKind::Image && previewing) {
            if (PreviewImage) {
                ImGui::Text("Dimensions: %ux%u", PreviewImage->Width(), PreviewImage->Height());
                ImGui::Text("Mip levels: %u", PreviewImage->MipLevels());
            } else {
                ImGui::TextDisabled("Image metadata is unavailable because decoding failed.");
            }
        } else if (SelectedAssetKind == AssetKind::Audio && previewing) {
            if (Audio && Audio->IsPreviewLoaded()) {
                const float duration = Audio->PreviewDuration();
                if (duration > 0.0f) ImGui::Text("Duration: %.3f s", duration);
                else ImGui::TextDisabled("Duration: unavailable for this stream");
                const char* state = Audio->IsPreviewPlaying() ? "Playing" :
                    (Audio->IsPreviewPaused() ? "Paused" : "Stopped");
                ImGui::Text("Transport: %s", state);
            } else {
                ImGui::TextDisabled("Audio metadata is unavailable because the stream did not load.");
            }
        } else if (SelectedAssetKind == AssetKind::Material && previewing) {
            const auto& model = PreviewObject ? PreviewObject->GetModel() : nullptr;
            if (model && !model->Materials.empty() && model->Materials.front()) {
                const auto& material = model->Materials.front();
                ImGui::Text("Preview geometry: UV sphere, 32 segments x 16 rings");
                ImGui::TextDisabled("Material: %s", material->Name.c_str());
                ImGui::TextDisabled("Metallic: %.3f | Roughness: %.3f",
                    material->Metallic, material->Roughness);
                ImGui::TextDisabled("Normal strength: %.3f | AO strength: %.3f",
                    material->NormalStrength, material->OcclusionStrength);
                DrawTextureInfo("Albedo", material->AlbedoTexture);
                DrawTextureInfo("Normal", material->NormalTexture);
                DrawTextureInfo("ORM", material->OrmTexture);
                DrawTextureInfo("Emissive", material->EmissiveTexture);
            } else {
                ImGui::TextDisabled("Material metadata is unavailable because loading failed.");
            }
        }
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
        case SelectionKind::Asset:
            DrawAssetInspector();
            break;
        case SelectionKind::None:
        default: {
            ImGui::TextUnformatted("Scene / Project");
            ImGui::TextDisabled("Select an object, light, camera or Audio in Hierarchy,\n"
                "or an asset in Asset Browser.");
            ImGui::TextDisabled("Scene: %s", CurrentScenePath.empty()
                ? "untitled" : CurrentScenePath.generic_string().c_str());
            char script[1024]{};
            std::snprintf(script, sizeof(script), "%s", ActiveScene->ScriptPath.c_str());
            if (ImGui::InputText("Lua script", script, sizeof(script), ImGuiInputTextFlags_EnterReturnsTrue)) {
                ActiveScene->ScriptPath = script;
                Dirty = true;
                ReloadScripts();
            }
            if (ImGui::Button("Choose script...")) {
                std::filesystem::path path = ResolveProjectPath(ActiveScene->ScriptPath);
                if (ChooseFile(false, L"Lua script (*.lua)\0*.lua\0All files (*.*)\0*.*\0\0",
                    L"lua", path)) {
                    ActiveScene->ScriptPath = ProjectRelativePath(path);
                    Dirty = true;
                    ReloadScripts();
                }
            }
            ImGui::Separator();
            ImGui::Text("Renderer targets: %.2f MiB", static_cast<double>(TargetBytes) / (1024.0 * 1024.0));
            ImGui::Text("Cached GPU assets: %.2f MiB", static_cast<double>(AssetBytes) / (1024.0 * 1024.0));
            ImGui::Text("Viewport request: %ux%u", RequestedWidth, RequestedHeight);
            break;
        }
        }
        ImGui::Separator();
        ImGui::TextUnformatted("Status");
        const ImVec4 statusColor = StatusError
            ? ImVec4{1.0f, 0.35f, 0.30f, 1.0f} : ImVec4{0.45f, 0.80f, 0.55f, 1.0f};
        ImGui::PushStyleColor(ImGuiCol_Text, statusColor);
        ImGui::TextWrapped("%s", StatusMessage.c_str());
        ImGui::PopStyleColor();
        ImGui::End();
    }

    bool ObjectBounds(const SceneObject& object, Vec3& center, float& radius) const {
        const auto& model = object.GetModel();
        if (!model) return false;
        Vec3 minimum{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
            std::numeric_limits<float>::max()};
        Vec3 maximum{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
            std::numeric_limits<float>::lowest()};
        bool found = false;
        const Mat4 root = object.RootTransform(1.0f);
        for (std::size_t nodeIndex = 0; nodeIndex < model->Nodes.size(); ++nodeIndex) {
            const int meshIndex = model->Nodes[nodeIndex].Mesh;
            if (meshIndex < 0 || meshIndex >= static_cast<int>(model->Meshes.size())) continue;
            const auto& gpu = model->Meshes[meshIndex].Gpu;
            if (!gpu) continue;
            const Mat4 world = root * object.NodeWorld(static_cast<int>(nodeIndex), 1.0f);
            const BoundingSphere& bounds = gpu->Bounds();
            // Transform all eight sphere-box corners. This is conservative for
            // rotation/scale and gives a stable center even with an offset pivot.
            for (int corner = 0; corner < 8; ++corner) {
                const Vec3 local = bounds.Center + Vec3{
                    (corner & 1) ? bounds.Radius : -bounds.Radius,
                    (corner & 2) ? bounds.Radius : -bounds.Radius,
                    (corner & 4) ? bounds.Radius : -bounds.Radius};
                const Vec3 point = world.TransformPoint(local);
                minimum.x = std::min(minimum.x, point.x);
                minimum.y = std::min(minimum.y, point.y);
                minimum.z = std::min(minimum.z, point.z);
                maximum.x = std::max(maximum.x, point.x);
                maximum.y = std::max(maximum.y, point.y);
                maximum.z = std::max(maximum.z, point.z);
                found = true;
            }
        }
        if (!found) return false;
        center = (minimum + maximum) * 0.5f;
        radius = std::max(0.25f, Length(maximum - minimum) * 0.5f);
        return true;
    }

    void FocusSelection(bool animated = false) {
        Vec3 center = Cameras[0].Target;
        float radius = 2.0f;
        bool hasTarget = false;
        if (Selection == SelectionKind::Object && SelectionIndex < ActiveScene->Objects.size() &&
            ActiveScene->Objects[SelectionIndex]) {
            hasTarget = ObjectBounds(*ActiveScene->Objects[SelectionIndex], center, radius);
        } else if (Selection == SelectionKind::PointLight && SelectionIndex < ActiveScene->PointLights.size()) {
            center = ActiveScene->PointLights[SelectionIndex].Position;
            radius = 1.0f;
            hasTarget = true;
        }
        if (animated && !hasTarget) return;
        if (animated) {
            CameraFlight.Start(Cameras[0], center, radius);
        } else {
            CameraFlight.Cancel();
            EditorCameraController::Focus(Cameras[0], center, radius);
        }
    }

    bool ScreenRay(const ImVec2& mouse, Vec3& origin, Vec3& direction) const {
        return ScreenPointToRay(Cameras[0], {mouse.x, mouse.y},
            {ViewportOrigin.x, ViewportOrigin.y}, {ViewportSize.x, ViewportSize.y},
            origin, direction);
    }

    void PickObject(const ImVec2& mouse) {
        Vec3 nearPosition{};
        Vec3 direction{};
        if (!ScreenRay(mouse, nearPosition, direction)) return;

        float bestDistance = std::numeric_limits<float>::max();
        std::size_t bestIndex = kNoSelection;
        for (std::size_t index = 0; index < ActiveScene->Objects.size(); ++index) {
            const auto& object = ActiveScene->Objects[index];
            if (!object || !object->Visible) continue;
            Vec3 center{};
            float radius = 0.0f;
            if (!ObjectBounds(*object, center, radius)) continue;
            const Vec3 toCenter = center - nearPosition;
            const float projected = Dot(toCenter, direction);
            if (projected < 0.0f) continue;
            const float perpendicularSquared = std::max(0.0f,
                LengthSquared(toCenter) - projected * projected);
            if (perpendicularSquared > radius * radius) continue;
            const float hitDistance = projected - std::sqrt(std::max(0.0f,
                radius * radius - perpendicularSquared));
            if (hitDistance >= 0.0f && hitDistance < bestDistance) {
                bestDistance = hitDistance;
                bestIndex = index;
            }
        }
        Select(bestIndex == kNoSelection ? SelectionKind::None : SelectionKind::Object, bestIndex);
    }

    void UpdateEditorCamera(bool mouseAllowed, bool keyboardAllowed) {
        if (!DeviceInput) return;
        const bool editorViewport = ActiveViewport == 0;
        EditorCameraInput input;
        input.DeltaTime = FrameDelta;
        if (editorViewport) {
            const bool alt = keyboardAllowed && DeviceInput->IsKeyDown(VK_MENU);
            if (mouseAllowed) {
                // ImGui deltas are per render frame. DeviceInput deltas are
                // accumulated for fixed-step Lua and must not be applied repeatedly
                // by the editor on high-refresh-rate displays.
                const ImVec2 delta = ImGui::GetIO().MouseDelta;
                input.MouseDelta = {delta.x, delta.y};
                input.WheelDelta = ImGui::GetIO().MouseWheel;
                input.Fly = DeviceInput->IsMouseDown(1) && !alt;
                input.Orbit = DeviceInput->IsMouseDown(0) && alt;
                input.Pan = DeviceInput->IsMouseDown(2);
            }
            if (keyboardAllowed) {
                input.MoveForward = DeviceInput->IsKeyDown('W');
                input.MoveBackward = DeviceInput->IsKeyDown('S');
                input.MoveLeft = DeviceInput->IsKeyDown('A');
                input.MoveRight = DeviceInput->IsKeyDown('D');
                input.MoveDown = DeviceInput->IsKeyDown('Q');
                input.MoveUp = DeviceInput->IsKeyDown('E');
                input.Fast = DeviceInput->IsKeyDown(VK_SHIFT);
            }
        }

        const Vec3 oldPosition = Cameras[0].Position;
        const Vec3 oldTarget = Cameras[0].Target;
        const bool manualInput = input.Fly || input.Orbit || input.Pan || input.WheelDelta != 0.0f ||
            input.MoveForward || input.MoveBackward || input.MoveLeft || input.MoveRight ||
            input.MoveDown || input.MoveUp;
        if (manualInput) CameraFlight.Cancel();
        const bool focusPressed = editorViewport && keyboardAllowed &&
            ImGui::IsKeyPressed(ImGuiKey_F, false);
        if (focusPressed) FocusSelection();
        if (CameraFlight.Active()) {
            CameraFlight.Update(Cameras[0], FrameDelta);
        } else if (editorViewport && !focusPressed) {
            EditorCameraController::Update(Cameras[0], input);
        }
        if (oldPosition.x != Cameras[0].Position.x || oldPosition.y != Cameras[0].Position.y ||
            oldPosition.z != Cameras[0].Position.z || oldTarget.x != Cameras[0].Target.x ||
            oldTarget.y != Cameras[0].Target.y || oldTarget.z != Cameras[0].Target.z) {
            Dirty = true; // EditorCamera is part of the serialized scene.
        }
    }

    void UpdatePreviewCamera(float aspectRatio) {
        const float horizontal = PreviewDistance * std::cos(PreviewPitch);
        PreviewCamera.Position = {
            horizontal * std::sin(PreviewYaw),
            PreviewDistance * std::sin(PreviewPitch),
            horizontal * std::cos(PreviewYaw)};
        PreviewCamera.Target = {};
        PreviewCamera.Up = {0.0f, 1.0f, 0.0f};
        PreviewCamera.FieldOfViewDegrees = 45.0f;
        PreviewCamera.NearPlane = 0.01f;
        PreviewCamera.FarPlane = 100.0f;
        PreviewCamera.AspectRatio = std::max(0.01f, aspectRatio);
    }

    void ClosePreview() {
        PreviewVisible = false;
        PreviewObject.reset();
        PreviewImage.reset();
        PreviewScene = Scene{};
        PreviewPath.clear();
        PreviewKind = AssetKind::File;
        PreviewTime = 0.0f;
        PreviewClipIndex = 0;
        PreviewPlaying = false;
        if (Audio) Audio->UnloadPreview();
    }

    void InitializeModelPreview(const std::shared_ptr<Model>& loaded) {
        PreviewScene.Sun.Direction = Normalize({-0.45f, -1.0f, -0.35f});
        PreviewScene.Sun.Intensity = 3.0f;
        PreviewScene.AmbientIntensity = 0.75f;
        PreviewScene.SkyColor = {0.32f, 0.45f, 0.68f};
        PreviewScene.GroundColor = {0.12f, 0.10f, 0.08f};
        PreviewScene.SkyboxEnabled = true;
        PreviewScene.SkyboxIntensity = 0.8f;
        PreviewObject = std::make_shared<SceneObject>("Preview", CloneModel(loaded));
        Vec3 center{};
        float radius = 1.0f;
        float scale = 1.0f;
        if (ObjectBounds(*PreviewObject, center, radius) && radius > kEpsilon) scale = 1.5f / radius;
        PreviewObject->SetScale({scale, scale, scale});
        PreviewObject->SetPosition(-center * scale);
        PreviewScene.AddObject(PreviewObject);
        const auto& model = PreviewObject->GetModel();
        if (PreviewKind == AssetKind::Model && model && !model->Animations.empty()) {
            PreviewObject->PlayAnimationAt(0);
        } else {
            PreviewPlaying = false;
        }
        PreviewScene.BeginStep();
        if (!PreviewRenderer) {
            PreviewRenderer = std::make_unique<Renderer>();
            PreviewRenderer->Initialize(*Gfx, *Resources, 512);
            PreviewRenderer->Resize(384, 384);
        }
        UpdatePreviewCamera(1.0f);
    }

    void OpenPreview(const std::filesystem::path& path, AssetKind kind) {
        if (!AssetCatalog::IsPreviewable(kind, path)) return;
        ClosePreview();
        PreviewVisible = true;
        PreviewPath = path;
        PreviewKind = kind;
        SelectedAssetPath = path;
        SelectedAssetKind = kind;
        Select(SelectionKind::Asset);
        PreviewTime = 0.0f;
        PreviewClipIndex = 0;
        PreviewPlaying = true;
        PreviewYaw = 0.65f;
        PreviewPitch = 0.35f;
        PreviewDistance = 4.5f;
        if (kind == AssetKind::Image) {
            PreviewImage = Resources ? Resources->LoadTexture(path, true) : nullptr;
            if (!PreviewImage) SetStatus("Could not decode image preview: " + path.string(), true);
            return;
        }
        if (kind == AssetKind::Audio) {
            if (!Audio || !Audio->LoadPreview(path)) {
                SetStatus("Could not load audio preview (check the file and audio device): " +
                    path.string(), true);
            }
            return;
        }
        std::shared_ptr<Model> loaded;
        if (kind == AssetKind::Material) {
            if (!Materials || !Resources) {
                SetStatus("Material preview services are unavailable: " + path.string(), true);
                return;
            }
            auto material = Materials->Load(path);
            if (!material) {
                SetStatus("Could not load Astra material preview: " + path.string(), true);
                return;
            }
            loaded = Model::CreateSphere(*Resources, material);
        } else {
            if (!Models || !Resources) {
                SetStatus("Model preview services are unavailable: " + path.string(), true);
                return;
            }
            loaded = Models->Load(path);
            if (!loaded) {
                SetStatus("Could not create model preview: " + path.string(), true);
                return;
            }
        }
        InitializeModelPreview(loaded);
    }

    void BuildPreview() {
        if (!ImGui::Begin("Preview", nullptr, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        if (!PreviewVisible) {
            ImGui::TextDisabled("Click a model, .material, image or audio asset in Asset Browser.");
            ImGui::TextDisabled("All asset types use this same Preview panel.");
            ImGui::TextDisabled("Materials appear on a UV sphere; 3D view: drag to orbit, wheel to zoom.");
            ImGui::End();
            return;
        }
        if (ImGui::Button("Clear")) {
            ClosePreview();
            ImGui::End();
            return;
        }
        if (PreviewKind == AssetKind::Image) {
            if (PreviewImage) {
                const float imageWidth = static_cast<float>(PreviewImage->Width());
                const float imageHeight = static_cast<float>(PreviewImage->Height());
                const ImVec2 available = ImGui::GetContentRegionAvail();
                const float maxWidth = std::max(32.0f, available.x);
                const float maxHeight = std::max(32.0f, available.y);
                const Vec2 fitted = FitSizeToBox(imageWidth, imageHeight, maxWidth, maxHeight);
                if (fitted.x < available.x) {
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (available.x - fitted.x) * 0.5f);
                }
                ImGui::Image(TextureRef(PreviewImage->View()), {fitted.x, fitted.y});
            } else {
                ImGui::TextDisabled("Image is unavailable. See Inspector status and astra.log.");
            }
            ImGui::End();
            return;
        }

        if (PreviewKind == AssetKind::Audio) {
            const bool loaded = Audio && Audio->IsPreviewLoaded();
            ImGui::BeginDisabled(!loaded);
            if (ImGui::Button("Play") && Audio && !Audio->PlayPreview()) {
                SetStatus("Could not play audio preview: " + PreviewPath.string(), true);
            }
            ImGui::SameLine();
            if (ImGui::Button("Pause") && Audio) Audio->PausePreview();
            ImGui::SameLine();
            if (ImGui::Button("Stop") && Audio) Audio->StopPreview();
            ImGui::EndDisabled();
            if (!loaded) {
                ImGui::TextDisabled("Audio stream is unavailable. See Inspector status and astra.log.");
                ImGui::End();
                return;
            }
            const char* state = Audio->IsPreviewPlaying() ? "Playing" :
                (Audio->IsPreviewPaused() ? "Paused" : "Stopped");
            ImGui::Text("State: %s", state);
            const float duration = Audio->PreviewDuration();
            float time = Audio->PreviewTime();
            ImGui::BeginDisabled(duration <= 0.0f);
            if (ImGui::SliderFloat("Seek", &time, 0.0f, std::max(0.001f, duration))) {
                Audio->SeekPreview(time);
            }
            ImGui::EndDisabled();
            ImGui::Text("Time: %.3f / %.3f s", Audio->PreviewTime(), duration);
            if (duration <= 0.0f) ImGui::TextDisabled("Duration and seeking are unavailable for this stream.");
            float volume = Audio->PreviewVolume();
            if (ImGui::SliderFloat("Volume", &volume, 0.0f, 1.0f)) {
                Audio->SetPreviewVolume(volume);
            }
            ImGui::TextDisabled("Independent of scene music and simulation pause.");
            ImGui::End();
            return;
        }

        if ((PreviewKind == AssetKind::Model || PreviewKind == AssetKind::Material) &&
            PreviewObject && PreviewRenderer) {
            const auto& model = PreviewObject->GetModel();
            if (model && !model->Animations.empty()) {
                std::vector<const char*> names;
                for (const auto& clip : model->Animations) names.push_back(clip.Name.c_str());
                if (ImGui::Combo("Animation clip", &PreviewClipIndex, names.data(),
                    static_cast<int>(names.size()))) {
                    PreviewObject->PlayAnimationAt(PreviewClipIndex);
                    PreviewTime = 0.0f;
                    PreviewPlaying = true;
                }
                if (ImGui::Button(PreviewPlaying ? "Pause" : "Play")) PreviewPlaying = !PreviewPlaying;
                ImGui::SameLine();
                if (ImGui::Button("Restart")) {
                    PreviewTime = 0.0f;
                    PreviewObject->SetAnimationTime(0.0f);
                    PreviewPlaying = true;
                }
                const float duration = model->Animations[PreviewClipIndex].Duration;
                float time = PreviewObject->AnimationTime();
                if (ImGui::SliderFloat("Preview time", &time, 0.0f, std::max(0.001f, duration))) {
                    PreviewObject->SetAnimationTime(time);
                    PreviewTime = PreviewObject->AnimationTime();
                    PreviewPlaying = false;
                }
                if (PreviewPlaying) {
                    PreviewScene.BeginStep();
                    PreviewScene.Update(FrameDelta);
                    PreviewTime = PreviewObject->AnimationTime();
                }
                ImGui::TextDisabled("Time %.3f / %.3f s", PreviewTime, duration);
            }
            if (ImGui::Button("Reset view")) {
                PreviewYaw = 0.65f;
                PreviewPitch = 0.35f;
                PreviewDistance = 4.5f;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("LMB orbit / wheel zoom");
            const ImVec2 available = ImGui::GetContentRegionAvail();
            const ImVec2 imageSize = {
                std::max(32.0f, std::min(1024.0f, std::floor(available.x))),
                std::max(32.0f, std::min(1024.0f, std::floor(available.y)))
            };
            const auto width = static_cast<std::uint32_t>(imageSize.x);
            const auto height = static_cast<std::uint32_t>(imageSize.y);
            if (PreviewRenderer->OutputWidth() != width || PreviewRenderer->OutputHeight() != height) {
                PreviewRenderer->Resize(width, height);
            }
            UpdatePreviewCamera(imageSize.x / imageSize.y);
            PreviewRenderer->Render(PreviewScene, PreviewCamera, 1.0f,
                static_cast<float>(ImGui::GetTime()));
            if (PreviewRenderer->Output()) {
                ImGui::Image(TextureRef(PreviewRenderer->Output()), imageSize);
                if (ImGui::IsItemHovered() && ImGui::IsMouseDragging(0)) {
                    const ImVec2 delta = ImGui::GetIO().MouseDelta;
                    PreviewYaw -= delta.x * 0.008f;
                    PreviewPitch = std::max(-1.35f, std::min(1.35f, PreviewPitch + delta.y * 0.008f));
                }
                if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f) {
                    PreviewDistance = std::max(1.8f, std::min(40.0f,
                        PreviewDistance * std::pow(0.9f, ImGui::GetIO().MouseWheel)));
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Drag to orbit; wheel to zoom; aspect %.3f", PreviewCamera.AspectRatio);
                }
            }
        } else {
            ImGui::TextDisabled("%s preview is unavailable. See Inspector status and astra.log.",
                PreviewKind == AssetKind::Material ? "Material" : "Model");
        }
        ImGui::End();
    }

    void BuildScriptEditor() {
        if (!ScriptEditorVisible) return;
        if (ScriptEditorFocusRequested) {
            if (PreviewDockId != 0) ImGui::SetNextWindowDockID(PreviewDockId, ImGuiCond_Always);
            ImGui::SetNextWindowFocus();
            ScriptEditorFocusRequested = false;
        }
        ImGui::SetNextWindowSize({560.0f, 420.0f}, ImGuiCond_FirstUseEver);
        const bool begun = ImGui::Begin("Script Editor", nullptr, ImGuiWindowFlags_NoCollapse);
        ScriptEditorFocused = ImGui::IsWindowFocused();
        if (!begun) {
            ImGui::End();
            return;
        }

        ImGui::BeginDisabled(Script.Dirty());
        if (ImGui::Button("Open...")) {
            std::filesystem::path path = Script.IsOpen() ? Script.Path() : ProjectRoot / "scripts";
            if (ChooseFile(false, L"Lua script (*.lua)\0*.lua\0All files (*.*)\0*.*\0\0",
                L"lua", path)) {
                OpenScript(path);
            }
        }
        ImGui::EndDisabled();
        if (Script.Dirty() && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Save or Discard & Reload before opening another file");
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!Script.IsOpen());
        if (ImGui::Button("Save")) SaveScript();
        ImGui::EndDisabled();
        if (Script.IsOpen() && ImGui::IsItemHovered()) ImGui::SetTooltip("Ctrl+S saves this script without executing it");
        ImGui::SameLine();
        ImGui::BeginDisabled(!Script.IsOpen());
        if (ImGui::Button(Script.Dirty() ? "Discard & Reload" : "Reload")) {
            const bool discarded = Script.Dirty();
            std::string error;
            if (Script.Reload(error)) {
                SetStatus(std::string(discarded ? "Discarded edits and reloaded " : "Reloaded ") +
                    Script.Path().filename().string());
            } else {
                SetStatus(error, true);
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(Script.IsOpen() && Script.Dirty());
        if (ImGui::Button("Close")) {
            ScriptEditorVisible = false;
            ScriptEditorFocused = false;
            Script.Close();
        }
        ImGui::EndDisabled();
        if (Script.Dirty() && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Save or Discard & Reload before closing");
        }
        if (!ScriptEditorVisible) {
            ImGui::End();
            return;
        }

        if (!Script.IsOpen()) {
            ImGui::Separator();
            ImGui::TextDisabled("Double-click a .lua asset in Asset Browser or use Open....");
            ImGui::TextDisabled("Editing and Save never execute Lua. Reload Scene Script is explicit.");
            ImGui::End();
            return;
        }

        const std::string displayName = Script.Path().filename().generic_string();
        const std::string displayPath = Script.Path().generic_string();
        ImGui::TextDisabled("%s%s", displayName.c_str(), Script.Dirty() ? " *" : "");
        ImGui::TextDisabled("Path: %s", displayPath.c_str());
        ImGui::Separator();
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const ImVec2 editorSize{
            std::max(32.0f, available.x),
            std::max(120.0f, available.y - 62.0f)};
        ScriptInputTextMultiline("##LuaSource", Script.Text(), editorSize);
        ImGui::TextDisabled("%zu byte(s) | %s", Script.Text().size(),
            Script.Dirty() ? "Modified" : "Saved");

        const bool canReloadScene = SceneUsesOpenScript() && !Script.Dirty();
        ImGui::BeginDisabled(!canReloadScene);
        if (ImGui::Button("Reload Scene Script")) {
            if (ReloadScripts()) {
                SetStatus("Reloaded scene script " + Script.Path().filename().string());
            }
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip(canReloadScene
                ? "Reset Lua state and execute the saved scene chunk"
                : (Script.Dirty() ? "Save the script before reloading the scene" :
                    "Assign this file as Scene / Project -> Lua script first"));
        }
        ImGui::End();
    }

    std::shared_ptr<Texture> GetAssetThumbnail(const AssetEntry& entry) {
        if (entry.Kind != AssetKind::Image || !Resources) return nullptr;
        const std::string key = entry.FullPath.lexically_normal().generic_string();
        if (const auto found = AssetThumbnails.find(key); found != AssetThumbnails.end()) {
            return found->second;
        }
        if (AssetThumbnailFailures.find(key) != AssetThumbnailFailures.end()) return nullptr;
        auto texture = Resources->LoadTexture(entry.FullPath, true);
        if (!texture) {
            AssetThumbnailFailures.insert(key);
            return nullptr;
        }
        AssetThumbnails.emplace(key, texture);
        return texture;
    }

    std::shared_ptr<Texture> DrawAssetTile(const AssetEntry& entry, const std::string& display,
        const ImVec2& minimum, const ImVec2& maximum) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImVec2 iconMinimum{minimum.x + 5.0f, minimum.y + 4.0f};
        const ImVec2 iconMaximum{maximum.x - 5.0f, minimum.y + 58.0f};
        auto thumbnail = GetAssetThumbnail(entry);
        if (thumbnail && thumbnail->View()) {
            drawList->AddRectFilled(iconMinimum, iconMaximum, IM_COL32(18, 22, 27, 255), 4.0f);
            const Vec2 fitted = FitSizeToBox(static_cast<float>(thumbnail->Width()),
                static_cast<float>(thumbnail->Height()), iconMaximum.x - iconMinimum.x - 6.0f,
                iconMaximum.y - iconMinimum.y - 6.0f);
            const ImVec2 center{(iconMinimum.x + iconMaximum.x) * 0.5f,
                (iconMinimum.y + iconMaximum.y) * 0.5f};
            const ImVec2 imageMinimum{center.x - fitted.x * 0.5f, center.y - fitted.y * 0.5f};
            const ImVec2 imageMaximum{center.x + fitted.x * 0.5f, center.y + fitted.y * 0.5f};
            drawList->AddImage(TextureRef(thumbnail->View()), imageMinimum, imageMaximum);
            drawList->AddRect(iconMinimum, iconMaximum, IM_COL32(70, 145, 115, 255), 4.0f, 1.0f);
        } else {
            DrawAssetTypeIcon(entry.Kind, drawList, iconMinimum, iconMaximum);
        }

        const ImVec4 clipRectangle{minimum.x + 3.0f, minimum.y + 62.0f,
            maximum.x - 3.0f, maximum.y - 3.0f};
        drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {minimum.x + 4.0f, minimum.y + 62.0f},
            IM_COL32(225, 230, 235, 255), display.c_str(), display.c_str() + display.size(),
            std::max(1.0f, maximum.x - minimum.x - 8.0f), &clipRectangle);
        return thumbnail;
    }

    void BuildAssetBrowser() {
        if (!ImGui::Begin("Asset Browser", nullptr, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        if (ImGui::Button("Refresh")) {
            Catalog.Refresh();
            // The previous frame has already been submitted. Release cached
            // textures between frames so unreferenced images can be decoded again.
            AssetThumbnails.clear();
            AssetThumbnailFailures.clear();
            SetStatus(Catalog.LastError().empty() ? "Asset Browser refreshed" : Catalog.LastError(),
                !Catalog.LastError().empty());
        }
        ImGui::SameLine();
        if (ImGui::Button("Up") && !AssetDirectory.empty()) AssetDirectory = AssetDirectory.parent_path();
        ImGui::SameLine();
        ImGui::TextDisabled("Root: %s", Catalog.Root().generic_string().c_str());
        ImGui::InputTextWithHint("##AssetFilter", "Search assets...", AssetFilter, sizeof(AssetFilter));
        ImGui::SameLine();
        const char* kinds[] = {"All", "Models", "Images", "Scenes", "Scripts", "Audio", "Materials"};
        ImGui::SetNextItemWidth(120.0f);
        ImGui::Combo("##AssetKind", &AssetKindFilter, kinds, 7);
        ImGui::TextDisabled("Folder: /%s", AssetDirectory.generic_string().c_str());
        ImGui::Separator();

        const std::string filter = AssetFilter;
        auto lower = [](std::string value) {
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
                return static_cast<char>(std::tolower(character));
            });
            return value;
        };
        const std::string filterLower = lower(filter);
        const bool searching = !filterLower.empty() || AssetKindFilter != 0;
        auto kindMatches = [](AssetKind kind, int filterKind) {
            if (filterKind == 0) return true;
            switch (filterKind) {
            case 1: return kind == AssetKind::Model;
            case 2: return kind == AssetKind::Image;
            case 3: return kind == AssetKind::Scene;
            case 4: return kind == AssetKind::Script;
            case 5: return kind == AssetKind::Audio;
            case 6: return kind == AssetKind::Material;
            default: return true;
            }
        };

        ImGui::BeginChild("AssetList", {0.0f, 0.0f}, true);
        const int columns = std::max(1, static_cast<int>(std::floor(
            std::max(1.0f, ImGui::GetContentRegionAvail().x) / 112.0f)));
        if (ImGui::BeginTable("AssetGrid", columns, ImGuiTableFlags_SizingStretchSame)) {
            for (const auto& entry : Catalog.Entries()) {
                const std::filesystem::path relative(entry.RelativePath);
                const bool inCurrentFolder = relative.parent_path().lexically_normal() == AssetDirectory;
                if (!searching && !inCurrentFolder) continue;
                if (searching && entry.Directory) {
                    // Type filters show files only. A text-only search may still
                    // show matching folders for quick navigation.
                    if (AssetKindFilter != 0) continue;
                    if (!filterLower.empty() &&
                        lower(relative.filename().generic_string()).find(filterLower) == std::string::npos) continue;
                }
                if (!kindMatches(entry.Kind, AssetKindFilter) && !entry.Directory) continue;
                const std::string display = searching ? entry.RelativePath : relative.filename().generic_string();
                if (!filterLower.empty() && !entry.Directory &&
                    lower(display).find(filterLower) == std::string::npos) continue;

                ImGui::TableNextColumn();
                ImGui::PushID(entry.RelativePath.c_str());
                const bool selected = SelectedAssetPath == entry.FullPath;
                const bool clicked = ImGui::Selectable("##AssetTile", selected,
                    ImGuiSelectableFlags_AllowDoubleClick, {0.0f, 96.0f});
                const ImVec2 tileMinimum = ImGui::GetItemRectMin();
                const ImVec2 tileMaximum = ImGui::GetItemRectMax();
                const bool hovered = ImGui::IsItemHovered();
                std::shared_ptr<Texture> thumbnail;
                if (ImGui::IsRectVisible(tileMinimum, tileMaximum)) {
                    thumbnail = DrawAssetTile(entry, display, tileMinimum, tileMaximum);
                }
                if (clicked) {
                    const bool doubleClicked = ImGui::IsMouseDoubleClicked(0);
                    SelectedAssetPath = entry.FullPath;
                    SelectedAssetKind = entry.Kind;
                    Select(SelectionKind::Asset);
                    if (entry.Directory) {
                        if (doubleClicked) {
                            AssetDirectory = relative;
                            SelectedAssetPath.clear();
                            SelectedAssetKind = AssetKind::File;
                            Select(SelectionKind::None);
                        }
                    } else if (AssetCatalog::IsPreviewable(entry.Kind, entry.FullPath)) {
                        // The first click already opened the preview. Do not reload
                        // it again when the second click completes a double-click.
                        if (!doubleClicked) OpenPreview(entry.FullPath, entry.Kind);
                    } else if (entry.Kind == AssetKind::Scene && doubleClicked) {
                        RequestOpenScene(entry.FullPath);
                    } else if (entry.Kind == AssetKind::Script && doubleClicked) {
                        OpenScript(entry.FullPath);
                    }
                }
                if (!entry.Directory && ImGui::BeginDragDropSource()) {
                    const std::string payload = entry.FullPath.string();
                    ImGui::SetDragDropPayload("ASTRA_ASSET_PATH", payload.c_str(), payload.size() + 1);
                    ImGui::Text("Drag %s", entry.RelativePath.c_str());
                    ImGui::EndDragDropSource();
                }
                if (hovered) {
                    const std::string kindName = AssetCatalog::KindName(entry.Kind);
                    const std::string typeAndSize = entry.Directory ? kindName :
                        kindName + " | " + FormatByteSize(entry.Size);
                    std::string action = "Click to inspect";
                    if (entry.Directory || entry.Kind == AssetKind::Scene) {
                        action = "Click to inspect; double-click to open";
                    } else if (entry.Kind == AssetKind::Script) {
                        action = "Click to inspect; double-click to edit";
                    } else if (entry.Kind == AssetKind::Material &&
                        !AssetCatalog::IsPreviewable(entry.Kind, entry.FullPath)) {
                        action = "Click to inspect; sphere Preview requires an Astra .material file";
                    } else if (AssetCatalog::IsPreviewable(entry.Kind, entry.FullPath)) {
                        action = entry.Kind == AssetKind::Model ? "Click to preview; drag to Scene" :
                            (entry.Kind == AssetKind::Material ?
                                "Click to preview on a sphere" : "Click to preview");
                    }
                    if (thumbnail) {
                        ImGui::SetTooltip("%s\n%s\n%ux%u texture\n%s",
                            typeAndSize.c_str(), entry.FullPath.generic_string().c_str(),
                            thumbnail->Width(), thumbnail->Height(), action.c_str());
                    } else {
                        ImGui::SetTooltip("%s\n%s\n%s", typeAndSize.c_str(),
                            entry.FullPath.generic_string().c_str(), action.c_str());
                    }
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();
        ImGui::End();
    }

    void Build() {
        if (!FrameActive) return;
        ScriptEditorFocused = false;
        GizmoInteractedThisFrame = false;
        HoveredGizmoAxis = GizmoAxis::None;
        BuildDockSpace();
        BuildToolbar();
        BuildHierarchy();
        BuildViewport();
        BuildInspector();
        BuildAssetBrowser();
        BuildPreview();
        BuildScriptEditor();

        ImGuiIO& io = ImGui::GetIO();
        const bool saveScriptShortcut = ScriptEditorFocused && Script.IsOpen() && io.KeyCtrl &&
            ImGui::IsKeyPressed(ImGuiKey_S, false);
        if (saveScriptShortcut) {
            SaveScript();
        } else if (!io.WantTextInput && !GizmoInteractedThisFrame) {
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
                if (io.KeyShift) SaveSceneAs();
                else SaveScene();
            }
            if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) DuplicateSelected();
            if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) DeleteSelected();
        }
        if (ImGui::IsAnyItemActive() && ImGui::IsMouseDown(0) && !ScriptEditorFocused) Dirty = true;
        if (ViewportMouseOwner && !ImGui::IsAnyMouseDown()) ViewportMouseOwner = false;
        const bool clickedViewport = !GizmoInteractedThisFrame && ViewportHovered &&
            (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2));
        if (clickedViewport) ViewportMouseOwner = true;
        const bool mouseCaptureBlocked = io.WantCaptureMouse &&
            !ViewportHovered && !ViewportMouseOwner;
        const bool mouseAllowed = !GizmoInteractedThisFrame && !io.WantTextInput && !mouseCaptureBlocked &&
            (ViewportMouseOwner || (ViewportHovered && !ImGui::IsAnyMouseDown()));
        // Scene is itself an ImGui window, so io.WantCaptureMouse alone would
        // disable the viewport. Mouse ownership below is viewport-specific;
        // keyboard input is deliberately limited to the hovered viewport.
        // Scene is an editor surface, not a text widget. WantCaptureKeyboard
        // can remain set by a docked ImGui window and must not disable WASD.
        const bool keyboardAllowed = !GizmoInteractedThisFrame && ViewportHovered && !io.WantTextInput;
        if (clickedViewport && ActiveViewport == 0 && ImGui::IsMouseClicked(0) &&
            DeviceInput && !DeviceInput->IsKeyDown(VK_MENU)) {
            PickObject(ImGui::GetMousePos());
            if (ImGui::IsMouseDoubleClicked(0) && Selection == SelectionKind::Object) {
                FocusSelection(true);
            }
        }
        UpdateEditorCamera(mouseAllowed, keyboardAllowed);
        const bool gameViewport = ActiveViewport == 1;
        Scripts->SetInputEnabled(Playing && gameViewport && keyboardAllowed,
            Playing && gameViewport && mouseAllowed);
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

void Editor::SetSceneServices(ResourceManager& resources, ModelLoader& modelLoader,
    MaterialSystem& materials) {
    m_impl->SetSceneServices(resources, modelLoader, materials);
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

bool Editor::ConsumeSceneResetRequest() {
    const bool requested = m_impl->SceneResetRequested;
    m_impl->SceneResetRequested = false;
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
