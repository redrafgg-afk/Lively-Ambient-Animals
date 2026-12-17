#pragma once

#include "CVector.h"
#include <cstdint>
#include <cmath>

namespace tf {

    struct TrackedVehicleLight {
        CVector pos;
        CVector vel;
        CVector dir;
        float r;
        float g;
        float b;
        float range;
        float rangeSq;
        float invRangeSq;
        float outerCos;
        float outerCosSqSigned;
        float invOuterSpan;
        float innerCos;
        float invInnerSpan;
        float outerWeight;
        float innerWeight;
        float baseWeight;
        float dayVisibility;
        uint32_t phaseOffsetMs;
        uint8_t sirenMode; // 0 = none, 1 = police (red/blue), 2 = ambulance (red/white), 3 = firetruck (red/amber)
        uint8_t sirenSide; // 0 = single beacon, 1 = left bar, 2 = right bar
        bool isRear;
    };

    struct TrackedWorldLight {
        CVector pos;
        float r;
        float g;
        float b;
        float intensity;
        float radius;
        float radiusSq;
        float invRadiusSq;
        bool isOmni;
    };

    class AnimalLightTracker {
    public:
        static constexpr int MAX_VEHICLE_LIGHTS = 32;
        static constexpr int MAX_WORLD_LIGHTS = 32;

        static constexpr int LIGHT_GRID_DIM = 32;
        static constexpr int LIGHT_GRID_CELLS = LIGHT_GRID_DIM * LIGHT_GRID_DIM;
        static constexpr float LIGHT_GRID_CELL_SIZE = 8.0f;
        static constexpr float LIGHT_GRID_INV_CELL_SIZE = 1.0f / LIGHT_GRID_CELL_SIZE;

        static TrackedVehicleLight aVehicleLights[MAX_VEHICLE_LIGHTS];
        static int nVehicleLightCount;

        static TrackedWorldLight aWorldLights[MAX_WORLD_LIGHTS];
        static int nWorldLightCount;

        static uint32_t aVehLightGridMasks[LIGHT_GRID_CELLS];
        static uint32_t aWorldLightGridMasks[LIGHT_GRID_CELLS];
        static int nLightGridOriginX;
        static int nLightGridOriginY;

        static void Init();
        static void Shutdown();
        static void Update(float dt, const CVector& camPos, bool collectStandardLamps = true);
        static void EnsureReadyForFrame();

        static inline void QueryCellLightMasks(
            float x,
            float y,
            uint32_t& outVehMask,
            uint32_t& outWorldMask
        ) {
            int cx = static_cast<int>(std::floor(x * LIGHT_GRID_INV_CELL_SIZE)) - nLightGridOriginX;
            int cy = static_cast<int>(std::floor(y * LIGHT_GRID_INV_CELL_SIZE)) - nLightGridOriginY;
            if (static_cast<unsigned int>(cx) >= static_cast<unsigned int>(LIGHT_GRID_DIM) ||
                static_cast<unsigned int>(cy) >= static_cast<unsigned int>(LIGHT_GRID_DIM)) {
                outVehMask = 0u;
                outWorldMask = 0u;
                return;
            }
            int idx = cy * LIGHT_GRID_DIM + cx;
            outVehMask = aVehLightGridMasks[idx];
            outWorldMask = aWorldLightGridMasks[idx];
        }
    };

} // namespace tf
