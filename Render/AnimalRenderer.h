#pragma once

#include "../Core/Types.h"
#include "../Procedural/ProceduralAtlas.h"
#include "../Procedural/ProceduralMeshBuilder.h"
#include "../World/AnimalManager.h"
#include <vector>
#include <cstdint>

namespace tf {

    class AnimalRenderer {
    public:
        static constexpr uint32_t kMaxBatchVertices = 32768;
        static constexpr uint32_t kMaxBatchIndices = 98304;

        AnimalRenderer() = default;
        ~AnimalRenderer();

        void Init();
        void Release();

        void Render(const AnimalManager& manager, float maxRenderDist = 200.0f);

    private:
        ProceduralAtlas atlas_{};

        std::vector<AnimalVertex> batchVertices_;
        std::vector<uint16_t> batchIndices_;
    };

} // namespace tf
