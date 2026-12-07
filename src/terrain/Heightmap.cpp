// =============================================================================
//  Heightmap.cpp   -  Owner: Role B
//
//  makeTestTerrain() and value() give a procedural fallback.  load() reads a real
//  grayscale PNG (8- or 16-bit) with stb_image, so brightness becomes height.
// =============================================================================
#include "terrain/Heightmap.h"

#include <algorithm>   // std::clamp
#include <cmath>       // std::sin, std::cos
#include <cstdio>      // std::printf
#include <stb_image.h> // stbi_load / stbi_load_16 (the code itself lives in StbImage.cpp)

// True only for a positive power of two (1, 2, 4, 8, ...).  A 2^n + 1 heightmap
// therefore has (side - 1) passing this test.
static bool isPowerOfTwo(int n) {
    return n > 0 && (n & (n - 1)) == 0;
}

// Loads an 8- or 16-bit grayscale PNG.  The size must be square and 2^n + 1
// (1025, 2049, ...) so chunks (128 quads) and LOD strides divide it evenly.
bool Heightmap::load(const std::string& path) {
    // Peek at the size first (no full decode) so we can reject bad files early.
    int w = 0, h = 0, channels = 0;
    if (!stbi_info(path.c_str(), &w, &h, &channels)) {
        std::printf("[Heightmap] '%s' not found or not an image.\n", path.c_str());
        return false;
    }
    if (w != h || !isPowerOfTwo(w - 1)) {
        std::printf("[Heightmap] '%s' is %dx%d; need a square 2^n+1 image (1025, 2049, ...).\n",
                    path.c_str(), w, h);
        return false;
    }

    m_size = w;
    m_values.resize((size_t)m_size * m_size);
    const bool is16bit = stbi_is_16_bit(path.c_str());

    // Force a single grayscale channel ("1"), then rescale to the 0..1 range.
    if (is16bit) {
        unsigned short* pixels = stbi_load_16(path.c_str(), &w, &h, &channels, 1);
        if (!pixels) { std::printf("[Heightmap] failed to read '%s'.\n", path.c_str()); return false; }
        for (size_t i = 0; i < m_values.size(); ++i)
            m_values[i] = pixels[i] / 65535.0f;
        stbi_image_free(pixels);
    } else {
        unsigned char* pixels = stbi_load(path.c_str(), &w, &h, &channels, 1);
        if (!pixels) { std::printf("[Heightmap] failed to read '%s'.\n", path.c_str()); return false; }
        for (size_t i = 0; i < m_values.size(); ++i)
            m_values[i] = pixels[i] / 255.0f;
        stbi_image_free(pixels);
    }

    std::printf("[Heightmap] loaded '%s' (%d x %d, %s).\n",
                path.c_str(), m_size, m_size, is16bit ? "16-bit" : "8-bit");
    return true;
}

// A few overlapping sine waves: gives hills and valleys that look roughly like terrain.
void Heightmap::makeTestTerrain(int size) {
    m_size = size;
    m_values.resize(size * size);

    for (int z = 0; z < size; ++z) {
        for (int x = 0; x < size; ++x) {
            float h = 0.5f
                    + 0.25f * std::sin(x * 0.010f) * std::cos(z * 0.012f)   // big hills
                    + 0.10f * std::sin(x * 0.037f + z * 0.021f)             // medium ridges
                    + 0.03f * std::sin(x * 0.110f) * std::sin(z * 0.130f);  // small bumps
            m_values[z * size + x] = std::clamp(h, 0.0f, 1.0f);
        }
    }
}

float Heightmap::value(int x, int z) const {
    // Clamp so that asking for a pixel just outside the map is safe
    // (needed by the normal calculation at the borders).
    x = std::clamp(x, 0, m_size - 1);
    z = std::clamp(z, 0, m_size - 1);
    return m_values[z * m_size + x];
}
