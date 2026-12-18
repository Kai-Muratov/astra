#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace astra {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kEpsilon = 1.0e-6f;

inline float Saturate(float value) { return std::max(0.0f, std::min(1.0f, value)); }
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float Radians(float degrees) { return degrees * (kPi / 180.0f); }
inline float Degrees(float radians) { return radians * (180.0f / kPi); }

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float xValue, float yValue) : x(xValue), y(yValue) {}

    Vec2& operator+=(const Vec2& rhs) { x += rhs.x; y += rhs.y; return *this; }
    Vec2& operator-=(const Vec2& rhs) { x -= rhs.x; y -= rhs.y; return *this; }
    Vec2& operator*=(float scalar) { x *= scalar; y *= scalar; return *this; }
};

inline Vec2 operator+(Vec2 lhs, const Vec2& rhs) { return lhs += rhs; }
inline Vec2 operator-(Vec2 lhs, const Vec2& rhs) { return lhs -= rhs; }
inline Vec2 operator*(Vec2 lhs, float scalar) { return lhs *= scalar; }
inline Vec2 operator*(float scalar, Vec2 rhs) { return rhs *= scalar; }
inline Vec2 operator/(Vec2 lhs, float scalar) { return lhs *= (1.0f / scalar); }

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float xValue, float yValue, float zValue) : x(xValue), y(yValue), z(zValue) {}

    Vec3& operator+=(const Vec3& rhs) { x += rhs.x; y += rhs.y; z += rhs.z; return *this; }
    Vec3& operator-=(const Vec3& rhs) { x -= rhs.x; y -= rhs.y; z -= rhs.z; return *this; }
    Vec3& operator*=(const Vec3& rhs) { x *= rhs.x; y *= rhs.y; z *= rhs.z; return *this; }
    Vec3& operator*=(float scalar) { x *= scalar; y *= scalar; z *= scalar; return *this; }
    Vec3& operator/=(float scalar) { return *this *= (1.0f / scalar); }
};

inline Vec3 operator+(Vec3 lhs, const Vec3& rhs) { return lhs += rhs; }
inline Vec3 operator-(Vec3 lhs, const Vec3& rhs) { return lhs -= rhs; }
inline Vec3 operator-(const Vec3& value) { return {-value.x, -value.y, -value.z}; }
inline Vec3 operator*(Vec3 lhs, const Vec3& rhs) { return lhs *= rhs; }
inline Vec3 operator*(Vec3 lhs, float scalar) { return lhs *= scalar; }
inline Vec3 operator*(float scalar, Vec3 rhs) { return rhs *= scalar; }
inline Vec3 operator/(Vec3 lhs, float scalar) { return lhs /= scalar; }

inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float LengthSquared(const Vec3& value) { return Dot(value, value); }
inline float Length(const Vec3& value) { return std::sqrt(LengthSquared(value)); }
inline Vec3 Normalize(const Vec3& value) {
    const float length = Length(value);
    return length > kEpsilon ? value / length : Vec3{0.0f, 0.0f, 0.0f};
}
inline Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
inline Vec3 Min(const Vec3& a, const Vec3& b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
inline Vec3 Max(const Vec3& a, const Vec3& b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    constexpr Vec4() = default;
    constexpr Vec4(float xValue, float yValue, float zValue, float wValue)
        : x(xValue), y(yValue), z(zValue), w(wValue) {}
    constexpr Vec4(const Vec3& value, float wValue) : x(value.x), y(value.y), z(value.z), w(wValue) {}
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    constexpr Quat() = default;
    constexpr Quat(float xValue, float yValue, float zValue, float wValue)
        : x(xValue), y(yValue), z(zValue), w(wValue) {}

    static constexpr Quat Identity() { return {0.0f, 0.0f, 0.0f, 1.0f}; }
};

inline float Dot(const Quat& a, const Quat& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}
inline Quat Normalize(const Quat& value) {
    const float length = std::sqrt(Dot(value, value));
    return length > kEpsilon
        ? Quat{value.x / length, value.y / length, value.z / length, value.w / length}
        : Quat::Identity();
}
inline Quat operator*(const Quat& a, const Quat& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    };
}
inline Quat FromAxisAngle(const Vec3& axis, float radians) {
    const Vec3 normalized = Normalize(axis);
    const float halfAngle = radians * 0.5f;
    const float sine = std::sin(halfAngle);
    return Normalize({normalized.x * sine, normalized.y * sine, normalized.z * sine, std::cos(halfAngle)});
}
// Editor-friendly Euler angles in degrees: X = pitch, Y = yaw, Z = roll.
// The rotation order is Rz * Ry * Rx, matching TransformTRS column vectors.
inline Quat FromEulerDegrees(const Vec3& degrees) {
    const Quat pitch = FromAxisAngle({1.0f, 0.0f, 0.0f}, Radians(degrees.x));
    const Quat yaw = FromAxisAngle({0.0f, 1.0f, 0.0f}, Radians(degrees.y));
    const Quat roll = FromAxisAngle({0.0f, 0.0f, 1.0f}, Radians(degrees.z));
    return Normalize(roll * yaw * pitch);
}

inline Quat Slerp(Quat a, Quat b, float t) {
    float cosine = Dot(a, b);
    if (cosine < 0.0f) {
        b = {-b.x, -b.y, -b.z, -b.w};
        cosine = -cosine;
    }
    if (cosine > 0.9995f) {
        return Normalize({
            Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t), Lerp(a.w, b.w, t)
        });
    }
    const float angle = std::acos(std::max(-1.0f, std::min(1.0f, cosine)));
    const float sine = std::sin(angle);
    const float weightA = std::sin((1.0f - t) * angle) / sine;
    const float weightB = std::sin(t * angle) / sine;
    return Normalize({
        a.x * weightA + b.x * weightB,
        a.y * weightA + b.y * weightB,
        a.z * weightA + b.z * weightB,
        a.w * weightA + b.w * weightB
    });
}

// Row-major storage of a conventional matrix used with column vectors:
// clip = Matrix * vector. HLSL constant buffers therefore use row_major.
struct Mat4 {
    float m[16];

    constexpr Mat4() : m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} {}
    constexpr explicit Mat4(float diagonal)
        : m{diagonal, 0, 0, 0, 0, diagonal, 0, 0, 0, 0, diagonal, 0, 0, 0, 0, diagonal} {}

    static constexpr Mat4 Identity() { return Mat4{}; }

    constexpr float& At(std::size_t row, std::size_t column) { return m[row * 4 + column]; }
    constexpr float At(std::size_t row, std::size_t column) const { return m[row * 4 + column]; }

    Mat4 Transposed() const {
        Mat4 result{0.0f};
        for (std::size_t row = 0; row < 4; ++row) {
            for (std::size_t column = 0; column < 4; ++column) {
                result.At(row, column) = At(column, row);
            }
        }
        return result;
    }

    Vec4 Transform(const Vec4& value) const {
        return {
            m[0] * value.x + m[1] * value.y + m[2] * value.z + m[3] * value.w,
            m[4] * value.x + m[5] * value.y + m[6] * value.z + m[7] * value.w,
            m[8] * value.x + m[9] * value.y + m[10] * value.z + m[11] * value.w,
            m[12] * value.x + m[13] * value.y + m[14] * value.z + m[15] * value.w
        };
    }

    Vec3 TransformPoint(const Vec3& value) const {
        const Vec4 result = Transform({value, 1.0f});
        const float inverseW = std::fabs(result.w) > kEpsilon ? 1.0f / result.w : 1.0f;
        return {result.x * inverseW, result.y * inverseW, result.z * inverseW};
    }

    Vec3 TransformVector(const Vec3& value) const {
        const Vec4 result = Transform({value, 0.0f});
        return {result.x, result.y, result.z};
    }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 result{0.0f};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            for (std::size_t index = 0; index < 4; ++index) {
                result.At(row, column) += a.At(row, index) * b.At(index, column);
            }
        }
    }
    return result;
}

inline Mat4 Translation(const Vec3& value) {
    Mat4 result;
    result.At(0, 3) = value.x;
    result.At(1, 3) = value.y;
    result.At(2, 3) = value.z;
    return result;
}

inline Mat4 Scaling(const Vec3& value) {
    Mat4 result{0.0f};
    result.At(0, 0) = value.x;
    result.At(1, 1) = value.y;
    result.At(2, 2) = value.z;
    result.At(3, 3) = 1.0f;
    return result;
}

inline Mat4 RotationQuaternion(const Quat& quaternion) {
    const Quat q = Normalize(quaternion);
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;

    Mat4 result;
    result.At(0, 0) = 1.0f - 2.0f * (yy + zz);
    result.At(0, 1) = 2.0f * (xy - wz);
    result.At(0, 2) = 2.0f * (xz + wy);
    result.At(1, 0) = 2.0f * (xy + wz);
    result.At(1, 1) = 1.0f - 2.0f * (xx + zz);
    result.At(1, 2) = 2.0f * (yz - wx);
    result.At(2, 0) = 2.0f * (xz - wy);
    result.At(2, 1) = 2.0f * (yz + wx);
    result.At(2, 2) = 1.0f - 2.0f * (xx + yy);
    return result;
}

inline Vec3 ToEulerDegrees(const Quat& rotation) {
    const Mat4 matrix = RotationQuaternion(rotation);
    const float sineYaw = std::max(-1.0f, std::min(1.0f, -matrix.At(2, 0)));
    const float yaw = std::asin(sineYaw);
    float pitch = 0.0f;
    float roll = 0.0f;
    if (std::fabs(sineYaw) > 1.0f - 1.0e-5f) {
        // At gimbal lock pitch and roll are not unique. Choose roll = 0 and
        // preserve the same rotation matrix rather than producing NaNs.
        pitch = std::atan2(sineYaw * matrix.At(0, 1), matrix.At(1, 1));
    } else {
        pitch = std::atan2(matrix.At(2, 1), matrix.At(2, 2));
        roll = std::atan2(matrix.At(1, 0), matrix.At(0, 0));
    }
    return {Degrees(pitch), Degrees(yaw), Degrees(roll)};
}

inline Mat4 TransformTRS(const Vec3& translation, const Quat& rotation, const Vec3& scale) {
    return Translation(translation) * RotationQuaternion(rotation) * Scaling(scale);
}

inline Mat4 LookAtRH(const Vec3& eye, const Vec3& target, const Vec3& up) {
    Vec3 forward = Normalize(target - eye);
    if (LengthSquared(forward) < kEpsilon) {
        forward = {0.0f, 0.0f, -1.0f};
    }
    Vec3 right = Normalize(Cross(forward, up));
    if (LengthSquared(right) < kEpsilon) {
        right = Normalize(Cross(forward, {0.0f, 0.0f, 1.0f}));
    }
    const Vec3 cameraUp = Cross(right, forward);

    Mat4 result;
    result.At(0, 0) = right.x;
    result.At(0, 1) = right.y;
    result.At(0, 2) = right.z;
    result.At(0, 3) = -Dot(right, eye);
    result.At(1, 0) = cameraUp.x;
    result.At(1, 1) = cameraUp.y;
    result.At(1, 2) = cameraUp.z;
    result.At(1, 3) = -Dot(cameraUp, eye);
    result.At(2, 0) = -forward.x;
    result.At(2, 1) = -forward.y;
    result.At(2, 2) = -forward.z;
    result.At(2, 3) = Dot(forward, eye);
    return result;
}

// Right-handed projection with DirectX depth range [0, 1].
inline Mat4 PerspectiveRH(float fovYRadians, float aspect, float nearPlane, float farPlane) {
    const float safeAspect = std::max(std::fabs(aspect), kEpsilon);
    const float yScale = 1.0f / std::tan(fovYRadians * 0.5f);
    const float xScale = yScale / safeAspect;
    const float safeFar = std::max(farPlane, nearPlane + kEpsilon);

    Mat4 result{0.0f};
    result.At(0, 0) = xScale;
    result.At(1, 1) = yScale;
    result.At(2, 2) = safeFar / (nearPlane - safeFar);
    result.At(2, 3) = (nearPlane * safeFar) / (nearPlane - safeFar);
    result.At(3, 2) = -1.0f;
    return result;
}

inline Mat4 OrthographicRH(float left, float right, float bottom, float top, float nearPlane, float farPlane) {
    const float width = std::max(right - left, kEpsilon);
    const float height = std::max(top - bottom, kEpsilon);
    const float depth = std::max(farPlane - nearPlane, kEpsilon);

    Mat4 result;
    result.At(0, 0) = 2.0f / width;
    result.At(0, 3) = -(right + left) / width;
    result.At(1, 1) = 2.0f / height;
    result.At(1, 3) = -(top + bottom) / height;
    result.At(2, 2) = -1.0f / depth;
    result.At(2, 3) = -nearPlane / depth;
    return result;
}

inline bool TryInverse(const Mat4& matrix, Mat4& output) {
    float augmented[4][8]{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            augmented[row][column] = matrix.At(row, column);
        }
        augmented[row][row + 4] = 1.0f;
    }

    for (std::size_t column = 0; column < 4; ++column) {
        std::size_t pivot = column;
        for (std::size_t row = column + 1; row < 4; ++row) {
            if (std::fabs(augmented[row][column]) > std::fabs(augmented[pivot][column])) {
                pivot = row;
            }
        }
        if (std::fabs(augmented[pivot][column]) <= kEpsilon) {
            return false;
        }
        if (pivot != column) {
            for (std::size_t index = 0; index < 8; ++index) {
                std::swap(augmented[pivot][index], augmented[column][index]);
            }
        }

        const float divisor = augmented[column][column];
        for (std::size_t index = 0; index < 8; ++index) {
            augmented[column][index] /= divisor;
        }
        for (std::size_t row = 0; row < 4; ++row) {
            if (row == column) {
                continue;
            }
            const float factor = augmented[row][column];
            for (std::size_t index = 0; index < 8; ++index) {
                augmented[row][index] -= factor * augmented[column][index];
            }
        }
    }

    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            output.At(row, column) = augmented[row][column + 4];
        }
    }
    return true;
}

inline Mat4 NormalMatrix(const Mat4& world) {
    Mat4 inverse;
    if (!TryInverse(world, inverse)) {
        return world;
    }
    return inverse.Transposed();
}

inline Mat4 Lerp(const Mat4& a, const Mat4& b, float t) {
    Mat4 result{0.0f};
    for (std::size_t index = 0; index < 16; ++index) {
        result.m[index] = Lerp(a.m[index], b.m[index], t);
    }
    return result;
}

inline Quat QuatFromRotationMatrix(const Mat4& matrix) {
    const float trace = matrix.At(0, 0) + matrix.At(1, 1) + matrix.At(2, 2);
    Quat result;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        result.w = 0.25f * s;
        result.x = (matrix.At(2, 1) - matrix.At(1, 2)) / s;
        result.y = (matrix.At(0, 2) - matrix.At(2, 0)) / s;
        result.z = (matrix.At(1, 0) - matrix.At(0, 1)) / s;
    } else if (matrix.At(0, 0) > matrix.At(1, 1) && matrix.At(0, 0) > matrix.At(2, 2)) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + matrix.At(0, 0) - matrix.At(1, 1) - matrix.At(2, 2))) * 2.0f;
        result.w = (matrix.At(2, 1) - matrix.At(1, 2)) / s;
        result.x = 0.25f * s;
        result.y = (matrix.At(0, 1) + matrix.At(1, 0)) / s;
        result.z = (matrix.At(0, 2) + matrix.At(2, 0)) / s;
    } else if (matrix.At(1, 1) > matrix.At(2, 2)) {
        const float s = std::sqrt(std::max(0.0f, 1.0f + matrix.At(1, 1) - matrix.At(0, 0) - matrix.At(2, 2))) * 2.0f;
        result.w = (matrix.At(0, 2) - matrix.At(2, 0)) / s;
        result.x = (matrix.At(0, 1) + matrix.At(1, 0)) / s;
        result.y = 0.25f * s;
        result.z = (matrix.At(1, 2) + matrix.At(2, 1)) / s;
    } else {
        const float s = std::sqrt(std::max(0.0f, 1.0f + matrix.At(2, 2) - matrix.At(0, 0) - matrix.At(1, 1))) * 2.0f;
        result.w = (matrix.At(1, 0) - matrix.At(0, 1)) / s;
        result.x = (matrix.At(0, 2) + matrix.At(2, 0)) / s;
        result.y = (matrix.At(1, 2) + matrix.At(2, 1)) / s;
        result.z = 0.25f * s;
    }
    return Normalize(result);
}

inline void DecomposeTRS(const Mat4& matrix, Vec3& translation, Quat& rotation, Vec3& scale) {
    translation = {matrix.At(0, 3), matrix.At(1, 3), matrix.At(2, 3)};
    scale = {
        Length({matrix.At(0, 0), matrix.At(1, 0), matrix.At(2, 0)}),
        Length({matrix.At(0, 1), matrix.At(1, 1), matrix.At(2, 1)}),
        Length({matrix.At(0, 2), matrix.At(1, 2), matrix.At(2, 2)})
    };

    Mat4 rotationMatrix = matrix;
    for (std::size_t row = 0; row < 3; ++row) {
        rotationMatrix.At(row, 0) /= std::max(scale.x, kEpsilon);
        rotationMatrix.At(row, 1) /= std::max(scale.y, kEpsilon);
        rotationMatrix.At(row, 2) /= std::max(scale.z, kEpsilon);
        rotationMatrix.At(row, 3) = 0.0f;
    }

    const float determinant =
        rotationMatrix.At(0, 0) * (rotationMatrix.At(1, 1) * rotationMatrix.At(2, 2) - rotationMatrix.At(1, 2) * rotationMatrix.At(2, 1)) -
        rotationMatrix.At(0, 1) * (rotationMatrix.At(1, 0) * rotationMatrix.At(2, 2) - rotationMatrix.At(1, 2) * rotationMatrix.At(2, 0)) +
        rotationMatrix.At(0, 2) * (rotationMatrix.At(1, 0) * rotationMatrix.At(2, 1) - rotationMatrix.At(1, 1) * rotationMatrix.At(2, 0));
    if (determinant < 0.0f) {
        scale.x = -scale.x;
        for (std::size_t row = 0; row < 3; ++row) {
            rotationMatrix.At(row, 0) *= -1.0f;
        }
    }
    rotation = QuatFromRotationMatrix(rotationMatrix);
}

inline float MaxScaleComponent(const Mat4& world) {
    return std::max({
        Length(world.TransformVector({1.0f, 0.0f, 0.0f})),
        Length(world.TransformVector({0.0f, 1.0f, 0.0f})),
        Length(world.TransformVector({0.0f, 0.0f, 1.0f}))
    });
}

} // namespace astra
