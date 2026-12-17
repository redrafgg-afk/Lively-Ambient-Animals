#pragma once

#include <array>
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace tf {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& r) const { return { x + r.x, y + r.y, z + r.z }; }
    Vec3 operator-(const Vec3& r) const { return { x - r.x, y - r.y, z - r.z }; }
    Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
    Vec3& operator+=(const Vec3& r) { x += r.x; y += r.y; z += r.z; return *this; }
    Vec3& operator-=(const Vec3& r) { x -= r.x; y -= r.y; z -= r.z; return *this; }

    float LengthSq() const { return x * x + y * y + z * z; }
    float Length2DSq() const { return x * x + y * y; }
    float Length() const { return std::sqrt(LengthSq()); }
    float Length2D() const { return std::sqrt(Length2DSq()); }

    Vec3 Normalized() const {
        float len = Length();
        if (len < 1e-6f) return { 0.0f, 1.0f, 0.0f };
        float inv = 1.0f / len;
        return { x * inv, y * inv, z * inv };
    }

    static float Dot(const Vec3& a, const Vec3& b) {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    static Vec3 Cross(const Vec3& a, const Vec3& b) {
        return {
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x
        };
    }

    static Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
        return a + (b - a) * t;
    }
};

struct Mat4 {
    // Row-major 4x4 matrix compatible with DirectX 9 D3DMATRIX
    float m[4][4]{};

    static Mat4 Identity() {
        Mat4 out{};
        out.m[0][0] = 1.0f;
        out.m[1][1] = 1.0f;
        out.m[2][2] = 1.0f;
        out.m[3][3] = 1.0f;
        return out;
    }

    static Mat4 Translation(const Vec3& t) {
        Mat4 out = Identity();
        out.m[3][0] = t.x;
        out.m[3][1] = t.y;
        out.m[3][2] = t.z;
        return out;
    }

    static Mat4 RotationX(float rad) {
        Mat4 out = Identity();
        float c = std::cos(rad);
        float s = std::sin(rad);
        out.m[1][1] = c;  out.m[1][2] = s;
        out.m[2][1] = -s; out.m[2][2] = c;
        return out;
    }

    static Mat4 RotationY(float rad) {
        Mat4 out = Identity();
        float c = std::cos(rad);
        float s = std::sin(rad);
        out.m[0][0] = c;  out.m[0][2] = -s;
        out.m[2][0] = s;  out.m[2][2] = c;
        return out;
    }

    static Mat4 RotationZ(float rad) {
        Mat4 out = Identity();
        float c = std::cos(rad);
        float s = std::sin(rad);
        out.m[0][0] = c;  out.m[0][1] = s;
        out.m[1][0] = -s; out.m[1][1] = c;
        return out;
    }

    static Mat4 Scale(float s) {
        Mat4 out = Identity();
        out.m[0][0] = s;
        out.m[1][1] = s;
        out.m[2][2] = s;
        return out;
    }

    // Builds an orthonormal surface-aligned transform from Right (X), Forward (Y), Up (Z), and World Pos
    static Mat4 FromBasis(const Vec3& right, const Vec3& forward, const Vec3& up, const Vec3& pos, float scale = 1.0f) {
        Mat4 out = Identity();
        out.m[0][0] = right.x * scale;   out.m[0][1] = right.y * scale;   out.m[0][2] = right.z * scale;
        out.m[1][0] = forward.x * scale; out.m[1][1] = forward.y * scale; out.m[1][2] = forward.z * scale;
        out.m[2][0] = up.x * scale;      out.m[2][1] = up.y * scale;      out.m[2][2] = up.z * scale;
        out.m[3][0] = pos.x;             out.m[3][1] = pos.y;             out.m[3][2] = pos.z;
        return out;
    }

    Mat4 operator*(const Mat4& b) const {
        Mat4 r{};
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                r.m[i][j] = m[i][0] * b.m[0][j]
                          + m[i][1] * b.m[1][j]
                          + m[i][2] * b.m[2][j]
                          + m[i][3] * b.m[3][j];
            }
        }
        return r;
    }

    Vec3 TransformPoint(const Vec3& v) const {
        return {
            v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0] + m[3][0],
            v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1] + m[3][1],
            v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2] + m[3][2]
        };
    }

    Vec3 TransformNormal(const Vec3& v) const {
        Vec3 n{
            v.x * m[0][0] + v.y * m[1][0] + v.z * m[2][0],
            v.x * m[0][1] + v.y * m[1][1] + v.z * m[2][1],
            v.x * m[0][2] + v.y * m[1][2] + v.z * m[2][2]
        };
        return n.Normalized();
    }
};

// Stack-first then heap hybrid buffer to prevent per-frame heap churn
template <typename T, size_t InlineCap>
struct HybridBuffer {
    std::array<T, InlineCap> inlineItems{};
    std::vector<T> overflowItems{};
    size_t inlineCount = 0;

    void Clear() {
        inlineCount = 0;
        overflowItems.clear();
    }

    void ReserveOverflow(size_t cap) {
        overflowItems.reserve(cap);
    }

    void Push(const T& item) {
        if (inlineCount < InlineCap) {
            inlineItems[inlineCount++] = item;
            return;
        }
        overflowItems.push_back(item);
    }

    size_t Size() const { return inlineCount + overflowItems.size(); }

    const T& operator[](size_t idx) const {
        if (idx < inlineCount) return inlineItems[idx];
        return overflowItems[idx - inlineCount];
    }
};

enum class BiomeType : uint8_t {
    City = 0,
    Rural = 1,
    Desert = 2,
    Count = 3
};

enum class SpeciesId : uint8_t {
    // City Biome (5)
    CityCat = 0,
    CityDog = 1,
    CityRat = 2,
    CityGecko = 3,
    CityPigeon = 4,

    // Rural Biome (4)
    RuralDeer = 5,
    RuralBoar = 6,
    RuralFox = 7,
    RuralSparrow = 8,

    // Desert Biome (5)
    DesertCoyote = 9,
    DesertHare = 10,
    DesertIguana = 11,
    DesertAgama = 12,
    DesertCrow = 13,

    // Serpentine Reptiles (2)
    RuralViper = 14,
    DesertRattlesnake = 15,

    Count = 16
};

enum class AnimalAIState : uint8_t {
    Idle = 0,
    Wander = 1,
    ApproachFriendly = 2,
    EvadeVehicle = 3,
    Flee = 4,
    WallClimb = 5,
    BirdForage = 6,
    BirdFlight = 7
};

enum class IdleSubBehavior : uint8_t {
    LookAround = 0,
    LowerNeck = 1,
    RestLieDown = 2,
    Sleep = 3
};

enum class LogicLOD : uint8_t {
    Near = 0,   // Full every-frame IK + AI
    Mid = 1,    // Throttled every 2 frames
    Far = 2     // Simplified update every 4 frames
};

// 16-bone universal quadruped / climbing reptile / avian skeleton
// For birds (isAvian): FL_HIP/KNEE = Left Wing Inner/Tip, FR_HIP/KNEE = Right Wing Inner/Tip
enum BoneIndex : uint8_t {
    BONE_ROOT = 0,
    BONE_SPINE_MID = 1,
    BONE_CHEST = 2,
    BONE_NECK = 3,
    BONE_HEAD = 4,
    BONE_TAIL_BASE = 5,
    BONE_TAIL_TIP = 6,
    BONE_FL_HIP = 7,
    BONE_FL_KNEE = 8,
    BONE_FR_HIP = 9,
    BONE_FR_KNEE = 10,
    BONE_BL_HIP = 11,
    BONE_BL_KNEE = 12,
    BONE_BR_HIP = 13,
    BONE_BR_KNEE = 14,
    BONE_JAW_EAR = 15,
    BONE_COUNT = 16
};

inline float ClampFloat(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float LerpFloat(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float SmoothStep(float edge0, float edge1, float x) {
    float t = ClampFloat((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float WrapAngle(float rad) {
    while (rad > kPi) rad -= kTwoPi;
    while (rad < -kPi) rad += kTwoPi;
    return rad;
}

inline float LerpAngle(float a, float b, float t) {
    float diff = WrapAngle(b - a);
    return WrapAngle(a + diff * t);
}

inline Vec3 ProjectOntoPlane(const Vec3& vec, const Vec3& normal) {
    Vec3 projected = vec - normal * Vec3::Dot(vec, normal);
    float lenSq = projected.LengthSq();
    if (lenSq < 1e-6f) {
        // Fallback perpendicular axis when vec is parallel to normal
        Vec3 fallback = (std::abs(normal.z) < 0.9f) ? Vec3{ 0.0f, 0.0f, 1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
        projected = Vec3::Cross(fallback, normal);
        lenSq = projected.LengthSq();
        if (lenSq < 1e-6f) return { 0.0f, 1.0f, 0.0f };
    }
    return projected * (1.0f / std::sqrt(lenSq));
}

} // namespace tf
