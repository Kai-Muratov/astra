#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "core/Math.h"
#include "scene/Camera.h"
#include "scene/Frustum.h"

namespace {

int failures = 0;

void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float epsilon = 1.0e-4f) {
    return std::fabs(a - b) <= epsilon;
}

bool Near(const astra::Vec3& a, const astra::Vec3& b, float epsilon = 1.0e-4f) {
    return Near(a.x, b.x, epsilon) && Near(a.y, b.y, epsilon) && Near(a.z, b.z, epsilon);
}

} // namespace

int main() {
    using namespace astra;

    const Mat4 transform = Translation({2.0f, 3.0f, 4.0f}) *
        RotationQuaternion(FromAxisAngle({0.0f, 0.0f, 1.0f}, kPi * 0.5f)) *
        Scaling({2.0f, 2.0f, 2.0f});
    Expect(Near(transform.TransformPoint({1.0f, 0.0f, 0.0f}), {2.0f, 5.0f, 4.0f}),
        "TRS applies scale, then rotation, then translation");

    Mat4 inverse;
    Expect(TryInverse(transform, inverse), "TRS matrix is invertible");
    const Mat4 identity = transform * inverse;
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            Expect(Near(identity.At(row, column), row == column ? 1.0f : 0.0f),
                "matrix inverse product is identity");
        }
    }

    Vec3 decomposedPosition;
    Vec3 decomposedScale;
    Quat decomposedRotation;
    DecomposeTRS(transform, decomposedPosition, decomposedRotation, decomposedScale);
    const Mat4 recomposed = TransformTRS(decomposedPosition, decomposedRotation, decomposedScale);
    for (std::size_t index = 0; index < 16; ++index) {
        Expect(Near(recomposed.m[index], transform.m[index]), "TRS decomposition round trip");
    }

    const Mat4 view = LookAtRH({0.0f, 0.0f, -5.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    Expect(Near(view.TransformPoint({0.0f, 0.0f, 0.0f}), {0.0f, 0.0f, -5.0f}),
        "right-handed look-at places target in front of camera");

    const Mat4 projection = PerspectiveRH(Radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    const Vec4 nearClip = projection.Transform({0.0f, 0.0f, -0.1f, 1.0f});
    const Vec4 farClip = projection.Transform({0.0f, 0.0f, -100.0f, 1.0f});
    Expect(Near(nearClip.z / nearClip.w, 0.0f), "DirectX near depth is zero");
    Expect(Near(farClip.z / farClip.w, 1.0f), "DirectX far depth is one");

    const Mat4 orthographic = OrthographicRH(-2.0f, 2.0f, -2.0f, 2.0f, 0.5f, 20.0f);
    Expect(Near(orthographic.Transform({0, 0, -0.5f, 1}).z, 0.0f),
        "orthographic near depth is zero");
    Expect(Near(orthographic.Transform({0, 0, -20.0f, 1}).z, 1.0f),
        "orthographic far depth is one");

    const Mat4 normalMatrix = NormalMatrix(Scaling({2.0f, 1.0f, 0.5f}));
    Expect(Near(normalMatrix.TransformVector({1, 1, 1}), {0.5f, 1.0f, 2.0f}),
        "normal matrix is inverse transpose");

    Camera camera;
    camera.Position = {0.0f, 0.0f, -5.0f};
    camera.Target = {0.0f, 0.0f, 0.0f};
    camera.Up = {0.0f, 1.0f, 0.0f};
    camera.FieldOfViewDegrees = 60.0f;
    camera.AspectRatio = 16.0f / 9.0f;
    camera.NearPlane = 0.1f;
    camera.FarPlane = 100.0f;
    const Mat4 viewProjection = camera.ViewProjection();
    const Vec4 targetClip = viewProjection.Transform({0.0f, 0.0f, 0.0f, 1.0f});
    Expect(targetClip.w > 0.0f, "camera target has positive clip w");
    Expect(Near(targetClip.x / targetClip.w, 0.0f) && Near(targetClip.y / targetClip.w, 0.0f),
        "view-projection centers the camera target");
    Expect(targetClip.z / targetClip.w >= 0.0f && targetClip.z / targetClip.w <= 1.0f,
        "view-projection keeps the camera target inside DirectX depth range");
    const Vec4 targetNearClip = viewProjection.Transform({0.0f, 0.0f, -4.9f, 1.0f});
    const Vec4 targetFarClip = viewProjection.Transform({0.0f, 0.0f, 95.0f, 1.0f});
    Expect(Near(targetNearClip.z / targetNearClip.w, 0.0f), "view-projection maps the near plane to zero");
    Expect(Near(targetFarClip.z / targetFarClip.w, 1.0f), "view-projection maps the far plane to one");

    const Frustum frustum(viewProjection);
    Expect(frustum.Intersects({0.0f, 0.0f, 0.0f}, 0.5f), "frustum contains visible sphere");
    Expect(frustum.Intersects({0.0f, 0.0f, 20.0f}, 0.5f), "frustum contains distant sphere in front of camera");
    Expect(!frustum.Intersects({0.0f, 0.0f, -6.0f}, 0.5f), "frustum rejects sphere behind camera");
    Expect(!frustum.Intersects({100.0f, 0.0f, 0.0f}, 0.5f), "frustum rejects off-axis sphere");

    const Quat halfTurn = FromAxisAngle({0.0f, 1.0f, 0.0f}, kPi);
    const Vec3 rotated = RotationQuaternion(halfTurn).TransformVector({1.0f, 0.0f, 0.0f});
    Expect(Near(rotated, {-1.0f, 0.0f, 0.0f}), "quaternion rotation matrix agrees with axis angle");

    const Vec3 euler{25.0f, -35.0f, 40.0f};
    const Quat eulerQuaternion = FromEulerDegrees(euler);
    Expect(Near(ToEulerDegrees(eulerQuaternion), euler), "Euler degrees round trip away from gimbal lock");
    const Vec3 gimbalCases[] = {
        {20.0f, 90.0f, 0.0f}, {20.0f, -90.0f, 0.0f},
        {20.0f, 90.0f, 30.0f}, {-35.0f, -90.0f, 50.0f}
    };
    for (const Vec3& angles : gimbalCases) {
        const Mat4 original = RotationQuaternion(FromEulerDegrees(angles));
        const Mat4 roundTrip = RotationQuaternion(FromEulerDegrees(ToEulerDegrees(FromEulerDegrees(angles))));
        for (std::size_t index = 0; index < 16; ++index) {
            Expect(Near(original.m[index], roundTrip.m[index], 2.0e-4f),
                "Euler gimbal-lock round trip preserves the rotation matrix");
        }
    }

    if (failures == 0) {
        std::cout << "All math/frustum tests passed\n";
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
