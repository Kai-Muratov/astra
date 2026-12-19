#include "editor/AssetCatalog.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

int main() {
    int failures = 0;
    auto expect = [&](bool condition, const char* message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    };
    const auto temporary = std::filesystem::temp_directory_path() /
        ("astra-catalog-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(temporary / "models");
    std::filesystem::create_directories(temporary / "images");
    std::filesystem::create_directories(temporary / "third_party");
    std::filesystem::create_directories(temporary / ".git");
    std::filesystem::create_directories(temporary / "build-debug");
    std::ofstream(temporary / "third_party" / "ignored.fbx") << "fixture";
    std::ofstream(temporary / ".git" / "ignored.obj") << "fixture";
    std::ofstream(temporary / "build-debug" / "ignored.png") << "fixture";
    std::ofstream(temporary / "models" / "hero.FBX") << "fixture";
    std::ofstream(temporary / "models" / "mesh.obj") << "fixture";
    std::ofstream(temporary / "images" / "sky.PNG") << "fixture";
    std::ofstream(temporary / "scene.astscene") << "fixture";
    std::ofstream(temporary / "script.lua") << "fixture";
    std::ofstream(temporary / "audio.WAV") << "fixture";
    std::ofstream(temporary / "painted.MATERIAL") << "basecolor = 1 0 0 1";
    std::ofstream(temporary / "models" / "mesh.mtl") << "newmtl painted";

    astra::AssetCatalog catalog;
    std::string error;
    expect(catalog.SetRoot(temporary, error), "catalog accepts a directory root");
    expect(error.empty(), "catalog scan has no error");
    expect(catalog.Entries().size() == 10, "catalog finds directories and files recursively");
    std::size_t models = 0;
    std::size_t images = 0;
    std::size_t audio = 0;
    std::size_t scenes = 0;
    std::size_t directories = 0;
    std::size_t animationCandidates = 0;
    for (const auto& entry : catalog.Entries()) {
        directories += entry.Directory ? 1u : 0u;
        expect(entry.Directory == (entry.Kind == astra::AssetKind::Directory),
            "directories have a distinct kind and files are never marked as directories");
        models += entry.Kind == astra::AssetKind::Model ? 1u : 0u;
        images += entry.Kind == astra::AssetKind::Image ? 1u : 0u;
        audio += entry.Kind == astra::AssetKind::Audio ? 1u : 0u;
        scenes += entry.Kind == astra::AssetKind::Scene ? 1u : 0u;
        animationCandidates += astra::AssetCatalog::IsAnimationCandidate(entry.FullPath) ? 1u : 0u;
        expect(entry.FullPath.is_absolute(), "catalog entries have absolute paths");
        expect(!entry.RelativePath.empty(), "catalog entries have relative paths");
    }
    expect(models == 2, "OBJ and FBX are classified as models case-insensitively");
    expect(images == 1, "PNG is classified as an image case-insensitively");
    expect(audio == 1, "WAV is classified as audio case-insensitively");
    expect(scenes == 1, "Astra scene extension is classified");
    expect(directories == 2, "model and image directories are cataloged distinctly");
    expect(astra::AssetCatalog::KindName(astra::AssetKind::Directory) == "Folder",
        "directory kind has a useful display name");
    expect(astra::AssetCatalog::Classify(temporary / "painted.MATERIAL") == astra::AssetKind::Material &&
        astra::AssetCatalog::Classify(temporary / "models" / "mesh.mtl") == astra::AssetKind::Material,
        "Astra and Wavefront material extensions are classified case-insensitively");
    expect(astra::AssetCatalog::IsPreviewable(astra::AssetKind::Model, temporary / "mesh.obj") &&
        astra::AssetCatalog::IsPreviewable(astra::AssetKind::Image, temporary / "sky.png") &&
        astra::AssetCatalog::IsPreviewable(astra::AssetKind::Audio, temporary / "audio.wav") &&
        astra::AssetCatalog::IsPreviewable(astra::AssetKind::Material, temporary / "painted.MATERIAL"),
        "models, images, audio and Astra materials share the one-click Preview route");
    expect(!astra::AssetCatalog::IsPreviewable(astra::AssetKind::Scene, temporary / "scene.astscene") &&
        !astra::AssetCatalog::IsPreviewable(astra::AssetKind::Script, temporary / "script.lua") &&
        !astra::AssetCatalog::IsPreviewable(astra::AssetKind::Material, temporary / "models/mesh.mtl") &&
        !astra::AssetCatalog::IsPreviewable(astra::AssetKind::File, temporary / "notes.txt") &&
        !astra::AssetCatalog::IsPreviewable(astra::AssetKind::Directory, temporary / "models"),
        "non-previewable assets and Wavefront dependencies keep their inspect routes");
    expect(animationCandidates == 1, "only animation-capable model formats are animation candidates");
    expect(catalog.Entries().front().Directory, "directories sort before files");

    std::ofstream(temporary / "images" / "new.jpg") << "fixture";
    catalog.Refresh();
    expect(catalog.Entries().size() == 11, "refresh discovers new files");
    expect(!catalog.SetRoot(temporary / "missing", error) && !error.empty(),
        "missing root returns a useful error");

    std::error_code ignored;
    std::filesystem::remove_all(temporary, ignored);
    if (failures == 0) std::cout << "All asset catalog tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
