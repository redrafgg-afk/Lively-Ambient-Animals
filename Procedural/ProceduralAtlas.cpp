#include "ProceduralAtlas.h"
#include <cmath>
#include <algorithm>
#include <cstring>

namespace tf {

namespace {

uint32_t Hash2D(int x, int y, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u
               + static_cast<uint32_t>(y) * 668265263u
               + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

float ValueNoise2D(float x, float y, uint32_t seed) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(ix);
    float fy = y - static_cast<float>(iy);
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);

    auto rand01 = [&](int cx, int cy) {
        return static_cast<float>(Hash2D(cx, cy, seed) & 0xFFFFu) / 65535.0f;
    };

    float v00 = rand01(ix, iy);
    float v10 = rand01(ix + 1, iy);
    float v01 = rand01(ix, iy + 1);
    float v11 = rand01(ix + 1, iy + 1);

    float top = v00 + (v10 - v00) * fx;
    float bot = v01 + (v11 - v01) * fx;
    return top + (bot - top) * fy;
}

float FbmNoise(float x, float y, uint32_t seed) {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;
    for (int i = 0; i < 4; ++i) {
        sum += ValueNoise2D(x * freq, y * freq, seed + static_cast<uint32_t>(i * 31)) * amp;
        freq *= 2.03f;
        amp *= 0.5f;
    }
    return sum;
}

uint32_t PackARGB(float r, float g, float b, float a = 1.0f) {
    uint32_t ir = static_cast<uint32_t>(ClampFloat(r, 0.0f, 1.0f) * 255.0f);
    uint32_t ig = static_cast<uint32_t>(ClampFloat(g, 0.0f, 1.0f) * 255.0f);
    uint32_t ib = static_cast<uint32_t>(ClampFloat(b, 0.0f, 1.0f) * 255.0f);
    uint32_t ia = static_cast<uint32_t>(ClampFloat(a, 0.0f, 1.0f) * 255.0f);
    return (ia << 24) | (ir << 16) | (ig << 8) | ib;
}

struct CoatStyle {
    float backR, backG, backB;
    float bellyR, bellyG, bellyB;
    float markR, markG, markB;
    int patternType; // 0=tabby/patch, 1=smooth fur, 2=deer spots, 3=coarse bristle, 4=reptile scales, 5=gecko spots, 6=bird feathers
    uint32_t seed;
};

constexpr CoatStyle kAtlasTiles[32] = {
    // Row 0: City Cats (4 variants)
    { 0.78f, 0.45f, 0.20f,  0.92f, 0.85f, 0.76f,  0.38f, 0.20f, 0.09f, 0, 101 },
    { 0.16f, 0.17f, 0.19f,  0.90f, 0.90f, 0.92f,  0.08f, 0.08f, 0.09f, 0, 202 },
    { 0.82f, 0.76f, 0.68f,  0.95f, 0.93f, 0.89f,  0.25f, 0.18f, 0.12f, 0, 303 },
    { 0.42f, 0.44f, 0.46f,  0.72f, 0.74f, 0.76f,  0.22f, 0.23f, 0.25f, 0, 404 },

    // Row 1: City Dogs & Rats
    { 0.65f, 0.44f, 0.24f,  0.84f, 0.72f, 0.54f,  0.24f, 0.16f, 0.10f, 0, 505 },
    { 0.24f, 0.19f, 0.15f,  0.55f, 0.42f, 0.28f,  0.12f, 0.10f, 0.08f, 1, 606 },
    { 0.34f, 0.31f, 0.29f,  0.56f, 0.51f, 0.48f,  0.20f, 0.18f, 0.17f, 1, 707 },
    { 0.22f, 0.20f, 0.20f,  0.45f, 0.40f, 0.39f,  0.14f, 0.12f, 0.12f, 1, 808 },

    // Row 2: Rural Deer, Boar, Fox
    { 0.62f, 0.38f, 0.20f,  0.88f, 0.82f, 0.72f,  0.94f, 0.90f, 0.82f, 2, 909 },
    { 0.54f, 0.35f, 0.21f,  0.80f, 0.73f, 0.63f,  0.42f, 0.26f, 0.15f, 1, 1010 },
    { 0.26f, 0.20f, 0.16f,  0.38f, 0.30f, 0.24f,  0.14f, 0.11f, 0.09f, 3, 1111 },
    { 0.80f, 0.34f, 0.12f,  0.93f, 0.90f, 0.86f,  0.16f, 0.13f, 0.12f, 1, 1212 },

    // Row 3: Desert Coyote, Hare, Iguana (x2)
    { 0.66f, 0.55f, 0.40f,  0.86f, 0.80f, 0.68f,  0.36f, 0.30f, 0.22f, 1, 1313 },
    { 0.68f, 0.60f, 0.49f,  0.90f, 0.87f, 0.80f,  0.48f, 0.41f, 0.33f, 1, 1414 },
    { 0.36f, 0.50f, 0.28f,  0.64f, 0.68f, 0.44f,  0.18f, 0.26f, 0.15f, 4, 1515 },
    { 0.58f, 0.46f, 0.28f,  0.78f, 0.68f, 0.48f,  0.30f, 0.22f, 0.13f, 4, 1616 },

    // Row 4: Wall-Climbing Lizards (City Gecko x2, Desert Agama x2)
    { 0.52f, 0.56f, 0.46f,  0.82f, 0.80f, 0.72f,  0.22f, 0.24f, 0.18f, 5, 1717 }, // House Wall Gecko
    { 0.68f, 0.58f, 0.38f,  0.88f, 0.84f, 0.74f,  0.35f, 0.22f, 0.12f, 5, 1818 }, // Spotted Gecko
    { 0.72f, 0.44f, 0.22f,  0.86f, 0.74f, 0.52f,  0.26f, 0.36f, 0.48f, 5, 1919 }, // Red/Blue Rock Agama
    { 0.62f, 0.48f, 0.30f,  0.82f, 0.74f, 0.58f,  0.32f, 0.24f, 0.16f, 4, 2020 }, // Sandy Rock Agama

    // Row 5: City Pigeons (2 variants) & Rural Sparrows (2 variants)
    { 0.44f, 0.48f, 0.54f,  0.58f, 0.62f, 0.68f,  0.18f, 0.38f, 0.32f, 6, 2121 }, // Classic Grey-Blue Pigeon
    { 0.68f, 0.66f, 0.64f,  0.84f, 0.82f, 0.80f,  0.24f, 0.22f, 0.22f, 6, 2222 }, // White/Grey Urban Pigeon
    { 0.48f, 0.34f, 0.20f,  0.78f, 0.72f, 0.62f,  0.22f, 0.15f, 0.09f, 6, 2323 }, // Brown Meadow Sparrow
    { 0.56f, 0.42f, 0.24f,  0.84f, 0.78f, 0.66f,  0.28f, 0.19f, 0.11f, 6, 2424 }, // Golden Field Sparrow

    // Row 6: Desert Crows / Vultures (2 variants) + Extra Variants
    { 0.14f, 0.15f, 0.18f,  0.22f, 0.23f, 0.27f,  0.07f, 0.08f, 0.10f, 6, 2525 }, // Glossy Desert Crow
    { 0.24f, 0.20f, 0.18f,  0.36f, 0.30f, 0.26f,  0.12f, 0.10f, 0.09f, 6, 2626 }, // Brown-Black Raven
    { 0.24f, 0.36f, 0.18f,  0.68f, 0.74f, 0.56f,  0.09f, 0.14f, 0.07f, 7, 2727 }, // Forest Green Viper
    { 0.46f, 0.28f, 0.15f,  0.82f, 0.74f, 0.60f,  0.14f, 0.08f, 0.05f, 7, 2828 }, // Copper Timber Viper

    // Row 7: Desert Rattlesnake (2 variants) + Extra Coat Seeds
    { 0.66f, 0.54f, 0.36f,  0.88f, 0.83f, 0.72f,  0.24f, 0.17f, 0.11f, 7, 2929 }, // Western Diamondback
    { 0.74f, 0.62f, 0.42f,  0.92f, 0.88f, 0.78f,  0.32f, 0.22f, 0.14f, 7, 3030 }, // Mojave Rattlesnake
    { 0.64f, 0.52f, 0.38f,  0.86f, 0.80f, 0.70f,  0.40f, 0.32f, 0.22f, 1, 3131 },
    { 0.20f, 0.22f, 0.24f,  0.44f, 0.46f, 0.50f,  0.10f, 0.11f, 0.12f, 6, 3232 }
};

} // namespace

ProceduralAtlas::~ProceduralAtlas() {
    Release();
}

void ProceduralAtlas::StartAsyncGeneration() {
    if (workerThread_.joinable()) {
        workerThread_.join();
    }
    generationComplete_.store(false, std::memory_order_release);
    uploaded_.store(false, std::memory_order_release);
    workerThread_ = std::thread(&ProceduralAtlas::WorkerGeneratePixels, this);
}

void ProceduralAtlas::WorkerGeneratePixels() {
    stagingPixels_.resize(kAtlasWidth * kAtlasHeight);
    constexpr uint32_t kTileW = kAtlasWidth / kCols;   // 128
    constexpr uint32_t kTileH = kAtlasHeight / kRows;  // 128

    for (uint32_t ty = 0; ty < kRows; ++ty) {
        for (uint32_t tx = 0; tx < kCols; ++tx) {
            const CoatStyle& style = kAtlasTiles[ty * kCols + tx];

            for (uint32_t py = 0; py < kTileH; ++py) {
                float v = static_cast<float>(py) / static_cast<float>(kTileH - 1);
                float bellyBlend = SmoothStep(0.45f, 0.92f, v);

                for (uint32_t px = 0; px < kTileW; ++px) {
                    float u = static_cast<float>(px) / static_cast<float>(kTileW - 1);

                    float fiber = FbmNoise(u * 10.0f, v * 34.0f, style.seed);
                    float fine = ValueNoise2D(u * 28.0f, v * 72.0f, style.seed + 77u);

                    float r = LerpFloat(style.backR, style.bellyR, bellyBlend);
                    float g = LerpFloat(style.backG, style.bellyG, bellyBlend);
                    float b = LerpFloat(style.backB, style.bellyB, bellyBlend);

                    float patternMask = 0.0f;
                    if (style.patternType == 0) {
                        float wave = std::sin(u * 26.0f + FbmNoise(u * 6.0f, v * 6.0f, style.seed + 5u) * 4.5f);
                        patternMask = ClampFloat((wave - 0.35f) * 1.8f, 0.0f, 1.0f) * (1.0f - bellyBlend * 0.85f);
                    } else if (style.patternType == 2) {
                        float cellX = std::fmod(u * 9.0f + 0.5f, 1.0f) - 0.5f;
                        float cellY = std::fmod(v * 9.0f + 0.5f, 1.0f) - 0.5f;
                        float jitter = ValueNoise2D(std::floor(u * 9.0f), std::floor(v * 9.0f), style.seed + 19u) * 0.25f;
                        float dist = std::sqrt(cellX * cellX + cellY * cellY) + jitter;
                        if (dist < 0.24f && v < 0.55f) {
                            patternMask = ClampFloat((0.24f - dist) * 8.0f, 0.0f, 0.85f);
                        }
                    } else if (style.patternType == 3) {
                        float bristle = ValueNoise2D(u * 18.0f, v * 90.0f, style.seed + 41u);
                        patternMask = ClampFloat((bristle - 0.45f) * 1.7f, 0.0f, 0.75f);
                    } else if (style.patternType == 4) {
                        float sx = std::sin(u * 48.0f) * std::cos(v * 48.0f);
                        patternMask = ClampFloat(1.0f - std::abs(sx) * 1.4f, 0.0f, 1.0f) * 0.65f;
                    } else if (style.patternType == 5) {
                        // Gecko / Agama dorsal bands and tubercles
                        float band = std::sin(u * 32.0f + std::cos(v * 14.0f) * 1.4f);
                        float dots = ValueNoise2D(u * 36.0f, v * 36.0f, style.seed + 13u);
                        patternMask = ClampFloat((band * 0.5f + dots * 0.6f - 0.35f) * 1.5f, 0.0f, 0.85f) * (1.0f - bellyBlend);
                    }
                    else if (style.patternType == 6) {
                        // Overlapping avian feather scallops
                        float rowShift = std::floor(u * 14.0f) * 0.5f;
                        float fx = std::fmod(u * 14.0f, 1.0f) - 0.5f;
                        float fy = std::fmod(v * 16.0f + rowShift, 1.0f) - 0.5f;
                        float featherEdge = ClampFloat((fx * fx + fy * fy) * 3.2f, 0.0f, 1.0f);
                        patternMask = featherEdge * 0.62f;
                    }
                    else if (style.patternType == 7) {
                        // Serpentine diamondback dorsal blotches + hexagonal scale grid
                        float uCell = std::fmod(u * 9.0f, 1.0f) - 0.5f;
                        float vBack = std::abs(v - 0.0f);
                        float diamond = std::abs(uCell) * 1.45f + vBack * 1.65f;
                        float blotch = ClampFloat((0.68f - diamond) * 3.4f, 0.0f, 0.90f);
                        float scaleGrid = std::abs(std::sin(u * 62.0f + std::floor(v * 34.0f) * 1.57f))
                            * std::abs(std::cos(v * 34.0f));
                        float scaleRim = ClampFloat((0.35f - scaleGrid) * 1.8f, 0.0f, 0.35f);
                        patternMask = ClampFloat(blotch + scaleRim * (1.0f - bellyBlend * 0.75f), 0.0f, 0.92f);
                    }

                    r = LerpFloat(r, style.markR, patternMask);
                    g = LerpFloat(g, style.markG, patternMask);
                    b = LerpFloat(b, style.markB, patternMask);

                    float shade = 0.82f + fiber * 0.24f + (fine - 0.5f) * 0.12f;
                    r *= shade;
                    g *= shade;
                    b *= shade;

                    uint32_t outX = tx * kTileW + px;
                    uint32_t outY = ty * kTileH + py;
                    stagingPixels_[outY * kAtlasWidth + outX] = PackARGB(r, g, b, 1.0f);
                }
            }
        }
    }

    // Precompute full mipmap chain on worker thread to avoid mid-scene GPU mipgen state changes
    auto avg4 = [](uint32_t c00, uint32_t c10, uint32_t c01, uint32_t c11) -> uint32_t {
        uint32_t a = (((c00 >> 24) & 0xFFu) + ((c10 >> 24) & 0xFFu) + ((c01 >> 24) & 0xFFu) + ((c11 >> 24) & 0xFFu) + 2u) >> 2;
        uint32_t r = (((c00 >> 16) & 0xFFu) + ((c10 >> 16) & 0xFFu) + ((c01 >> 16) & 0xFFu) + ((c11 >> 16) & 0xFFu) + 2u) >> 2;
        uint32_t g = (((c00 >> 8) & 0xFFu) + ((c10 >> 8) & 0xFFu) + ((c01 >> 8) & 0xFFu) + ((c11 >> 8) & 0xFFu) + 2u) >> 2;
        uint32_t b = ((c00 & 0xFFu) + (c10 & 0xFFu) + (c01 & 0xFFu) + (c11 & 0xFFu) + 2u) >> 2;
        return (a << 24) | (r << 16) | (g << 8) | b;
        };

    size_t srcOffset = 0;
    uint32_t srcW = kAtlasWidth;
    uint32_t srcH = kAtlasHeight;
    while (srcW > 1 || srcH > 1) {
        uint32_t dstW = (srcW > 1) ? (srcW >> 1) : 1u;
        uint32_t dstH = (srcH > 1) ? (srcH >> 1) : 1u;
        size_t dstOffset = stagingPixels_.size();
        stagingPixels_.resize(dstOffset + static_cast<size_t>(dstW) * static_cast<size_t>(dstH));

        for (uint32_t y = 0; y < dstH; ++y) {
            uint32_t sy0 = y * 2;
            uint32_t sy1 = (sy0 + 1 < srcH) ? (sy0 + 1) : sy0;
            for (uint32_t x = 0; x < dstW; ++x) {
                uint32_t sx0 = x * 2;
                uint32_t sx1 = (sx0 + 1 < srcW) ? (sx0 + 1) : sx0;
                uint32_t c00 = stagingPixels_[srcOffset + sy0 * srcW + sx0];
                uint32_t c10 = stagingPixels_[srcOffset + sy0 * srcW + sx1];
                uint32_t c01 = stagingPixels_[srcOffset + sy1 * srcW + sx0];
                uint32_t c11 = stagingPixels_[srcOffset + sy1 * srcW + sx1];
                stagingPixels_[dstOffset + y * dstW + x] = avg4(c00, c10, c01, c11);
            }
        }

        srcOffset = dstOffset;
        srcW = dstW;
        srcH = dstH;
    }

    generationComplete_.store(true, std::memory_order_release);
}

void ProceduralAtlas::UpdateMainThread() {
    if (uploaded_.load(std::memory_order_acquire)) return;
    if (!generationComplete_.load(std::memory_order_acquire)) return;

    if (workerThread_.joinable()) {
        workerThread_.join();
    }

    if (!raster_) {
        raster_ = RwRasterCreate(
            static_cast<RwInt32>(kAtlasWidth),
            static_cast<RwInt32>(kAtlasHeight),
            0,
            rwRASTERTYPETEXTURE | rwRASTERFORMAT8888
        );
    }

    if (!raster_) {
        return;
    }

    RwUInt8* lockedPixels = RwRasterLock(raster_, 0, rwRASTERLOCKWRITE);
    if (!lockedPixels) {
        return;
    }

    const int32_t pitch = raster_->stride;
    for (uint32_t y = 0; y < kAtlasHeight; ++y) {
        std::memcpy(
            lockedPixels + static_cast<size_t>(y) * static_cast<size_t>(pitch),
            &stagingPixels_[static_cast<size_t>(y) * static_cast<size_t>(kAtlasWidth)],
            static_cast<size_t>(kAtlasWidth) * sizeof(uint32_t)
        );
    }
    RwRasterUnlock(raster_);

    stagingPixels_.clear();
    stagingPixels_.shrink_to_fit();
    uploaded_.store(true, std::memory_order_release);
}

void ProceduralAtlas::Release() {
    if (workerThread_.joinable()) {
        workerThread_.join();
    }
    if (raster_) {
        RwRasterDestroy(raster_);
        raster_ = nullptr;
    }
    uploaded_.store(false, std::memory_order_release);
}

UVRect ProceduralAtlas::GetSpeciesUVRect(SpeciesId species, uint32_t seed) {
    uint32_t tileIdx = 0;
    switch (species) {
    case SpeciesId::CityCat:      tileIdx = 0 + (seed % 4u); break;
    case SpeciesId::CityDog:      tileIdx = 4 + (seed % 2u); break;
    case SpeciesId::CityRat:      tileIdx = 6 + (seed % 2u); break;
    case SpeciesId::CityGecko:    tileIdx = 16 + (seed % 2u); break;
    case SpeciesId::CityPigeon:   tileIdx = 20 + (seed % 2u); break;
    case SpeciesId::RuralDeer:    tileIdx = 8 + (seed % 2u); break;
    case SpeciesId::RuralBoar:    tileIdx = 10; break;
    case SpeciesId::RuralFox:     tileIdx = 11; break;
    case SpeciesId::RuralSparrow: tileIdx = 22 + (seed % 2u); break;
    case SpeciesId::DesertCoyote: tileIdx = 12; break;
    case SpeciesId::DesertHare:   tileIdx = 13; break;
    case SpeciesId::DesertIguana: tileIdx = 14 + (seed % 2u); break;
    case SpeciesId::DesertAgama:  tileIdx = 18 + (seed % 2u); break;
    case SpeciesId::DesertCrow:        tileIdx = 24 + (seed % 2u); break;
    case SpeciesId::RuralViper:        tileIdx = 26 + (seed % 2u); break;
    case SpeciesId::DesertRattlesnake: tileIdx = 28 + (seed % 2u); break;
    default:                           tileIdx = 0; break;
    }

    uint32_t tx = tileIdx % kCols;
    uint32_t ty = tileIdx / kCols;
    constexpr float stepU = 1.0f / static_cast<float>(kCols);
    constexpr float stepV = 1.0f / static_cast<float>(kRows);
    constexpr float padU = 2.0f / static_cast<float>(kAtlasWidth);
    constexpr float padV = 2.0f / static_cast<float>(kAtlasHeight);

    return {
        tx * stepU + padU,
        ty * stepV + padV,
        (tx + 1) * stepU - padU,
        (ty + 1) * stepV - padV
    };
}

} // namespace tf
