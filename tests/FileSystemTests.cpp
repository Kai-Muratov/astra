#include "core/FileSystem.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

int main() {
    int failures = 0;
    auto expect = [&](bool condition, const std::string& message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    };
    expect(astra::FormatByteSize(0) == "0 B", "zero bytes have a readable size");
    expect(astra::FormatByteSize(512) == "512 B", "small sizes remain in bytes");
    expect(astra::FormatByteSize(1536) == "1.5 KiB", "KiB formatting uses binary units");
    expect(astra::FormatByteSize(2ull * 1024ull * 1024ull) == "2.0 MiB",
        "MiB formatting uses binary units");

    const auto root = std::filesystem::temp_directory_path() /
        ("astra-filesystem-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    const auto deployed = root / "deployed";
    const auto developer = root / "developer";
    std::filesystem::create_directories(deployed / "scenes");
    std::filesystem::create_directories(developer / "scenes");
    std::filesystem::create_directories(developer / "assets");
    std::ofstream(deployed / "shared.txt") << "deployed";
    std::ofstream(developer / "shared.txt") << "developer";
    std::ofstream(developer / "only-developer.txt") << "must not leak";

    const auto deployedScene = deployed / "scenes" / "scene.astscene";
    const auto developerScene = developer / "scenes" / "scene.astscene";
    std::ofstream(deployedScene) << "deployed scene";
    std::ofstream(developerScene) << "developer scene";
    expect(astra::GameAssetRoot(deployedScene, deployed) == deployed.lexically_normal(),
        "an exported scene in a subfolder retains the executable export root");
    expect(astra::GameAssetRoot(developerScene, deployed) == developer.lexically_normal(),
        "an external developer scene finds its project ancestor, not the executable or cwd");

    const auto previousDirectory = std::filesystem::current_path();
    std::filesystem::current_path(developer);
    astra::SetAssetRootOverride(deployed);
    expect(astra::ProjectSearchRoots().size() == 1 &&
        astra::ProjectSearchRoots().front() == deployed.lexically_normal(),
        "game override exposes exactly one asset root");
    expect(astra::LocateAsset("shared.txt") == deployed / "shared.txt",
        "game override prefers deployed assets over cwd");
    expect(astra::LocateAsset("only-developer.txt") == deployed / "only-developer.txt",
        "missing game asset does not fall back to developer cwd");
    expect(astra::LocateAsset(deployed / "shared.txt") == deployed / "shared.txt",
        "an absolute path inside the deployed root remains valid");
    bool relativeEscapeRejected = false;
    try {
        (void)astra::LocateAsset("../developer/shared.txt");
    } catch (const std::runtime_error&) {
        relativeEscapeRejected = true;
    }
    expect(relativeEscapeRejected, "relative game asset paths cannot escape the deployed root");
    bool absoluteEscapeRejected = false;
    try {
        (void)astra::LocateAsset(developer / "shared.txt");
    } catch (const std::runtime_error&) {
        absoluteEscapeRejected = true;
    }
    expect(absoluteEscapeRejected, "absolute game asset paths cannot escape the deployed root");

#ifndef _WIN32
    const auto outside = root / "outside";
    std::filesystem::create_directories(outside);
    std::ofstream(outside / "secret.txt") << "outside secret";
    std::error_code linkCode;
    std::filesystem::create_directory_symlink(outside, deployed / "linked-outside", linkCode);
    expect(!linkCode, "POSIX symlink fixture can be created: " + linkCode.message());
    if (!linkCode) {
        bool symlinkEscapeRejected = false;
        try {
            (void)astra::LocateAsset("linked-outside/secret.txt");
        } catch (const std::runtime_error&) {
            symlinkEscapeRejected = true;
        }
        expect(symlinkEscapeRejected, "a symlink inside the deployed root cannot expose outside files");
    }
#endif

    astra::SetAssetRootOverride({});
    std::filesystem::current_path(root);
    const std::string deployedKey = astra::PathCacheKey("deployed/./shared.txt");
    expect(deployedKey == astra::PathCacheKey(deployed / "shared.txt"),
        "relative and absolute paths share one normalized cache key");
    std::filesystem::current_path(developer);
    expect(deployedKey != astra::PathCacheKey("deployed/shared.txt"),
        "equal relative names in different working directories do not collide");
    expect(astra::ProjectSearchRoots().size() >= 1, "clearing override restores normal roots");
    expect(astra::LocateAsset("shared.txt") == developer / "shared.txt",
        "normal editor search still includes current directory");
    std::filesystem::current_path(previousDirectory);
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    if (failures == 0) std::cout << "All filesystem tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
