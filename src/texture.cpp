#include "texture.h"

#include <glad/glad.h>
#include <cmath>
#include <cstdint>
#include <vector>

namespace
{
const float PI = 3.14159265358979323846f;

float clamp01(float x)
{
    if (x < 0.0f) return 0.0f;
    if (x > 1.0f) return 1.0f;
    return x;
}

float smooth01(float edge0, float edge1, float x)
{
    float t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

uint32_t mixBits(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

float hash2f(int x, int y, uint32_t seed)
{
    uint32_t h = (uint32_t)x * 374761393U + (uint32_t)y * 668265263U + seed;
    return (mixBits(h) & 0xFFFFFFu) / 16777215.0f;
}

int wrapIndex(int v, int period)
{
    v %= period;
    if (v < 0) v += period;
    return v;
}

// Value noise on a lattice that wraps every `period` cells, so the resulting
// texture tiles seamlessly.
float valueNoise(float x, float y, int period, uint32_t seed)
{
    int xi = (int)std::floor(x);
    int yi = (int)std::floor(y);
    float fx = x - (float)xi;
    float fy = y - (float)yi;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);

    float a = hash2f(wrapIndex(xi, period), wrapIndex(yi, period), seed);
    float b = hash2f(wrapIndex(xi + 1, period), wrapIndex(yi, period), seed);
    float c = hash2f(wrapIndex(xi, period), wrapIndex(yi + 1, period), seed);
    float d = hash2f(wrapIndex(xi + 1, period), wrapIndex(yi + 1, period), seed);

    float top = a * (1.0f - fx) + b * fx;
    float bottom = c * (1.0f - fx) + d * fx;
    return top * (1.0f - fy) + bottom * fy;
}

float fbm(float u, float v, uint32_t seed)
{
    float sum = 0.0f;
    float amp = 0.5f;
    int period = 8;
    for (int octave = 0; octave < 4; ++octave)
    {
        sum += amp * valueNoise(u * (float)period, v * (float)period, period, seed + (uint32_t)octave * 131u);
        amp *= 0.5f;
        period *= 2;
    }
    return sum / 0.9375f; // roughly 0..1
}

unsigned int makeTexture(int size, const std::vector<unsigned char>& rgb)
{
    unsigned int tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, size, size, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return tex;
}

void put(std::vector<unsigned char>& px, int size, int x, int y, float r, float g, float b)
{
    int o = (y * size + x) * 3;
    px[o + 0] = (unsigned char)(clamp01(r) * 255.0f);
    px[o + 1] = (unsigned char)(clamp01(g) * 255.0f);
    px[o + 2] = (unsigned char)(clamp01(b) * 255.0f);
}

// Pale yellow wallpaper with vertical stripes, damp stains near the floor.
std::vector<unsigned char> genWallpaper(int S)
{
    std::vector<unsigned char> px((size_t)S * S * 3);
    for (int y = 0; y < S; ++y)
    {
        for (int x = 0; x < S; ++x)
        {
            float u = (x + 0.5f) / (float)S;
            float v = (y + 0.5f) / (float)S;

            float n = fbm(u, v, 11u);
            float stripes = 0.5f + 0.5f * std::sin(u * 2.0f * PI * 16.0f);

            float r = 0.470f + (n - 0.5f) * 0.12f;
            float g = 0.455f + (n - 0.5f) * 0.11f;
            float b = 0.355f + (n - 0.5f) * 0.08f;
            float stripeTint = (stripes - 0.5f) * 0.040f;
            r += stripeTint;
            g += stripeTint;
            b += stripeTint * 0.8f;

            float stainNoise = fbm(u * 1.3f + 0.31f, v * 1.3f + 0.72f, 57u);
            float stain = smooth01(0.52f, 0.78f, stainNoise);
            r = r * (1.0f - stain * 0.52f) + 0.23f * stain * 0.52f;
            g = g * (1.0f - stain * 0.52f) + 0.22f * stain * 0.52f;
            b = b * (1.0f - stain * 0.52f) + 0.145f * stain * 0.52f;

            // Black-green mould blooms and long damp streaks.
            float mouldNoise = fbm(u * 2.4f + 0.12f, v * 2.1f + 0.44f, 123u);
            float mould = smooth01(0.58f, 0.78f, mouldNoise) * (0.30f + 0.70f * smooth01(0.78f, 0.10f, v));
            r *= 1.0f - mould * 0.46f;
            g *= 1.0f - mould * 0.38f;
            b *= 1.0f - mould * 0.34f;

            float dampMask = smooth01(0.42f, 0.02f, v) * (0.45f + 0.55f * fbm(u * 4.0f, v * 4.0f, 23u));
            r = r * (1.0f - dampMask * 0.55f) + 0.11f * dampMask * 0.55f;
            g = g * (1.0f - dampMask * 0.55f) + 0.12f * dampMask * 0.55f;
            b = b * (1.0f - dampMask * 0.55f) + 0.09f * dampMask * 0.55f;

            float crack = smooth01(0.88f, 0.97f, fbm(u * 3.0f + 0.5f, v * 11.0f + 0.2f, 189u));
            r *= 1.0f - crack * 0.42f;
            g *= 1.0f - crack * 0.42f;
            b *= 1.0f - crack * 0.38f;

            float speckle = (hash2f(x, y, 95u) - 0.5f) * 0.045f;
            r += speckle;
            g += speckle;
            b += speckle * 0.8f;

            put(px, S, x, y, r, g, b);
        }
    }
    return px;
}

// Damp, mottled office carpet.
std::vector<unsigned char> genCarpet(int S)
{
    std::vector<unsigned char> px((size_t)S * S * 3);
    for (int y = 0; y < S; ++y)
    {
        for (int x = 0; x < S; ++x)
        {
            float u = (x + 0.5f) / (float)S;
            float v = (y + 0.5f) / (float)S;

            float fiber = fbm(u, v, 201u);
            float mottle = fbm(u * 0.9f + 0.2f, v * 0.9f + 0.6f, 13u);

            float r = 0.215f + (fiber - 0.5f) * 0.13f;
            float g = 0.195f + (fiber - 0.5f) * 0.11f;
            float b = 0.145f + (fiber - 0.5f) * 0.08f;

            float shade = 0.72f + 0.32f * mottle;
            r *= shade;
            g *= shade;
            b *= shade;

            float patchNoise = fbm(u * 1.2f + 0.45f, v * 1.2f + 0.15f, 71u);
            float patch = smooth01(0.58f, 0.82f, patchNoise);
            r = r * (1.0f - patch * 0.55f) + 0.070f * patch * 0.55f;
            g = g * (1.0f - patch * 0.55f) + 0.065f * patch * 0.55f;
            b = b * (1.0f - patch * 0.55f) + 0.045f * patch * 0.55f;

            float track = smooth01(0.18f, 0.45f, std::fabs(u - 0.5f));
            r *= 0.88f + 0.12f * track;
            g *= 0.88f + 0.12f * track;
            b *= 0.88f + 0.12f * track;

            put(px, S, x, y, r, g, b);
        }
    }
    return px;
}

// Suspended ceiling tiles: grid lines every UV tile plus water stains.
std::vector<unsigned char> genCeiling(int S)
{
    std::vector<unsigned char> px((size_t)S * S * 3);
    for (int y = 0; y < S; ++y)
    {
        for (int x = 0; x < S; ++x)
        {
            float u = (x + 0.5f) / (float)S;
            float v = (y + 0.5f) / (float)S;

            float fiber = fbm(u, v, 33u);
            float r = 0.505f + (fiber - 0.5f) * 0.075f;
            float g = 0.495f + (fiber - 0.5f) * 0.070f;
            float b = 0.425f + (fiber - 0.5f) * 0.060f;

            float stainNoise = fbm(u * 1.4f + 0.7f, v * 1.4f + 0.3f, 87u);
            float stain = smooth01(0.58f, 0.80f, stainNoise);
            r = r * (1.0f - stain * 0.52f) + 0.24f * stain * 0.52f;
            g = g * (1.0f - stain * 0.52f) + 0.22f * stain * 0.52f;
            b = b * (1.0f - stain * 0.52f) + 0.155f * stain * 0.52f;

            float edge = std::fmin(std::fmin(u, 1.0f - u), std::fmin(v, 1.0f - v));
            float grid = smooth01(0.016f, 0.004f, edge);
            r *= 1.0f - grid * 0.58f;
            g *= 1.0f - grid * 0.58f;
            b *= 1.0f - grid * 0.58f;

            float speckle = (hash2f(x, y, 61u) - 0.5f) * 0.045f;
            r += speckle;
            g += speckle;
            b += speckle;

            put(px, S, x, y, r, g, b);
        }
    }
    return px;
}

// Bright diffuser panel of the fluorescent fixture.
std::vector<unsigned char> genLamp(int S)
{
    std::vector<unsigned char> px((size_t)S * S * 3);
    for (int y = 0; y < S; ++y)
    {
        for (int x = 0; x < S; ++x)
        {
            float u = (x + 0.5f) / (float)S;
            float v = (y + 0.5f) / (float)S;

            float ribs = 0.5f + 0.5f * std::sin(u * 2.0f * PI * 12.0f);
            float r = 0.930f - 0.050f * ribs;
            float g = 0.895f - 0.050f * ribs;
            float b = 0.775f - 0.040f * ribs;

            float edge = std::fmin(std::fmin(u, 1.0f - u), std::fmin(v, 1.0f - v));
            float frame = smooth01(0.06f, 0.02f, edge);
            r *= 1.0f - frame * 0.55f;
            g *= 1.0f - frame * 0.55f;
            b *= 1.0f - frame * 0.55f;

            float grime = fbm(u * 3.0f, v * 3.0f, 211u);
            r *= 0.80f + 0.20f * grime;
            g *= 0.78f + 0.22f * grime;
            b *= 0.72f + 0.24f * grime;

            put(px, S, x, y, r, g, b);
        }
    }
    return px;
}

// Dark wood skirting board.
std::vector<unsigned char> genTrim(int S)
{
    std::vector<unsigned char> px((size_t)S * S * 3);
    for (int y = 0; y < S; ++y)
    {
        for (int x = 0; x < S; ++x)
        {
            float u = (x + 0.5f) / (float)S;
            float v = (y + 0.5f) / (float)S;

            float grainNoise = fbm(u * 2.0f, v * 2.0f, 303u);
            float grain = std::sin((v * 5.0f + grainNoise * 2.5f) * 2.0f * PI);

            float r = 0.165f + grain * 0.022f + (grainNoise - 0.5f) * 0.035f;
            float g = 0.125f + grain * 0.018f + (grainNoise - 0.5f) * 0.028f;
            float b = 0.082f + grain * 0.012f + (grainNoise - 0.5f) * 0.018f;

            put(px, S, x, y, r, g, b);
        }
    }
    return px;
}
} // namespace

Textures createTextures()
{
    const int S = 256;
    Textures t;
    t.wall = makeTexture(S, genWallpaper(S));
    t.carpet = makeTexture(S, genCarpet(S));
    t.ceiling = makeTexture(S, genCeiling(S));
    t.lamp = makeTexture(S, genLamp(S));
    t.trim = makeTexture(S, genTrim(S));
    return t;
}
