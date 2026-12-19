#include "scene/SceneSerializer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace astra {
namespace {

constexpr std::uint32_t kSceneVersion = 3;
constexpr std::uint32_t kFirstSceneVersion = 1;
constexpr std::uint32_t kMaxStringBytes = 1024 * 1024;
constexpr std::uint32_t kMaxObjects = 100000;
constexpr std::uint32_t kMaxMaterials = 4096;
constexpr std::uint32_t kMaxLights = 4096;
constexpr std::size_t kMaxSceneBytes = 64 * 1024 * 1024;
constexpr char kMagic[8] = {'A', 'S', 'T', 'R', 'S', 'C', 'N', '\0'};

class Writer {
public:
    void U8(std::uint8_t value) { m_bytes.push_back(value); }
    void U32(std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            m_bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xffu));
        }
    }
    void F32(float value) {
        static_assert(sizeof(float) == sizeof(std::uint32_t), "32-bit float required");
        if (!std::isfinite(value)) throw std::runtime_error("Cannot save a non-finite scene value");
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        U32(bits);
    }
    void Bool(bool value) { U8(value ? 1u : 0u); }
    void String(const std::string& value) {
        if (value.size() > kMaxStringBytes) throw std::runtime_error("Scene string exceeds 1 MiB");
        U32(static_cast<std::uint32_t>(value.size()));
        m_bytes.insert(m_bytes.end(), value.begin(), value.end());
    }
    void Vec2(const Vec2& value) { F32(value.x); F32(value.y); }
    void Vec3(const Vec3& value) { F32(value.x); F32(value.y); F32(value.z); }
    void Vec4(const Vec4& value) { F32(value.x); F32(value.y); F32(value.z); F32(value.w); }
    void Quat(const Quat& value) { F32(value.x); F32(value.y); F32(value.z); F32(value.w); }
    void Camera(const Camera& value) {
        Vec3(value.Position); Vec3(value.Target); Vec3(value.Up);
        F32(value.FieldOfViewDegrees); F32(value.NearPlane); F32(value.FarPlane); F32(value.AspectRatio);
    }
    void Material(const SceneMaterialData& value) {
        String(value.Name);
        Vec4(value.BaseColor);
        F32(value.Metallic); F32(value.Roughness); F32(value.NormalStrength);
        F32(value.OcclusionStrength); Vec3(value.Emission); F32(value.EmissiveIntensity);
        Vec2(value.UvScale); Vec2(value.UvOffset); U32(value.Mode); F32(value.AlphaCutoff);
        Bool(value.DoubleSided);
        if ((value.ClearTextures & ~static_cast<std::uint32_t>(AllSceneTextureClearFlags)) != 0) {
            throw std::runtime_error("Unknown material texture-clear flags");
        }
        U32(value.ClearTextures);
        String(value.AlbedoTexture); String(value.NormalTexture);
        String(value.OrmTexture); String(value.EmissiveTexture);
    }
    void Physics(const ScenePhysicsData& value) {
        std::string validationError;
        if (!ValidateScenePhysics(value, validationError)) {
            throw std::runtime_error("Cannot save invalid physics: " + validationError);
        }
        Bool(value.Enabled);
        U8(static_cast<std::uint8_t>(value.Shape));
        U8(static_cast<std::uint8_t>(value.Motion));
        Vec3(value.HalfExtents);
        F32(value.Radius); F32(value.Mass); F32(value.Friction); F32(value.Restitution);
        F32(value.LinearDamping); F32(value.AngularDamping); Bool(value.AllowSleeping);
    }
    void Object(const SceneObjectData& value) {
        String(value.Name); String(value.ModelPath); String(value.PrimitiveKind);
        Vec3(value.Position); Quat(value.Rotation); Vec3(value.Scale); Vec4(value.Tint);
        Bool(value.Visible); Bool(value.CastsShadow); Physics(value.Physics);
        Count(value.Materials.size(), kMaxMaterials, "materials");
        for (const auto& material : value.Materials) Material(material);
    }
    void Count(std::size_t value, std::size_t maximum, const char* label) {
        if (value > maximum) throw std::runtime_error(std::string("Too many ") + label + " in scene");
        U32(static_cast<std::uint32_t>(value));
    }

    std::vector<std::uint8_t> m_bytes;
};

class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& bytes) : m_bytes(bytes) {}

    std::uint8_t U8() {
        Require(1);
        return m_bytes[m_offset++];
    }
    std::uint32_t U32() {
        Require(4);
        std::uint32_t value = 0;
        for (int shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(m_bytes[m_offset++]) << shift;
        }
        return value;
    }
    float F32() {
        const std::uint32_t bits = U32();
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        if (!std::isfinite(value)) Fail("Non-finite float in scene");
        return value;
    }
    bool Bool() {
        const std::uint8_t value = U8();
        if (value > 1) Fail("Invalid boolean in scene");
        return value != 0;
    }
    std::string String() {
        const std::uint32_t size = U32();
        if (size > kMaxStringBytes) Fail("Scene string exceeds 1 MiB");
        Require(size);
        const auto begin = m_bytes.begin() + static_cast<std::ptrdiff_t>(m_offset);
        std::string value(begin, begin + size);
        m_offset += size;
        return value;
    }
    Vec2 Vec2Value() { return {F32(), F32()}; }
    Vec3 Vec3Value() { return {F32(), F32(), F32()}; }
    Vec4 Vec4Value() { return {F32(), F32(), F32(), F32()}; }
    Quat QuatValue() { return {F32(), F32(), F32(), F32()}; }
    Camera CameraValue() {
        Camera value;
        value.Position = Vec3Value(); value.Target = Vec3Value(); value.Up = Vec3Value();
        value.FieldOfViewDegrees = F32(); value.NearPlane = F32();
        value.FarPlane = F32(); value.AspectRatio = F32();
        return value;
    }
    SceneMaterialData Material(bool includeClearFlags) {
        SceneMaterialData value;
        value.Name = String(); value.BaseColor = Vec4Value();
        value.Metallic = F32(); value.Roughness = F32(); value.NormalStrength = F32();
        value.OcclusionStrength = F32(); value.Emission = Vec3Value(); value.EmissiveIntensity = F32();
        value.UvScale = Vec2Value(); value.UvOffset = Vec2Value(); value.Mode = U32();
        value.AlphaCutoff = F32(); value.DoubleSided = Bool();
        if (includeClearFlags) {
            value.ClearTextures = U32();
            if ((value.ClearTextures & ~static_cast<std::uint32_t>(AllSceneTextureClearFlags)) != 0) {
                Fail("Unknown material texture-clear flags");
            }
        }
        value.AlbedoTexture = String(); value.NormalTexture = String();
        value.OrmTexture = String(); value.EmissiveTexture = String();
        if (value.Mode > 2) Fail("Invalid material alpha mode");
        return value;
    }
    ScenePhysicsData PhysicsValue() {
        ScenePhysicsData value;
        value.Enabled = Bool();
        value.Shape = static_cast<PhysicsShape>(U8());
        value.Motion = static_cast<PhysicsMotion>(U8());
        value.HalfExtents = Vec3Value();
        value.Radius = F32(); value.Mass = F32(); value.Friction = F32(); value.Restitution = F32();
        value.LinearDamping = F32(); value.AngularDamping = F32(); value.AllowSleeping = Bool();
        std::string validationError;
        if (!ValidateScenePhysics(value, validationError)) Fail(validationError);
        return value;
    }
    SceneObjectData Object(std::uint32_t version) {
        SceneObjectData value;
        value.Name = String(); value.ModelPath = String(); value.PrimitiveKind = String();
        value.Position = Vec3Value(); value.Rotation = QuatValue(); value.Scale = Vec3Value();
        value.Tint = Vec4Value(); value.Visible = Bool(); value.CastsShadow = Bool();
        if (version >= 3) value.Physics = PhysicsValue();
        const std::uint32_t count = Count(kMaxMaterials, "materials");
        value.Materials.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            value.Materials.push_back(Material(version >= 2));
        }
        return value;
    }
    std::uint32_t Count(std::uint32_t maximum, const char* label) {
        const std::uint32_t value = U32();
        if (value > maximum) Fail(std::string("Too many ") + label + " in scene");
        return value;
    }
    bool Bytes(const char* data, std::size_t size) {
        Require(size);
        const bool matches = std::memcmp(m_bytes.data() + m_offset, data, size) == 0;
        m_offset += size;
        return matches;
    }
    std::size_t Remaining() const { return m_bytes.size() - m_offset; }
    const std::string& Error() const { return m_error; }

private:
    void Require(std::size_t size) {
        if (size > m_bytes.size() - std::min(m_offset, m_bytes.size())) {
            Fail("Unexpected end of scene file");
        }
    }
    void Fail(const std::string& message) {
        if (m_error.empty()) m_error = message;
        throw std::runtime_error(m_error);
    }

    const std::vector<std::uint8_t>& m_bytes;
    std::size_t m_offset = 0;
    std::string m_error;
};

} // namespace

bool SceneSerializer::Save(const std::filesystem::path& path, const SceneData& scene,
    std::string& error) {
    error.clear();
    try {
        Writer writer;
        writer.m_bytes.insert(writer.m_bytes.end(), std::begin(kMagic), std::end(kMagic));
        writer.U32(kSceneVersion);
        writer.String(scene.ScriptPath);
        writer.Vec3(scene.Sun.Direction); writer.Vec3(scene.Sun.Color); writer.F32(scene.Sun.Intensity);
        writer.Vec3(scene.Sun.Target); writer.F32(scene.Sun.ShadowExtent);
        writer.F32(scene.Sun.ShadowNear); writer.F32(scene.Sun.ShadowFar); writer.Bool(scene.Sun.CastsShadow);
        writer.Count(scene.PointLights.size(), kMaxLights, "point lights");
        for (const auto& light : scene.PointLights) {
            writer.Vec3(light.Position); writer.Vec3(light.Color);
            writer.F32(light.Intensity); writer.F32(light.Range);
        }
        writer.Vec3(scene.SkyColor); writer.Vec3(scene.GroundColor);
        writer.F32(scene.AmbientIntensity); writer.Vec3(scene.ClearColor);
        writer.Bool(scene.SkyboxEnabled); writer.String(scene.SkyboxPath);
        writer.F32(scene.SkyboxIntensity); writer.F32(scene.SkyboxRotationDegrees);
        writer.Camera(scene.EditorCamera); writer.Camera(scene.GameCamera);
        writer.Count(scene.Objects.size(), kMaxObjects, "objects");
        for (const auto& object : scene.Objects) writer.Object(object);

        std::error_code code;
        const std::filesystem::path parent = path.parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent, code);
        if (code) throw std::runtime_error("Could not create scene directory: " + code.message());
        std::filesystem::path temporary = path;
        temporary += ".tmp";
        {
            std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
            if (!stream) throw std::runtime_error("Could not open temporary scene file");
            stream.write(reinterpret_cast<const char*>(writer.m_bytes.data()),
                static_cast<std::streamsize>(writer.m_bytes.size()));
            stream.flush();
            if (!stream) throw std::runtime_error("Could not write temporary scene file");
        }
#ifdef _WIN32
        if (!MoveFileExW(temporary.wstring().c_str(), path.wstring().c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            const DWORD code = GetLastError();
            std::remove(temporary.string().c_str());
            throw std::runtime_error("Could not replace scene file, Windows error " + std::to_string(code));
        }
#else
        std::filesystem::rename(temporary, path, code);
        if (code) {
            std::filesystem::remove(temporary);
            throw std::runtime_error("Could not replace scene file: " + code.message());
        }
#endif
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

bool SceneSerializer::Load(const std::filesystem::path& path, SceneData& scene,
    std::string& error) {
    error.clear();
    try {
        std::ifstream stream(path, std::ios::binary);
        if (!stream) throw std::runtime_error("Could not open scene file");
        stream.seekg(0, std::ios::end);
        const std::streamoff size = stream.tellg();
        if (size < 0 || static_cast<std::uint64_t>(size) > kMaxSceneBytes) {
            throw std::runtime_error("Scene file exceeds the 64 MiB safety limit");
        }
        stream.seekg(0, std::ios::beg);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        if (!bytes.empty()) {
            stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (!stream) throw std::runtime_error("Could not read scene file");
        }

        Reader reader(bytes);
        if (!reader.Bytes(kMagic, sizeof(kMagic))) throw std::runtime_error("Not an Astra scene file");
        const std::uint32_t version = reader.U32();
        if (version < kFirstSceneVersion || version > kSceneVersion) {
            throw std::runtime_error("Unsupported Astra scene version");
        }
        SceneData parsed;
        parsed.ScriptPath = reader.String();
        parsed.Sun.Direction = reader.Vec3Value(); parsed.Sun.Color = reader.Vec3Value();
        parsed.Sun.Intensity = reader.F32(); parsed.Sun.Target = reader.Vec3Value();
        parsed.Sun.ShadowExtent = reader.F32(); parsed.Sun.ShadowNear = reader.F32();
        parsed.Sun.ShadowFar = reader.F32(); parsed.Sun.CastsShadow = reader.Bool();
        const std::uint32_t lightCount = reader.Count(kMaxLights, "point lights");
        parsed.PointLights.reserve(lightCount);
        for (std::uint32_t index = 0; index < lightCount; ++index) {
            ScenePointLightData light;
            light.Position = reader.Vec3Value(); light.Color = reader.Vec3Value();
            light.Intensity = reader.F32(); light.Range = reader.F32();
            parsed.PointLights.push_back(light);
        }
        parsed.SkyColor = reader.Vec3Value(); parsed.GroundColor = reader.Vec3Value();
        parsed.AmbientIntensity = reader.F32(); parsed.ClearColor = reader.Vec3Value();
        parsed.SkyboxEnabled = reader.Bool(); parsed.SkyboxPath = reader.String();
        parsed.SkyboxIntensity = reader.F32(); parsed.SkyboxRotationDegrees = reader.F32();
        parsed.EditorCamera = reader.CameraValue(); parsed.GameCamera = reader.CameraValue();
        const std::uint32_t objectCount = reader.Count(kMaxObjects, "objects");
        parsed.Objects.reserve(objectCount);
        for (std::uint32_t index = 0; index < objectCount; ++index) {
            parsed.Objects.push_back(reader.Object(version));
        }
        if (reader.Remaining() != 0) throw std::runtime_error("Unexpected trailing data in scene file");
        scene = std::move(parsed);
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

} // namespace astra
