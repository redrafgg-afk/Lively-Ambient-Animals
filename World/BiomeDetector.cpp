#include "BiomeDetector.h"
#include "CWorld.h"
#include "CColPoint.h"
#include "CEntity.h"
#include <cmath>

namespace tf {

    GroundSample BiomeDetector::SampleGround(float x, float y, float startZ, float topMargin) {
        GroundSample res;
        CColPoint colPoint;
        CEntity* hitEntity = nullptr;

        float probeTopZ = startZ + topMargin;
        float probeBottomZ = startZ - 55.0f;
        CVector origin(x, y, probeTopZ);
        bool hit = CWorld::ProcessVerticalLine(
            origin,
            probeBottomZ,
            colPoint,
            hitEntity,
            true,   // buildings
            false,  // vehicles
            false,  // peds
            true,   // objects
            false,  // dummies
            false,  // doSeeThroughCheck
            nullptr
        );

        // Re-probe from startZ downward if topMargin poked through a tunnel ceiling or upper parking deck
        if (hit && colPoint.m_vecPoint.z > startZ + 0.35f && startZ > probeBottomZ) {
            hit = CWorld::ProcessVerticalLine(
                CVector(x, y, startZ),
                probeBottomZ,
                colPoint,
                hitEntity,
                true,   // buildings
                false,  // vehicles
                false,  // peds
                true,   // objects
                false,  // dummies
                false,  // doSeeThroughCheck
                nullptr
            );
        }

        // Skip underside ceiling polygons if hit
        if (hit && colPoint.m_vecNormal.z < 0.45f) {
            float retryTopZ = colPoint.m_vecPoint.z - 0.08f;
            if (retryTopZ > probeBottomZ) {
                hit = CWorld::ProcessVerticalLine(
                    CVector(x, y, retryTopZ),
                    probeBottomZ,
                    colPoint,
                    hitEntity,
                    true,   // buildings
                    false,  // vehicles
                    false,  // peds
                    true,   // objects
                    false,  // dummies
                    false,  // doSeeThroughCheck
                    nullptr
                );
            }
        }

        if (hit && colPoint.m_vecNormal.z >= 0.45f) {
            res.valid = true;
            res.point = { colPoint.m_vecPoint.x, colPoint.m_vecPoint.y, colPoint.m_vecPoint.z };
            res.normal = { colPoint.m_vecNormal.x, colPoint.m_vecNormal.y, colPoint.m_vecNormal.z };
            if (res.normal.LengthSq() < 0.01f) {
                res.normal = { 0.0f, 0.0f, 1.0f };
            }
            else {
                res.normal = res.normal.Normalized();
            }
            res.surfaceId = colPoint.m_nSurfaceTypeB;
            res.underwater = IsPointInWater(x, y, res.point.z, nullptr);
        }
        return res;
    }

    GroundSample BiomeDetector::SampleLineSegment(const Vec3& start, const Vec3& end) {
        GroundSample res;
        CColPoint colPoint;
        CEntity* hitEntity = nullptr;

        CVector cStart(start.x, start.y, start.z);
        CVector cEnd(end.x, end.y, end.z);

        bool hit = CWorld::ProcessLineOfSight(
            cStart,
            cEnd,
            colPoint,
            hitEntity,
            true,   // buildings
            false,  // vehicles
            false,  // peds
            true,   // objects
            false,  // dummies
            false,  // doSeeThroughCheck
            false,  // doCameraIgnoreCheck
            false   // doShootThroughCheck
        );

        if (hit) {
            res.valid = true;
            res.point = { colPoint.m_vecPoint.x, colPoint.m_vecPoint.y, colPoint.m_vecPoint.z };
            res.normal = { colPoint.m_vecNormal.x, colPoint.m_vecNormal.y, colPoint.m_vecNormal.z };
            if (res.normal.LengthSq() < 0.01f) {
                res.normal = { 0.0f, 0.0f, 1.0f };
            }
            else {
                res.normal = res.normal.Normalized();
            }
            res.surfaceId = colPoint.m_nSurfaceTypeB;
            res.underwater = IsPointInWater(res.point.x, res.point.y, res.point.z, nullptr);
        }
        return res;
    }

    bool BiomeDetector::IsPointInWater(float x, float y, float groundZ, float* outWaterZ) {
        // All GTA SA ocean, river, dam, and pool water blocks sit well below Z = 110m
        if (groundZ > 110.0f) {
            if (outWaterZ) *outWaterZ = -1000.0f;
            return false;
        }

        float waterZ = -1000.0f;
        // Probe near sea level when groundZ is deep underwater so CWaterLevel::GetWaterLevel reliably detects deep ocean/river blocks,
        // while still probing above groundZ for elevated reservoirs/dams (e.g. Sherman Dam) and bridges
        float probeZ = (groundZ < 1.0f) ? 2.0f : (groundZ + 1.5f);
        bool hasWater = plugin::CallAndReturn<bool, 0x6EB690, float, float, float, float*, bool, CVector*>(
            x, y, probeZ, &waterZ, true, nullptr
        );
        if (outWaterZ) {
            *outWaterZ = waterZ;
        }
        // Include a 0.55m wave/shoreline margin so shallow surf never counts as dry land
        return hasWater && (waterZ >= groundZ - 0.55f);
    }

    bool BiomeDetector::HasDryShorelineBuffer(const Vec3& groundPos, float radiusMeters) {
        if (radiusMeters <= 0.05f) {
            return !IsPointInWater(groundPos.x, groundPos.y, groundPos.z, nullptr);
        }

        const float offsets[4][2] = {
            {  radiusMeters,  0.0f },
            { -radiusMeters,  0.0f },
            {  0.0f,  radiusMeters },
            {  0.0f, -radiusMeters }
        };

        for (int i = 0; i < 4; ++i) {
            float sx = groundPos.x + offsets[i][0];
            float sy = groundPos.y + offsets[i][1];
            if (IsPointInWater(sx, sy, groundPos.z, nullptr)) {
                return false;
            }
        }
        return true;
    }

    bool BiomeDetector::IsPointInInteriorOrCovered(const Vec3& groundPos) {
        int currArea = *reinterpret_cast<int*>(0xB72914);
        if (currArea != 0) {
            return true;
        }
        if (groundPos.z > 900.0f) {
            return true;
        }

        // Upward ceiling probe: reject tunnels, underpasses, and covered parking garages
        CColPoint ceilCol;
        CEntity* ceilEnt = nullptr;
        if (CWorld::ProcessVerticalLine(
            CVector(groundPos.x, groundPos.y, groundPos.z + 0.35f),
            groundPos.z + 18.0f,
            ceilCol,
            ceilEnt,
            true,   // buildings
            false,  // vehicles
            false,  // peds
            true,   // objects
            false,  // dummies
            false,  // doSeeThroughCheck
            nullptr
        )) {
            return true;
        }

        return false;
    }

    bool BiomeDetector::IsValidNaturalSpawnPoint(const GroundSample& gs, BiomeType biome, bool isAvian) {
        (void)biome;
        if (!gs.valid || gs.underwater) return false;

        if (IsPointInInteriorOrCovered(gs.point)) {
            return false;
        }

        // Reject sheer vertical walls/cliffs; allow roads, sidewalks, grass, dirt, sand, and walkable slopes
        if (gs.normal.z < 0.62f) {
            return false;
        }

        // Require a dry shoreline buffer around land animals so they do not spawn on narrow piers or water edges
        if (!isAvian && !HasDryShorelineBuffer(gs.point, 2.0f)) {
            return false;
        }

        return true;
    }

    BiomeType BiomeDetector::ClassifyLocation(const Vec3& pos, uint8_t surfaceId) {
        (void)surfaceId;

        // Northern desert & badlands (Bone County & Tierra Robada)
        if (pos.x > -950.0f && pos.y > 550.0f) {
            if (pos.x > 750.0f && pos.y > 600.0f && pos.y < 2900.0f && pos.z < 45.0f) {
                return BiomeType::City;
            }
            return BiomeType::Desert;
        }

        // Los Santos urban area
        if (pos.x > 150.0f && pos.y < -400.0f && pos.z < 55.0f) {
            return BiomeType::City;
        }

        // San Fierro urban area
        if (pos.x < -1450.0f && pos.y > -200.0f && pos.y < 1450.0f && pos.z < 75.0f) {
            return BiomeType::City;
        }

        return BiomeType::Rural;
    }

    bool BiomeDetector::IsSurfaceWalkableForBiome(uint8_t surfaceId, BiomeType biome) {
        bool isNaturalTerrain = (surfaceId >= 9 && surfaceId <= 27) || (surfaceId >= 80 && surfaceId <= 125);

        if (biome == BiomeType::Rural || biome == BiomeType::Desert) {
            return isNaturalTerrain;
        }

        // City biome: allow sidewalks, parks, dirt, and urban ground; reject steep rock cliffs
        return (surfaceId <= 35) || (surfaceId >= 80 && surfaceId <= 125);
    }

    SpeciesId BiomeDetector::PickSpeciesForBiome(BiomeType biome, uint32_t randomSeed, const ModConfig& cfg) {
        size_t bIdx = static_cast<size_t>(biome);
        if (bIdx >= ModConfig::kBiomeCount) {
            bIdx = 0;
        }

        uint32_t totalWeight = 0;
        for (size_t s = 0; s < ModConfig::kSpeciesCount; ++s) {
            int w = cfg.biomeSpeciesWeights[bIdx][s];
            if (w > 0) {
                totalWeight += static_cast<uint32_t>(w);
            }
        }

        if (totalWeight == 0) {
            return SpeciesId::Count;
        }

        uint32_t roll = randomSeed % totalWeight;
        uint32_t accum = 0;
        for (size_t s = 0; s < ModConfig::kSpeciesCount; ++s) {
            int w = cfg.biomeSpeciesWeights[bIdx][s];
            if (w <= 0) continue;
            accum += static_cast<uint32_t>(w);
            if (roll < accum) {
                return static_cast<SpeciesId>(s);
            }
        }

        return SpeciesId::Count;
    }

    SpeciesId BiomeDetector::GetBirdSpeciesForBiome(BiomeType biome, const ModConfig& cfg) {
        size_t bIdx = static_cast<size_t>(biome);
        if (bIdx < ModConfig::kBiomeCount) {
            const SpeciesId birds[3] = { SpeciesId::CityPigeon, SpeciesId::RuralSparrow, SpeciesId::DesertCrow };
            SpeciesId bestBird = SpeciesId::Count;
            int bestWeight = 0;
            for (SpeciesId bSp : birds) {
                int w = cfg.biomeSpeciesWeights[bIdx][static_cast<size_t>(bSp)];
                if (w > bestWeight) {
                    bestWeight = w;
                    bestBird = bSp;
                }
            }
            if (bestBird != SpeciesId::Count) {
                return bestBird;
            }
        }

        switch (biome) {
        case BiomeType::Rural:  return SpeciesId::RuralSparrow;
        case BiomeType::Desert: return SpeciesId::DesertCrow;
        case BiomeType::City:
        default:                return SpeciesId::CityPigeon;
        }
    }

    const char* BiomeDetector::GetBiomeName(BiomeType biome) {
        switch (biome) {
        case BiomeType::City:   return "City / Urban";
        case BiomeType::Rural:  return "Rural / Forest";
        case BiomeType::Desert: return "Desert / Badlands";
        default:                return "Unknown";
        }
    }

} // namespace tf
