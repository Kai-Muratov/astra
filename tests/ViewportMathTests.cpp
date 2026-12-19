#include "editor/ViewportMath.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
int failures = 0;
void Expect(bool condition, const char* message) {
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
}

int main() {
    using namespace astra;
    const Mat4 view = LookAtRH({0.0f, 1.0f, -5.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

    Expect(Near(FitSizeToBox(400.0f, 200.0f, 100.0f, 100.0f).x, 100.0f) &&
        Near(FitSizeToBox(400.0f, 200.0f, 100.0f, 100.0f).y, 50.0f),
        "wide images fit a thumbnail box without distortion");
    Expect(Near(FitSizeToBox(200.0f, 400.0f, 100.0f, 100.0f).x, 50.0f) &&
        Near(FitSizeToBox(200.0f, 400.0f, 100.0f, 100.0f).y, 100.0f),
        "tall images fit a thumbnail box without distortion");
    Expect(Near(FitSizeToBox(100.0f, 100.0f, 300.0f, 200.0f).x, 200.0f) &&
        Near(FitSizeToBox(100.0f, 100.0f, 300.0f, 200.0f).y, 200.0f),
        "image preview can upscale while preserving aspect ratio");

    Vec3 start{-2.0f, 0.0f, 0.0f};
    Vec3 end{2.0f, 0.0f, 0.0f};
    Expect(ClipLineToNearPlane(view, 0.1f, start, end), "fully visible line is retained");
    Expect(Near(start, {-2.0f, 0.0f, 0.0f}) && Near(end, {2.0f, 0.0f, 0.0f}),
        "fully visible line is not modified");

    start = {-2.0f, 1.0f, -6.0f};
    end = {-2.0f, 1.0f, 0.0f};
    Expect(ClipLineToNearPlane(view, 0.1f, start, end), "line crossing near plane is retained");
    Expect(Near(start, {-2.0f, 1.0f, -4.9f}), "behind-camera endpoint is clipped to near plane");
    Expect(Near(end, {-2.0f, 1.0f, 0.0f}), "visible endpoint is preserved");

    start = {2.0f, 1.0f, 0.0f};
    end = {2.0f, 1.0f, -6.0f};
    Expect(ClipLineToNearPlane(view, 0.1f, start, end), "reverse crossing line is retained");
    Expect(Near(start, {2.0f, 1.0f, 0.0f}), "reverse line preserves first visible endpoint");
    Expect(Near(end, {2.0f, 1.0f, -4.9f}), "reverse line clips second endpoint");

    start = {0.0f, 1.0f, -6.0f};
    end = {1.0f, 1.0f, -7.0f};
    Expect(!ClipLineToNearPlane(view, 0.1f, start, end), "line behind camera is rejected");

    if (failures == 0) std::cout << "All viewport math tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
