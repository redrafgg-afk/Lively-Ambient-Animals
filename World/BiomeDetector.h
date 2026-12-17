#pragma once
#include <cstdint>
#include "../Core/Types.h"
#include "../Core/Config.h"

namespace tf {

    struct GroundSample {
        Vec3 point{ 0.0f, 0.0f, 0.0f };
        Vec3 normal{ 0.0f, 0.0f, 1.0f };
        uint8_t surfaceId = 0;
        bool valid = false;
        bool underwater = false;
    };

    class BiomeDetector {
    public:
        // Keep default topMargin low (1.25f) so probes inside tunnels or multi-story garages do not poke through the roof above
        static GroundSample SampleGround(float x, float y, float startZ, float topMargin = 1.25f);
        static GroundSample SampleLineSegment(const Vec3& start, const Vec3& end);

        // Natural habitat & water safety filters
        static bool IsPointInWater(float x, float y, float groundZ, float* outWaterZ = nullptr);
        static bool HasDryShorelineBuffer(const Vec3& groundPos, float radiusMeters = 2.0f);
        static bool IsPointInInteriorOrCovered(const Vec3& groundPos);
        static bool IsValidNaturalSpawnPoint(const GroundSample& gs, BiomeType biome, bool isAvian);

        static BiomeType ClassifyLocation(const Vec3& pos, uint8_t surfaceId);
        static bool IsSurfaceWalkableForBiome(uint8_t surfaceId, BiomeType biome);
        static SpeciesId PickSpeciesForBiome(BiomeType biome, uint32_t randomSeed, const ModConfig& cfg);
        static SpeciesId GetBirdSpeciesForBiome(BiomeType biome, const ModConfig& cfg);
        static const char* GetBiomeName(BiomeType biome);
    };

} // namespace tf
