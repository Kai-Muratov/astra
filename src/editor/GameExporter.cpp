#include "editor/GameExporter.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <set>
#include <stdexcept>
#include <system_error>

#include "scene/ModelDependencyValidator.h"
#include "scene/SceneSerializer.h"

namespace astra {
namespace {

constexpr std::uintmax_t kMaxAssetFileBytes = 1024ull * 1024ull * 1024ull;
constexpr std::size_t kMaxCopiedFiles = 20000;
constexpr std::size_t kMaxLocalModelDependencies = 256;

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

bool IsImage(const std::filesystem::path& path) {
    const std::string extension = Lower(path.extension().string());
    return extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
        extension == ".bmp" || extension == ".tga" || extension == ".dds";
}

bool IsModelDependency(const std::filesystem::path& path) {
    if (IsImage(path)) return true;
    const std::string extension = Lower(path.extension().string());
    // OBJ material libraries and glTF external binary buffers must retain
    // their relative URIs when an external model is imported into an export.
    return extension == ".mtl" || extension == ".bin";
}

std::uint32_t StableHash(const std::string& text) {
    std::uint32_t hash = 2166136261u;
    for (const unsigned char character : text) {
        hash ^= character;
        hash *= 16777619u;
    }
    return hash;
}

bool EscapesRoot(const std::filesystem::path& relative) {
    const std::string text = relative.lexically_normal().generic_string();
    return text == ".." || text.rfind("../", 0) == 0 || relative.is_absolute();
}

class ExportContext {
public:
    explicit ExportContext(const GameExportRequest& request) : m_request(request), m_result() {
        m_projectRoot = std::filesystem::absolute(request.ProjectRoot).lexically_normal();
        m_output = std::filesystem::absolute(request.OutputDirectory).lexically_normal();
        m_executable = std::filesystem::absolute(request.ExecutablePath).lexically_normal();
    }

    GameExportResult Run() {
        try {
            Validate();
            std::error_code code;
            std::filesystem::create_directories(m_output, code);
            if (code) throw std::runtime_error("Could not create export directory: " + code.message());

            const std::filesystem::path joltLicense = "third_party/joltphysics-LICENSE.txt";
            CopyFile(m_projectRoot / joltLicense, m_output / joltLicense);
            CopyFile(m_executable, m_output / "Game.exe");
            CopyDirectory(m_projectRoot / "assets", m_output / "assets", false);
            CopyDirectory(m_projectRoot / "scripts", m_output / "scripts", false);
            CopyRuntimeDlls();

            SceneData portable = m_request.Scene;
            portable.ScriptPath = ImportPath(portable.ScriptPath, "scripts");
            portable.SkyboxPath = ImportPath(portable.SkyboxPath, "images");
            for (auto& object : portable.Objects) {
                const std::filesystem::path originalModel = object.ModelPath;
                const std::filesystem::path sourceModel = (originalModel.is_absolute()
                    ? originalModel : (m_projectRoot / originalModel)).lexically_normal();
                if (!originalModel.empty()) {
                    ValidateModelDependencies(sourceModel);
                }
                object.ModelPath = ImportPath(object.ModelPath, "models");
                if (!originalModel.empty()) {
                    CopyLocalModelDependencies(sourceModel, object.ModelPath);
                }
                for (auto& material : object.Materials) {
                    material.AlbedoTexture = ImportPath(material.AlbedoTexture, "textures");
                    material.NormalTexture = ImportPath(material.NormalTexture, "textures");
                    material.OrmTexture = ImportPath(material.OrmTexture, "textures");
                    material.EmissiveTexture = ImportPath(material.EmissiveTexture, "textures");
                }
            }

            std::string error;
            if (!SceneSerializer::Save(m_output / "scene.astscene", portable, error)) {
                throw std::runtime_error("Could not save exported scene: " + error);
            }
            Record(m_output / "scene.astscene");
            WriteText(m_output / "game.launch", "scene.astscene\n");
            Record(m_output / "game.launch");
            WriteText(m_output / "README.txt",
                "Astra exported game\r\n\r\nRun Game.exe. Keep this folder together.\r\n"
                "Game input: WASD move, mouse drag rotates, Space plays positional audio.\r\n"
                "The scene, scripts, shaders, models, textures and runtime DLLs are deployed beside Game.exe.\r\n"
                "Jolt Physics MIT notice: third_party/joltphysics-LICENSE.txt.\r\n");
            Record(m_output / "README.txt");
            Verify(portable);
            m_result.Success = m_result.Error.empty();
        } catch (const std::exception& exception) {
            m_result.Success = false;
            m_result.Error = exception.what();
        }
        return std::move(m_result);
    }

private:
    void Validate() const {
        std::error_code code;
        if (!std::filesystem::is_regular_file(m_executable, code) || code) {
            throw std::runtime_error("Editor executable does not exist: " + m_executable.string());
        }
        if (!std::filesystem::is_directory(m_projectRoot, code) || code) {
            throw std::runtime_error("Project root does not exist: " + m_projectRoot.string());
        }
        if (m_output == m_projectRoot || m_output == m_executable.parent_path()) {
            throw std::runtime_error("Choose an export folder separate from the project and editor executable");
        }
        const std::filesystem::path relative = std::filesystem::relative(m_output, m_projectRoot, code);
        if (!code && !EscapesRoot(relative) && !relative.empty()) {
            const std::string first = relative.begin()->string();
            if (Lower(first) == "assets" || Lower(first) == "scripts") {
                throw std::runtime_error("Export folder cannot be inside project assets or scripts");
            }
        }
    }

    void WriteText(const std::filesystem::path& path, const std::string& text) {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream) throw std::runtime_error("Could not write export file: " + path.string());
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        stream.flush();
        if (!stream) throw std::runtime_error("Could not finish export file: " + path.string());
    }

    void Record(const std::filesystem::path& path) {
        std::error_code code;
        const std::filesystem::path relative = std::filesystem::relative(path, m_output, code);
        m_result.Files.push_back(code ? path.generic_string() : relative.generic_string());
    }

    void CopyFile(const std::filesystem::path& source, const std::filesystem::path& destination) {
        std::error_code code;
        if (!std::filesystem::is_regular_file(source, code) || code) {
            throw std::runtime_error("Required file is missing: " + source.string());
        }
        const std::uintmax_t size = std::filesystem::file_size(source, code);
        if (code || size > kMaxAssetFileBytes) {
            throw std::runtime_error("File is unreadable or exceeds 1 GiB: " + source.string());
        }
        if (m_result.Files.size() >= kMaxCopiedFiles) {
            throw std::runtime_error("Export exceeded the 20000-file safety limit");
        }
        std::filesystem::create_directories(destination.parent_path(), code);
        if (code) throw std::runtime_error("Could not create export subdirectory: " + code.message());
        const std::filesystem::path absoluteSource = std::filesystem::absolute(source).lexically_normal();
        const std::filesystem::path absoluteDestination = std::filesystem::absolute(destination).lexically_normal();
        if (absoluteSource != absoluteDestination) {
            std::filesystem::copy_file(source, destination,
                std::filesystem::copy_options::overwrite_existing, code);
            if (code) throw std::runtime_error("Could not copy '" + source.string() + "': " + code.message());
        }
        Record(destination);
    }

    void CopyDirectory(const std::filesystem::path& source, const std::filesystem::path& destination,
        bool required) {
        std::error_code code;
        if (!std::filesystem::is_directory(source, code) || code) {
            if (required) throw std::runtime_error("Required directory is missing: " + source.string());
            m_result.Warnings.push_back("Optional directory was not found: " + source.string());
            return;
        }
        std::filesystem::recursive_directory_iterator iterator(source,
            std::filesystem::directory_options::skip_permission_denied, code);
        const std::filesystem::recursive_directory_iterator end;
        if (code) throw std::runtime_error("Could not scan '" + source.string() + "': " + code.message());
        while (iterator != end) {
            const std::filesystem::directory_entry entry = *iterator;
            std::error_code typeCode;
            if (entry.is_directory(typeCode) && !typeCode) {
                const std::filesystem::path absolute = std::filesystem::absolute(entry.path()).lexically_normal();
                if (absolute == m_output) iterator.disable_recursion_pending();
            } else if (entry.is_regular_file(typeCode) && !typeCode) {
                const std::filesystem::path relative = std::filesystem::relative(entry.path(), source, typeCode);
                if (!typeCode && !EscapesRoot(relative)) CopyFile(entry.path(), destination / relative);
            }
            iterator.increment(code);
            if (code) throw std::runtime_error("Asset copy stopped early: " + code.message());
        }
    }

    void CopyRuntimeDlls() {
        const std::filesystem::path directory = m_executable.parent_path();
        std::error_code code;
        std::filesystem::directory_iterator iterator(directory,
            std::filesystem::directory_options::skip_permission_denied, code);
        const std::filesystem::directory_iterator end;
        if (code) throw std::runtime_error("Could not inspect runtime DLL directory: " + code.message());
        for (; iterator != end; iterator.increment(code)) {
            if (code) throw std::runtime_error("Runtime DLL scan failed: " + code.message());
            const auto& entry = *iterator;
            std::error_code typeCode;
            if (!entry.is_regular_file(typeCode) || typeCode) continue;
            if (Lower(entry.path().extension().string()) == ".dll") {
                CopyFile(entry.path(), m_output / entry.path().filename());
            }
        }
        const std::filesystem::path report = directory / "runtime-dependencies.txt";
        if (std::filesystem::is_regular_file(report, code) && !code) {
            CopyFile(report, m_output / "runtime-dependencies.txt");
        }
    }

    bool IsBulkCopiedFile(const std::filesystem::path& source,
        const std::filesystem::path& destination) const {
        const std::filesystem::path relative = source.lexically_relative(m_projectRoot);
        if (relative.empty() || relative.is_absolute() || EscapesRoot(relative) ||
            relative.begin() == relative.end()) {
            return false;
        }
        const std::string first = Lower(relative.begin()->string());
        if (first != "assets" && first != "scripts") return false;
        // Absolute in-project paths use hashed imported destinations, which the
        // bulk directory copy does not refresh. Compare the exact destination.
        return destination.lexically_normal() == (m_output / relative).lexically_normal();
    }

    std::string ImportPath(const std::string& text, const std::string& category) {
        if (text.empty()) return {};
        const std::filesystem::path path(text);
        std::filesystem::path source;
        std::filesystem::path destination;
        std::string portableName;
        if (path.is_absolute()) {
            source = path.lexically_normal();
            // Destination identity must match the normalized source identity;
            // spelling the same absolute file with ./ or .. must not fork it.
            const std::string hash = std::to_string(StableHash(source.generic_string()));
            std::filesystem::path filename = path.filename();
            filename = filename.stem().string() + "_" + hash + filename.extension().string();
            destination = m_output / "assets" / "imported" / category;
            if (category == "models") {
                // Sidecars are copied beside the model using their relative
                // URIs. Give each absolute model its own directory so equal
                // sidecar names from different source directories cannot collide.
                destination /= hash;
            }
            destination /= filename;
            portableName = std::filesystem::relative(destination, m_output).generic_string();
        } else {
            const std::filesystem::path relative = path.lexically_normal();
            if (EscapesRoot(relative)) {
                throw std::runtime_error("Scene path escapes the project root: " + text);
            }
            source = m_projectRoot / relative;
            destination = m_output / relative;
            portableName = relative.generic_string();
        }
        // Project directories were already copied in bulk. Only copy again when
        // the source is external or a loose file was not part of those trees.
        // Always validate the source so a stale previous export cannot hide a
        // missing dependency.
        std::error_code code;
        if (!std::filesystem::is_regular_file(source, code) || code) {
            throw std::runtime_error("Scene dependency is missing: " + source.string());
        }
        const bool alreadyCopied = IsBulkCopiedFile(source, destination) &&
            std::filesystem::is_regular_file(destination, code) && !code;
        // Bulk copy has already refreshed project assets/scripts. Every external
        // or loose file must be copied again so an existing export cannot go stale.
        if (!alreadyCopied) CopyFile(source, destination);
        return portableName;
    }

    void CopyLocalModelDependencies(const std::filesystem::path& model,
        const std::string& portableModelPath) {
        std::error_code code;
        const std::filesystem::path sourceDirectory = model.parent_path().lexically_normal();
        const bool sourceIsDirectory = std::filesystem::is_directory(sourceDirectory, code);
        if (code) {
            throw std::runtime_error("Could not inspect local model dependencies in '" +
                sourceDirectory.string() + "': " + code.message());
        }
        if (!sourceIsDirectory) return;
        const std::filesystem::path destinationDirectory =
            (m_output / std::filesystem::path(portableModelPath)).parent_path();
        std::filesystem::recursive_directory_iterator iterator(sourceDirectory,
            std::filesystem::directory_options::skip_permission_denied, code);
        if (code) {
            throw std::runtime_error("Could not scan local model dependencies in '" +
                sourceDirectory.string() + "': " + code.message());
        }
        const std::filesystem::recursive_directory_iterator end;
        std::size_t dependencies = 0;
        while (iterator != end) {
            const auto& entry = *iterator;
            std::error_code typeCode;
            if (entry.is_directory(typeCode) && !typeCode &&
                std::filesystem::absolute(entry.path()).lexically_normal() == m_output) {
                iterator.disable_recursion_pending();
            } else if (entry.is_regular_file(typeCode) && !typeCode && IsModelDependency(entry.path())) {
                ++dependencies;
                if (dependencies > kMaxLocalModelDependencies) {
                    throw std::runtime_error("Local model dependency scan exceeds " +
                        std::to_string(kMaxLocalModelDependencies) + " files beside " + model.string());
                }
                const std::filesystem::path relative = std::filesystem::relative(entry.path(), sourceDirectory, typeCode);
                if (typeCode) {
                    throw std::runtime_error("Could not resolve a local model dependency: " + typeCode.message());
                }
                if (!EscapesRoot(relative)) {
                    const std::filesystem::path destination = destinationDirectory / relative;
                    const bool destinationExists =
                        std::filesystem::is_regular_file(destination, typeCode) && !typeCode;
                    const bool destinationCopiedInBulk = IsBulkCopiedFile(entry.path(), destination);
                    if (!destinationCopiedInBulk || !destinationExists) {
                        // A sidecar that disappeared or cannot be copied must
                        // fail the export; a warning would leave a seemingly
                        // runnable game with missing model data.
                        CopyFile(entry.path(), destination);
                    }
                }
            }
            iterator.increment(code);
            if (code) {
                throw std::runtime_error("Local model dependency scan stopped early: " + code.message());
            }
        }
    }

    void Verify(const SceneData& scene) const {
        std::vector<std::filesystem::path> required = {
            m_output / "Game.exe", m_output / "scene.astscene", m_output / "game.launch",
            m_output / "third_party" / "joltphysics-LICENSE.txt",
            m_output / "assets" / "shaders" / "Pbr.hlsl",
            m_output / "assets" / "shaders" / "Skybox.hlsl"
        };
        if (!scene.ScriptPath.empty()) required.push_back(m_output / scene.ScriptPath);
        if (!scene.SkyboxPath.empty()) required.push_back(m_output / scene.SkyboxPath);
        for (const auto& object : scene.Objects) {
            if (!object.ModelPath.empty()) required.push_back(m_output / object.ModelPath);
            for (const auto& material : object.Materials) {
                for (const std::string* path : {&material.AlbedoTexture, &material.NormalTexture,
                    &material.OrmTexture, &material.EmissiveTexture}) {
                    if (!path->empty()) required.push_back(m_output / *path);
                }
            }
        }
        std::error_code code;
        for (const auto& path : required) {
            if (!std::filesystem::is_regular_file(path, code) || code) {
                throw std::runtime_error("Export verification failed; missing: " + path.string());
            }
        }
    }

    const GameExportRequest& m_request;
    GameExportResult m_result;
    std::filesystem::path m_projectRoot;
    std::filesystem::path m_output;
    std::filesystem::path m_executable;
};

} // namespace

GameExportResult GameExporter::Export(const GameExportRequest& request) {
    return ExportContext(request).Run();
}

} // namespace astra
