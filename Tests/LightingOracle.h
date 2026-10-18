#pragma once

// Independent CPU reference for the lighting equation of Engine/Renderer/Shaders/ColoredPixel.hlsl
// (see Engine/Renderer/Lighting.h). It is written from the formulas, in double precision and
// without sharing any code with the engine, so a GPU test compares the real pixel against it.
// Only the conventions are shared: sRGB-authored colors, linear-light shading, directional lights
// that *travel* along their direction, Blinn-Phong with a white highlight.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace hollow::test::oracle {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
constexpr Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
constexpr Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
constexpr double Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double Length(Vec3 a) { return std::sqrt(Dot(a, a)); }
inline Vec3 Normalize(Vec3 a, Vec3 fallback = {}) {
    const double length = Length(a);
    return length > 0.0 && std::isfinite(length) ? a * (1.0 / length) : fallback;
}

inline double Clamp01(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }
inline double DecodeSrgb(double c) {
    c = Clamp01(c);
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
inline double EncodeSrgb(double c) {
    c = Clamp01(c);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}
inline Vec3 DecodeSrgb(Vec3 c) { return {DecodeSrgb(c.x), DecodeSrgb(c.y), DecodeSrgb(c.z)}; }
inline Vec3 EncodeSrgb(Vec3 c) { return {EncodeSrgb(c.x), EncodeSrgb(c.y), EncodeSrgb(c.z)}; }

struct Light {
    Vec3 direction{0.0, -1.0, 0.0}; // the way the light travels (not normalized)
    Vec3 color{1.0, 1.0, 1.0};      // sRGB
    double intensity = 1.0;
};

struct Scene {
    Vec3 ambientColor{1.0, 1.0, 1.0}; // sRGB
    double ambientIntensity = 1.0;
    std::vector<Light> lights;
    Vec3 camera{0.0, 0.0, 0.0};
};

struct Surface {
    Vec3 albedo{1.0, 1.0, 1.0}; // linear light: decoded vertex color * decoded base color * texel
    double specularIntensity = 0.0;
    double shininess = 32.0;
};

// Product of sRGB-authored colors in linear light, the way the pixel shader forms the albedo.
inline Vec3 Albedo(Vec3 vertexColor, Vec3 baseColor = {1.0, 1.0, 1.0}, Vec3 textureLinear = {1.0, 1.0, 1.0}) {
    return DecodeSrgb(vertexColor) * DecodeSrgb(baseColor) * textureLinear;
}

// Final display color in [0, 1] (sRGB-encoded, before the 8-bit quantization) of a surface point
// with the given world position and (unnormalized) world normal.
inline Vec3 Shade(const Scene& scene, const Surface& surface, Vec3 position, Vec3 normal) {
    const Vec3 n = Normalize(normal);
    const Vec3 v = Normalize(scene.camera - position, {0.0, 0.0, -1.0});
    Vec3 diffuse{};
    Vec3 specular{};
    for (const Light& light : scene.lights) {
        const Vec3 toLight = Normalize(light.direction * -1.0);
        const Vec3 radiance = DecodeSrgb(light.color) * light.intensity;
        const double nDotL = std::max(Dot(n, toLight), 0.0);
        diffuse = diffuse + radiance * nDotL;
        if (nDotL > 0.0) {
            const Vec3 h = Normalize(toLight + v);
            const double nDotH = std::max(Dot(n, h), 0.0);
            specular = specular + radiance * (surface.specularIntensity * std::pow(nDotH, surface.shininess));
        }
    }
    const Vec3 ambient = DecodeSrgb(scene.ambientColor) * scene.ambientIntensity;
    return EncodeSrgb(surface.albedo * (ambient + diffuse) + specular);
}

// 8-bit value the UNORM render target holds for a display color in [0, 1].
inline int To8Bit(double c) { return static_cast<int>(std::lround(Clamp01(c) * 255.0)); }

inline std::array<int, 3> To8Bit(Vec3 c) { return {To8Bit(c.x), To8Bit(c.y), To8Bit(c.z)}; }

} // namespace hollow::test::oracle
