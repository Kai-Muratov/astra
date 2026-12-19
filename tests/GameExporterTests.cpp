#include "editor/GameExporter.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "scene/SceneSerializer.h"

#ifndef ASTRA_TEST_DATA_DIR
#define ASTRA_TEST_DATA_DIR "tests/data"
#endif

namespace {
int failures = 0;
void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}
void Write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}
std::string Read(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}
}

int main() {
    using namespace astra;
    const auto root = std::filesystem::temp_directory_path() /
        ("astra-export-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    const auto project = root / "project";
    const auto external = root / "external";
    const auto otherExternal = root / "other-external";
    const auto output = root / "build" / "game";
    Write(project / "editor" / "astra.exe", "fake PE for portable export test");
    Write(project / "editor" / "libstdc++-6.dll", "runtime");
    Write(project / "editor" / "D3DCOMPILER_47.dll", "compiler");
    Write(project / "assets" / "shaders" / "Pbr.hlsl", "pbr");
    Write(project / "assets" / "shaders" / "Skybox.hlsl", "sky");
    Write(project / "assets" / "images" / "project.png", "image");
    Write(project / "scripts" / "game.lua", "function on_update(dt) end");
    Write(project / "third_party" / "joltphysics-LICENSE.txt", "Jolt MIT notice\n");
    Write(project / "models" / "relative.obj", "object relative");
    Write(project / "models" / "relative.mtl", "newmtl relative");
    Write(project / "models" / "relative.bin", "relative buffer");
    Write(project / "assets" / "models" / "absolute.obj", "absolute project model");
    Write(project / "assets" / "models" / "absolute.mtl", "absolute project material");
    Write(external / "hero.fbx", "model");
    Write(external / "hero.mtl", "newmtl hero");
    Write(external / "hero.bin", "binary buffer");
    Write(external / "Textures" / "albedo.png", "albedo");
    Write(external / "hero.png", "normal");
    Write(external / "sky.png", "sky");
    Write(external / "external.lua", "function on_start() end");
    Write(otherExternal / "hero.fbx", "other model");
    Write(otherExternal / "hero.mtl", "other material");
    Write(otherExternal / "Textures" / "albedo.png", "other albedo");

    GameExportRequest request;
    request.ExecutablePath = project / "editor" / "astra.exe";
    request.ProjectRoot = project;
    request.OutputDirectory = output;
    request.Scene.ScriptPath = (external / "external.lua").string();
    request.Scene.SkyboxPath = (external / "sky.png").string();
    SceneObjectData object;
    object.Name = "hero";
    object.ModelPath = (external / "hero.fbx").string();
    object.Physics.Enabled = true;
    object.Physics.Shape = PhysicsShape::Sphere;
    object.Physics.Motion = PhysicsMotion::Dynamic;
    object.Physics.Radius = 0.75f;
    object.Physics.Mass = 2.0f;
    object.Physics.AllowSleeping = false;
    SceneMaterialData material;
    material.AlbedoTexture = (external / "Textures" / "albedo.png").string();
    material.NormalTexture = "assets/images/project.png";
    material.EmissiveTexture = (project / "assets" / "images" / "project.png").string();
    object.Materials.push_back(material);
    request.Scene.Objects.push_back(object);
    SceneObjectData relativeObject;
    relativeObject.Name = "relative";
    relativeObject.ModelPath = "models/relative.obj";
    request.Scene.Objects.push_back(relativeObject);
    SceneObjectData absoluteProjectObject;
    absoluteProjectObject.Name = "absolute-project";
    absoluteProjectObject.ModelPath = (project / "assets" / "models" / "absolute.obj").string();
    request.Scene.Objects.push_back(absoluteProjectObject);
    SceneObjectData otherExternalObject;
    otherExternalObject.Name = "other-external";
    otherExternalObject.ModelPath = (otherExternal / "hero.fbx").string();
    request.Scene.Objects.push_back(otherExternalObject);
    SceneObjectData normalizedExternalObject = object;
    normalizedExternalObject.Name = "normalized-external";
    normalizedExternalObject.ModelPath = (external / "nested" / ".." / "hero.fbx").string();
    request.Scene.Objects.push_back(normalizedExternalObject);

    const GameExportResult result = GameExporter::Export(request);
    if (!result.Error.empty()) std::cerr << result.Error << '\n';
    Expect(result.Success, "game export succeeds");
    Expect(std::filesystem::is_regular_file(output / "Game.exe"), "export writes Game.exe");
    Expect(std::filesystem::is_regular_file(output / "scene.astscene"), "export writes scene");
    Expect(std::filesystem::is_regular_file(output / "game.launch"), "export writes game launch marker");
    Expect(Read(output / "third_party" / "joltphysics-LICENSE.txt") == "Jolt MIT notice\n",
        "export includes the static Jolt license notice");
    std::ifstream launch(output / "game.launch");
    std::string launchLine;
    std::getline(launch, launchLine);
    Expect(launchLine == "scene.astscene", "game launch marker names the exported scene");
    Expect(std::filesystem::is_regular_file(output / "libstdc++-6.dll") &&
        std::filesystem::is_regular_file(output / "D3DCOMPILER_47.dll"), "export copies runtime DLLs");
    Expect(std::filesystem::is_regular_file(output / "assets" / "shaders" / "Pbr.hlsl"),
        "export copies shader directory");

    SceneData exported;
    std::string error;
    Expect(SceneSerializer::Load(output / "scene.astscene", exported, error), "exported scene loads: " + error);
    Expect(!exported.ScriptPath.empty() && !std::filesystem::path(exported.ScriptPath).is_absolute(),
        "external script path becomes project-relative");
    Expect(!exported.SkyboxPath.empty() && !std::filesystem::path(exported.SkyboxPath).is_absolute(),
        "external skybox path becomes project-relative");
    if (!exported.Objects.empty()) {
        const auto& exportedObject = exported.Objects[0];
        Expect(!std::filesystem::path(exportedObject.ModelPath).is_absolute(),
            "external model path becomes project-relative");
        Expect(std::filesystem::is_regular_file(output / exportedObject.ModelPath),
            "rewritten model path exists in export");
        Expect(exportedObject.Physics.Enabled &&
            exportedObject.Physics.Shape == PhysicsShape::Sphere &&
            exportedObject.Physics.Motion == PhysicsMotion::Dynamic &&
            std::fabs(exportedObject.Physics.Radius - 0.75f) < 1.0e-5f &&
            std::fabs(exportedObject.Physics.Mass - 2.0f) < 1.0e-5f &&
            !exportedObject.Physics.AllowSleeping,
            "exported scene preserves physics properties");
        Expect(std::filesystem::is_regular_file(
            (output / exportedObject.ModelPath).parent_path() / "Textures" / "albedo.png"),
            "local model texture relative layout is preserved");
        Expect(std::filesystem::is_regular_file(
            (output / exportedObject.ModelPath).parent_path() / "hero.mtl") &&
            std::filesystem::is_regular_file(
                (output / exportedObject.ModelPath).parent_path() / "hero.bin"),
            "OBJ MTL and glTF binary sidecars are preserved");
        if (!exportedObject.Materials.empty()) {
            Expect(!std::filesystem::path(exportedObject.Materials[0].AlbedoTexture).is_absolute(),
                "external material texture path becomes project-relative");
            Expect(exportedObject.Materials[0].NormalTexture == "assets/images/project.png",
                "existing project-relative material path is retained");
        }
    }
    bool relativeSidecars = false;
    for (const auto& exportedObject : exported.Objects) {
        if (exportedObject.Name != "relative") continue;
        const auto directory = (output / exportedObject.ModelPath).parent_path();
        relativeSidecars = std::filesystem::is_regular_file(directory / "relative.mtl") &&
            std::filesystem::is_regular_file(directory / "relative.bin");
    }
    Expect(relativeSidecars, "project-relative models outside assets also retain sidecars");

    std::string normalizedModelPath;
    for (const auto& exportedObject : exported.Objects) {
        if (exportedObject.Name == "normalized-external") normalizedModelPath = exportedObject.ModelPath;
    }
    Expect(!normalizedModelPath.empty() && normalizedModelPath == exported.Objects.front().ModelPath,
        "equivalent absolute model spellings share one normalized export destination");

    // Isolate the non-canonical spelling so the hero object's sidecar copy
    // cannot hide a failed scan of nested/../hero.fbx itself.
    GameExportRequest normalizedOnly = request;
    normalizedOnly.OutputDirectory = root / "normalized-game";
    normalizedOnly.Scene.Objects.clear();
    normalizedOnly.Scene.Objects.push_back(normalizedExternalObject);
    const GameExportResult normalizedResult = GameExporter::Export(normalizedOnly);
    Expect(normalizedResult.Success, "normalized absolute model exports independently: " + normalizedResult.Error);
    SceneData normalizedExported;
    Expect(SceneSerializer::Load(normalizedOnly.OutputDirectory / "scene.astscene", normalizedExported, error),
        "normalized absolute export scene loads: " + error);
    if (!normalizedExported.Objects.empty()) {
        const auto directory = (normalizedOnly.OutputDirectory / normalizedExported.Objects[0].ModelPath).parent_path();
        Expect(Read(directory / "hero.mtl") == "newmtl hero",
            "normalized absolute model retains its own MTL sidecar");
        Expect(Read(directory / "Textures" / "albedo.png") == "albedo",
            "normalized absolute model retains its own texture sidecar");
    }

    for (const auto& exportedObject : exported.Objects) {
        if (exportedObject.Name != "hero" && exportedObject.Name != "other-external") continue;
        const auto directory = (output / exportedObject.ModelPath).parent_path();
        const std::string expectedMaterial = exportedObject.Name == "hero" ? "newmtl hero" : "other material";
        const std::string expectedAlbedo = exportedObject.Name == "hero" ? "albedo" : "other albedo";
        Expect(Read(directory / "hero.mtl") == expectedMaterial,
            "absolute models in different directories keep independent MTL sidecars");
        Expect(Read(directory / "Textures" / "albedo.png") == expectedAlbedo,
            "absolute models in different directories keep independent texture sidecars");
    }

    Write(external / "hero.fbx", "updated external model");
    Write(external / "hero.mtl", "updated external material");
    Write(external / "Textures" / "albedo.png", "updated external albedo");
    Write(external / "external.lua", "updated external script");
    Write(project / "models" / "relative.obj", "updated relative model");
    Write(project / "models" / "relative.mtl", "updated relative material");
    Write(project / "assets" / "images" / "project.png", "updated project image");
    Write(project / "assets" / "models" / "absolute.obj", "updated absolute project model");
    Write(project / "assets" / "models" / "absolute.mtl", "updated absolute project material");
    const GameExportResult repeated = GameExporter::Export(request);
    Expect(repeated.Success, "repeating an export into the same directory succeeds: " + repeated.Error);
    Expect(Read(output / exported.ScriptPath) == "updated external script",
        "repeat export refreshes an external script");
    if (!exported.Objects.empty()) {
        const auto& externalObject = exported.Objects[0];
        const auto externalDirectory = (output / externalObject.ModelPath).parent_path();
        Expect(Read(output / externalObject.ModelPath) == "updated external model",
            "repeat export refreshes an external model");
        Expect(Read(externalDirectory / "hero.mtl") == "updated external material",
            "repeat export refreshes an external model sidecar");
        if (!externalObject.Materials.empty()) {
            Expect(Read(output / externalObject.Materials[0].AlbedoTexture) == "updated external albedo",
                "repeat export refreshes an external material texture");
            Expect(Read(output / externalObject.Materials[0].EmissiveTexture) == "updated project image",
                "repeat export refreshes an absolute in-project texture at its imported destination");
        }
    }
    for (const auto& exportedObject : exported.Objects) {
        if (exportedObject.Name != "absolute-project") continue;
        const auto directory = (output / exportedObject.ModelPath).parent_path();
        Expect(Read(output / exportedObject.ModelPath) == "updated absolute project model",
            "repeat export refreshes an absolute in-project model at its imported destination");
        Expect(Read(directory / "absolute.mtl") == "updated absolute project material",
            "repeat export refreshes an absolute in-project model sidecar");
    }
    for (const auto& exportedObject : exported.Objects) {
        if (exportedObject.Name != "relative") continue;
        const auto directory = (output / exportedObject.ModelPath).parent_path();
        Expect(Read(output / exportedObject.ModelPath) == "updated relative model",
            "repeat export refreshes a loose project model");
        Expect(Read(directory / "relative.mtl") == "updated relative material",
            "repeat export refreshes a loose project sidecar");
    }

    for (const auto& file : result.Files) {
        Expect(!file.empty(), "export result records copied files");
    }

    GameExportRequest unsafe = request;
    unsafe.OutputDirectory = project / "assets" / "export";
    Expect(!GameExporter::Export(unsafe).Success, "export rejects recursion into project assets");

    GameExportRequest escaping = request;
    escaping.OutputDirectory = root / "escaping";
    escaping.Scene.Objects[0].ModelPath = "../outside.fbx";
    Expect(!GameExporter::Export(escaping).Success, "export rejects paths escaping the project root");

    const auto many = root / "many";
    Write(many / "many.obj", "object many");
    for (int index = 0; index < 257; ++index) {
        Write(many / ("dependency-" + std::to_string(index) + ".png"), "pixel");
    }
    GameExportRequest tooMany = request;
    tooMany.OutputDirectory = root / "too-many";
    tooMany.Scene.ScriptPath.clear();
    tooMany.Scene.SkyboxPath.clear();
    tooMany.Scene.Objects.clear();
    SceneObjectData manyObject;
    manyObject.Name = "many";
    manyObject.ModelPath = (many / "many.obj").string();
    tooMany.Scene.Objects.push_back(manyObject);
    const GameExportResult tooManyResult = GameExporter::Export(tooMany);
    Expect(!tooManyResult.Success && tooManyResult.Error.find("256") != std::string::npos,
        "model dependency safety limit fails instead of silently truncating the export");

    auto exportOnlyModel = [&](const std::filesystem::path& model,
        const std::filesystem::path& destination) {
        GameExportRequest single = request;
        single.OutputDirectory = destination;
        single.Scene.ScriptPath.clear();
        single.Scene.SkyboxPath.clear();
        single.Scene.Objects.clear();
        SceneObjectData singleObject;
        singleObject.Name = "single";
        singleObject.ModelPath = model.string();
        single.Scene.Objects.push_back(singleObject);
        return GameExporter::Export(single);
    };

    const auto references = root / "references";
    Write(references / "missing-mtl.obj",
        "mtllib absent.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    const GameExportResult missingMtl = exportOnlyModel(
        references / "missing-mtl.obj", root / "missing-mtl-export");
    Expect(!missingMtl.Success && missingMtl.Error.find("absent.mtl") != std::string::npos,
        "missing OBJ material library fails export with the referenced path");

    Write(references / "missing-texture.obj",
        "mtllib material.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    Write(references / "material.mtl", "newmtl painted\nmap_Kd absent.png\n");
    const GameExportResult missingTexture = exportOnlyModel(
        references / "missing-texture.obj", root / "missing-texture-export");
    Expect(!missingTexture.Success && missingTexture.Error.find("absent.png") != std::string::npos,
        "missing OBJ MTL texture fails export with the referenced path");

    Write(references / "missing-image.gltf",
        "{\"asset\":{\"version\":\"2.0\"},\"images\":[{\"uri\":\"absent-image.png\"}]}");
    const GameExportResult missingImage = exportOnlyModel(
        references / "missing-image.gltf", root / "missing-image-export");
    Expect(!missingImage.Success && missingImage.Error.find("absent-image.png") != std::string::npos,
        "missing glTF image fails export with the referenced URI");

    Write(references / "missing-buffer.gltf",
        "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":4,\"uri\":\"absent-buffer.bin\"}]}");
    const GameExportResult missingBuffer = exportOnlyModel(
        references / "missing-buffer.gltf", root / "missing-buffer-export");
    Expect(!missingBuffer.Success && missingBuffer.Error.find("absent-buffer.bin") != std::string::npos,
        "missing glTF buffer fails export with the referenced URI");

    Write(references / "malformed.gltf", "{this is not valid glTF JSON");
    const GameExportResult malformedGltf = exportOnlyModel(
        references / "malformed.gltf", root / "malformed-gltf-export");
    Expect(!malformedGltf.Success && malformedGltf.Error.find("parse glTF") != std::string::npos,
        "malformed glTF fails export instead of being treated as an opaque fixture");

    Write(references / "malformed.fbx",
        "; FBX 7.4.0 project header\nFBXHeaderExtension: { this is not a valid FBX document");
    const GameExportResult malformedFbx = exportOnlyModel(
        references / "malformed.fbx", root / "malformed-fbx-export");
    Expect(!malformedFbx.Success && malformedFbx.Error.find("parse FBX") != std::string::npos,
        "recognized malformed FBX fails export instead of becoming a silently broken game");

    Write(references / "data-image.gltf",
        "{\"asset\":{\"version\":\"2.0\"},\"images\":[{\"uri\":\"data:image/png;base64,AA==\"}]}");
    const GameExportResult dataImage = exportOnlyModel(
        references / "data-image.gltf", root / "data-image-export");
    Expect(!dataImage.Success && dataImage.Error.find("data-URI") != std::string::npos,
        "unsupported data-URI images fail export instead of silently losing the material texture");

    const auto validObj = root / "valid-obj";
    Write(validObj / "valid.obj",
        "mtllib valid.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    Write(validObj / "valid.mtl",
        "newmtl painted\nmap_Kd -clamp on -s 1 1 1 textures/valid.png\n");
    Write(validObj / "textures" / "valid.png", "valid-pixel");
    const auto validObjOutput = root / "valid-obj-export";
    const GameExportResult validObjResult = exportOnlyModel(validObj / "valid.obj", validObjOutput);
    Expect(validObjResult.Success, "valid OBJ references export successfully: " + validObjResult.Error);
    SceneData validObjScene;
    Expect(SceneSerializer::Load(validObjOutput / "scene.astscene", validObjScene, error),
        "valid OBJ export scene loads: " + error);
    if (!validObjScene.Objects.empty()) {
        const auto directory = (validObjOutput / validObjScene.Objects[0].ModelPath).parent_path();
        Expect(Read(directory / "valid.mtl") ==
            "newmtl painted\nmap_Kd -clamp on -s 1 1 1 textures/valid.png\n",
            "valid OBJ MTL options precede the texture and the MTL is copied beside the model");
        Expect(Read(directory / "textures" / "valid.png") == "valid-pixel",
            "valid OBJ texture keeps its relative layout");
    }

    const auto validGltf = root / "valid-gltf";
    Write(validGltf / "valid.gltf",
        "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"byteLength\":4,\"uri\":\"buffer.bin\"}],\"images\":[{\"uri\":\"textures/image%20one.png\"}]}");
    Write(validGltf / "buffer.bin", "data");
    Write(validGltf / "textures" / "image one.png", "image");
    const auto validGltfOutput = root / "valid-gltf-export";
    const GameExportResult validGltfResult = exportOnlyModel(validGltf / "valid.gltf", validGltfOutput);
    Expect(validGltfResult.Success, "valid glTF references export successfully: " + validGltfResult.Error);
    SceneData validGltfScene;
    Expect(SceneSerializer::Load(validGltfOutput / "scene.astscene", validGltfScene, error),
        "valid glTF export scene loads: " + error);
    if (!validGltfScene.Objects.empty()) {
        const auto directory = (validGltfOutput / validGltfScene.Objects[0].ModelPath).parent_path();
        Expect(Read(directory / "buffer.bin") == "data",
            "valid glTF external buffer is copied beside the model");
        Expect(Read(directory / "textures" / "image one.png") == "image",
            "percent-encoded glTF image URI resolves and keeps its relative layout");
    }

    const std::filesystem::path data = ASTRA_TEST_DATA_DIR;
    const GameExportResult validFbx = exportOnlyModel(data / "box.fbx", root / "valid-fbx-export");
    Expect(validFbx.Success, "real FBX without external textures exports successfully: " + validFbx.Error);
    const GameExportResult missingFbxTexture = exportOnlyModel(
        data / "maxPbrMaterial_metalRough.fbx", root / "missing-fbx-texture-export");
    Expect(!missingFbxTexture.Success && missingFbxTexture.Error.find("albedo.png") != std::string::npos,
        "real FBX with missing external textures fails export: " + missingFbxTexture.Error);

    Write(references / "absolute.mtl", "newmtl absolute\n");
    Write(references / "absolute-reference.obj",
        "mtllib " + (references / "absolute.mtl").string() +
        "\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    const GameExportResult absoluteReference = exportOnlyModel(
        references / "absolute-reference.obj", root / "absolute-reference-export");
    Expect(!absoluteReference.Success && absoluteReference.Error.find("relative") != std::string::npos,
        "absolute internal model references fail instead of producing a non-portable export");

    Write(references / "windows-absolute-reference.obj",
        "mtllib C:\\textures\\absolute.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    const GameExportResult windowsAbsoluteReference = exportOnlyModel(
        references / "windows-absolute-reference.obj", root / "windows-absolute-reference-export");
    Expect(!windowsAbsoluteReference.Success && windowsAbsoluteReference.Error.find("relative") != std::string::npos,
        "Windows drive references are rejected by portable validation on every host");

    Write(root / "outside.mtl", "newmtl outside\n");
    Write(references / "parent-reference.obj",
        "mtllib ../outside.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    const GameExportResult parentReference = exportOnlyModel(
        references / "parent-reference.obj", root / "parent-reference-export");
    Expect(!parentReference.Success && parentReference.Error.find("relative") != std::string::npos,
        "parent-escaping internal model references fail instead of being silently omitted");

#ifndef _WIN32
    const auto linkedModel = root / "linked-model";
    const auto linkedTarget = root / "linked-target";
    std::filesystem::create_directories(linkedModel);
    std::filesystem::create_directories(linkedTarget);
    Write(linkedTarget / "texture.png", "linked pixel");
    Write(linkedModel / "linked.mtl", "newmtl linked\nmap_Kd linked/texture.png\n");
    Write(linkedModel / "linked.obj",
        "mtllib linked.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    std::error_code linkCode;
    std::filesystem::create_directory_symlink(linkedTarget, linkedModel / "linked", linkCode);
    Expect(!linkCode, "POSIX model symlink fixture can be created: " + linkCode.message());
    if (!linkCode) {
        const GameExportResult linkedReference = exportOnlyModel(
            linkedModel / "linked.obj", root / "linked-reference-export");
        Expect(!linkedReference.Success && linkedReference.Error.find("symbolic link") != std::string::npos,
            "model references through symbolic links fail instead of being silently omitted by the copier");
    }
#endif

    const auto missingModel = external / "hero.fbx";
    const auto savedModel = external / "hero.saved";
    std::filesystem::rename(missingModel, savedModel);
    GameExportRequest missing = request;
    missing.OutputDirectory = root / "missing";
    const GameExportResult missingResult = GameExporter::Export(missing);
    Expect(!missingResult.Success && missingResult.Error.find("hero.fbx") != std::string::npos,
        "missing dependencies fail instead of producing a stale runnable export");
    std::filesystem::rename(savedModel, missingModel);

    const auto license = project / "third_party" / "joltphysics-LICENSE.txt";
    const auto savedLicense = project / "third_party" / "joltphysics-LICENSE.saved";
    std::filesystem::rename(license, savedLicense);
    GameExportRequest missingLicense = request;
    missingLicense.OutputDirectory = root / "missing-license";
    const GameExportResult missingLicenseResult = GameExporter::Export(missingLicense);
    Expect(!missingLicenseResult.Success &&
        missingLicenseResult.Error.find("joltphysics-LICENSE.txt") != std::string::npos,
        "export fails rather than omitting the required Jolt license");
    Expect(!std::filesystem::is_regular_file(missingLicense.OutputDirectory / "Game.exe"),
        "missing license is rejected before a runnable executable is deployed");
    std::filesystem::rename(savedLicense, license);

    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    if (failures == 0) std::cout << "All game exporter tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
