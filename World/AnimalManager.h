#pragma once
#include <vector>
#include <array>
#include <cstdint>
#include "../Core/Config.h"
#include "../Core/Types.h"
#include "../Animation/AnimTypes.h"
#include "../Animation/ProceduralAnimator.h"
#include "../Procedural/ProceduralMeshBuilder.h"
#include "BiomeDetector.h"

class CEntity;
class CPed;

namespace tf {

struct AnimalEntity {
    AnimalEntity() = default;

    bool active = false;
    bool isDead = false;
    uint32_t generation = 0;
    uint32_t flockId = 0;
    SpeciesId species = SpeciesId::CityCat;
    BiomeType biome = BiomeType::City;
    uint32_t coatSeed = 1;

    AnimalAIState aiState = AnimalAIState::Wander;
    IdleSubBehavior idleSub = IdleSubBehavior::LookAround;
    LogicLOD lod = LogicLOD::Near;
    AnimalAnimState anim{};

    // Native Singleplayer proxy CPed (invisible capsule for bullets, explosions, roadkill)
    CPed* proxyPed = nullptr;
    float lastProxyHealth = 100.0f;
    float corpseTimer = 0.0f;
    Vec3 corpseGroundPos{ 0.0f, 0.0f, 0.0f };
    Vec3 corpseGroundNormal{ 0.0f, 0.0f, 1.0f };
    Vec3 corpseKnockVel{ 0.0f, 0.0f, 0.0f };
    bool corpseKnockActive = false;

    Vec3 desiredForward{ 0.0f, 1.0f, 0.0f };
    Vec3 lookTargetPos{ 0.0f, 0.0f, 0.0f };
    Vec3 threatSourcePos{ 0.0f, 0.0f, 0.0f };
    Vec3 stuckCheckPos{ 0.0f, 0.0f, 0.0f };
    Vec3 lastSafeGroundPos{ 0.0f, 0.0f, 0.0f };
    Vec3 takeoffOriginPos{ 0.0f, 0.0f, 0.0f };
    bool hasLookTarget = false;
    float stateTimer = 0.0f;
    float idleSubTimer = 0.0f;
    float takeoffDelay = 0.0f;
    float stuckTimer = 0.0f;
    float submergedTimer = 0.0f;

    // Fear hysteresis, obstacle-steering lock, turn-side hysteresis & fast-unstuck state
    float alertTimer = 0.0f;
    float fleeCalmCooldown = 0.0f;
    float wallClimbCooldown = 0.0f;
    float flightTimer = 0.0f;
    float unstuckBoostTimer = 0.0f;
    float obstacleAvoidTimer = 0.0f;
    float turnCommitTimer = 0.0f;
    int8_t committedTurnSign = 0; // +1 = left, -1 = right, 0 = uncommitted
    uint8_t consecutiveStuckCount = 0;

    // Delta-time scalable LOD accumulators (FPS-independent scheduling)
    float stimulusAccumDt = 0.0f;
    float obstacleAccumDt = 0.0f;
    float groundAccumDt = 0.0f;
    float ikAccumDt = 0.0f;
    float proxySyncAccumDt = 0.0f;

    // Per-slot fade & flight ground-cache state (eliminates external auxiliary vectors)
    float fadeAlpha = 0.0f;
    float landingGraceTimer = 0.0f;
    float flightProbeAccumDt = 0.0f;
    float cachedGroundZ = -1000.0f;
    float cachedGroundNormalZ = 1.0f;
    bool cachedGroundValid = false;
    bool cachedOverWater = false;
    bool cachedOverWaterNow = false;
    bool cachedWaterAheadNear = false;
    bool fadingOut = false;

    // One-time cached species/scale metrics computed at spawn
    float cachedBodyMass = 14.0f;
    float cachedSeparationRadius = 0.75f;
    float cachedCorpseSideLift = 0.10f;
    float cachedShadowHalfLen = 0.30f;
    float cachedShadowHalfWid = 0.20f;
    float cachedDeadShadowHalfWid = 0.25f;
    float cachedProbeOriginZ = 0.25f;
    float cachedProbeDist = 0.85f;
    float cachedStepProbeTopZ = 0.85f;
    float cachedIkHalfLen = 0.25f;
    float cachedIkLat = 0.15f;
    float cachedMaxStepUp = 0.36f;
    float cachedMaxDropDown = 1.15f;
    float cachedStandoffDistSq = 256.0f;
};

struct PedStimulus {
    Vec3 pos;
    Vec3 forward;
    Vec3 vel;
    float speedMps;
    bool isFiring;
    bool isSilenced;
    bool isAiming;
    bool isRunning;
    bool isCrouching;
    bool isAirborne;
    bool isPlayer;
    bool isInWater;
};

struct VehicleStimulus {
    Vec3 pos;
    Vec3 forward;
    float speedMps;
    bool isHelicopter;
    bool isPlane;
    bool engineRunning;
    bool isSiren;
    bool isHonking;
};

struct ExplosionStimulus {
    Vec3 pos;
};

struct AcousticStimulus {
    Vec3 pos;
    float radiusSq;
    float ttl;
    bool isHighPriority;
};

template <typename T, size_t Capacity>
class StackStimulusBuffer {
public:
    void Clear() { count_ = 0; }
    bool Push(const T& item) {
        if (count_ >= Capacity) return false;
        data_[count_++] = item;
        return true;
    }
    void RemoveAtSwap(size_t idx) {
        if (idx >= count_) return;
        if (idx + 1 < count_) {
            data_[idx] = data_[count_ - 1];
        }
        count_--;
    }
    size_t Size() const { return count_; }
    T& operator[](size_t idx) { return data_[idx]; }
    const T& operator[](size_t idx) const { return data_[idx]; }

private:
    std::array<T, Capacity> data_{};
    size_t count_ = 0;
};

class AnimalManager {
public:
    void Init(const ModConfig& cfg);
    void Shutdown(const ModConfig& cfg);
    void Update(float dt, const ModConfig& cfg);

    bool SpawnAnimalAt(
        SpeciesId species,
        const Vec3& pos,
        float yaw,
        uint32_t coatSeed,
        float scale,
        const ModConfig& cfg,
        uint32_t flockId = 0,
        bool startAirborne = false,
        BiomeType spawnBiome = BiomeType::Count,
        const Vec3* customTakeoffOrigin = nullptr
    );
    int SpawnBirdFlockAt(
        SpeciesId birdSpecies,
        const Vec3& centerPos,
        int count,
        const ModConfig& cfg,
        bool startAirborne = false,
        const Vec3& inlandHint = { 0.0f, 0.0f, 0.0f },
        BiomeType spawnBiome = BiomeType::Count
    );
    void ClearAll(const ModConfig& cfg);

    const std::vector<AnimalEntity>& GetPool() const { return pool_; }
    const std::array<SpeciesMeshTemplate, static_cast<size_t>(SpeciesId::Count)>& GetTemplates() const {
        return templates_;
    }
    const SpeciesMeshTemplate& GetTemplate(SpeciesId id) const {
        return templates_[static_cast<size_t>(id)];
    }

    size_t GetActiveCount() const { return activeCount_; }
    size_t GetDeadCorpseCount() const { return deadCorpseCount_; }
    BiomeType GetCurrentPlayerBiome() const { return currentPlayerBiome_; }
    bool IsAnimalProxyPed(const CEntity* entity) const;

private:
    bool IsProxyPedValid(CPed* ped) const;
    CPed* CreateProxyPedForAnimal(AnimalEntity& a, const SpeciesDescriptor& desc, const ModConfig& cfg);
    void DestroyProxyPed(AnimalEntity& a);
    void SyncProxyPedAndDamage(AnimalEntity& a, const SpeciesDescriptor& desc, float dt, bool allowTransformSync, const ModConfig& cfg);
    void SpawnBloodSplatter(const Vec3& pos, const Vec3& dir, int count);
    void SubmitProportionalShadow(const AnimalEntity& a, const Vec3& playerPos, void* shadowTex);

    static constexpr size_t kSpatialGridDim = 16;
    static constexpr size_t kSpatialGridCells = kSpatialGridDim * kSpatialGridDim;
    static constexpr size_t kMaxSpatialEntities = 256;
    std::array<int16_t, kSpatialGridCells> spatialHead_{};
    std::array<int16_t, kMaxSpatialEntities> spatialNext_{};
    void RebuildSpatialGrid();

    void UpdateSingleAnimal(size_t selfIdx, AnimalEntity& a, float dt, const ModConfig& cfg);
    void ComputeAnimalSeparation(
        size_t selfIdx,
        const AnimalEntity& a,
        bool is3D,
        Vec3& outRepelDir,
        float& outMaxOverlap,
        float& outForwardBlock
    ) const;
    Vec3 ComputeContextFleeDirection(const AnimalEntity& a, const Vec3& rawAwayDir);
    void SteerAroundObstacles(AnimalEntity& a, float stepDt);
    void UpdateWallClimbingAnimal(AnimalEntity& a, const SpeciesDescriptor& desc, float dt);
    void UpdateBirdAnimal(size_t selfIdx, AnimalEntity& a, const SpeciesDescriptor& desc, float dt);
    void SampleAnimalFeetIK(AnimalEntity& a);
    void PushAcousticEvent(const Vec3& pos, float radius, bool isHighPriority, float ttl);
    void BuildWorldStimuli(float dt, const Vec3& playerPos, const Vec3& playerVel, float playerSpeed2D);
    void EvaluateStimuliForAnimal(AnimalEntity& a, const SpeciesDescriptor& desc);
    void TriggerFlockTakeoff(uint32_t flockId, const Vec3& threatPos);
    void TryBiomeAutoSpawn(
        const Vec3& playerPos,
        const Vec3& playerTravelDir,
        float playerSpeed2D,
        bool isPlayerInVehicle,
        const ModConfig& cfg
    );
    void MaybeCompactPool(float dt);
    uint32_t NextRand();
    float NextRand01();

    std::array<SpeciesMeshTemplate, static_cast<size_t>(SpeciesId::Count)> templates_{};
    std::vector<AnimalEntity> pool_;
    size_t activeCount_ = 0;
    size_t deadCorpseCount_ = 0;
    size_t deadSlotCount_ = 0;

    StackStimulusBuffer<PedStimulus, 48> pedStimuli_;
    StackStimulusBuffer<VehicleStimulus, 32> vehStimuli_;
    StackStimulusBuffer<ExplosionStimulus, 16> expStimuli_;
    StackStimulusBuffer<AcousticStimulus, 24> acousticStimuli_;

    BiomeType currentPlayerBiome_ = BiomeType::City;
    Vec3 lastBiomeSamplePos_{ 0.0f, 0.0f, -9999.0f };
    float cachedPlayerRefZ_ = 0.0f;
    bool hasCachedPlayerRefZ_ = false;
    float playerRefZCooldown_ = 0.0f;
    float biomeSampleCooldown_ = 0.0f;
    float autoSpawnCooldown_ = 0.0f;
    float poolCompactCooldown_ = 0.0f;
    bool proxyModelLoaded_ = false;
    bool playerIsAiming_ = false;

    uint32_t lastPlayerWeaponId_ = 0;
    uint32_t lastPlayerTotalAmmo_ = 0;

    uint32_t rngState_ = 0x9E3779B9u;
    uint32_t nextFlockId_ = 1;

    unsigned int trackedChaos_ = 0;
    unsigned int trackedWantedLevel_ = 0;
    bool animalDamagedThisFrame_ = false;
};

} // namespace tf
