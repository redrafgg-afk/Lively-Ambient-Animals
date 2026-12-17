#pragma once

#include "../Core/Types.h"
#include "RenderWare.h"
#include <vector>
#include <thread>
#include <atomic>
#include <cstdint>

namespace tf {

    struct UVRect {
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 1.0f;
        float v1 = 1.0f;
    };

    class ProceduralAtlas {
    public:
        static constexpr uint32_t kAtlasWidth = 512;
        static constexpr uint32_t kAtlasHeight = 1024;
        static constexpr uint32_t kCols = 4;
        static constexpr uint32_t kRows = 8;

        ProceduralAtlas() = default;
        ~ProceduralAtlas();

        void StartAsyncGeneration();
        void UpdateMainThread();
        void Release();

        RwRaster* GetRaster() const { return raster_; }
        bool IsReady() const { return uploaded_.load(std::memory_order_acquire); }

        static UVRect GetSpeciesUVRect(SpeciesId species, uint32_t seed);

    private:
        void WorkerGeneratePixels();

        std::vector<uint32_t> stagingPixels_;
        std::thread workerThread_;
        std::atomic<bool> generationComplete_{ false };
        std::atomic<bool> uploaded_{ false };
        RwRaster* raster_ = nullptr;
    };

} // namespace tf