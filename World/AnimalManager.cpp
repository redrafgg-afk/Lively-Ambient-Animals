#include "AnimalManager.h"
#include "common.h"
#include "CPed.h"
#include "CPlayerPed.h"
#include "CWeapon.h"
#include "CCivilianPed.h"
#include "CVehicle.h"
#include "CPools.h"
#include "CWorld.h"
#include "CColPoint.h"
#include "CStreaming.h"
#include "CModelInfo.h"
#include "CExplosion.h"
#include "CTimer.h"
#include "CWanted.h"
#include "Fx_c.h"
#include <cmath>
#include <algorithm>

namespace tf {

    namespace {
        constexpr unsigned int kProxyPedModelId = 7; // MODEL_MALE01 (built-in resident ped model)
        constexpr float kProxyPedPelvisOffsetZ = 0.95f; // GTA SA CPed origin is at pelvis (~0.95m above ground; prevents capsule ground embedding)
        constexpr float kMaxSpawnElevationDelta = 10.0f; // Prevent rooftop spawns > 10m above player elevation
        constexpr uint8_t kWeaponTypeFall = 54; // WEAPON_FALL in GTA SA v1.0 US

        inline float ComputeRealisticAnimalMass(const SpeciesDescriptor& desc, float scale) {
            const float s = ClampFloat(scale, 0.5f, 2.0f);
            const float volScale = s * s * s;

            if (desc.isAvian) {
                // Hollow-bone avian volumetric approximation (~0.25 kg small passerine to ~6.5 kg large raptor/pelican)
                float rx = std::max(desc.chestRadiusX, 0.04f);
                float len = std::max(desc.bodyLength, 0.18f);
                float volume = 2.094395f * rx * rx * len;
                return ClampFloat(volume * 265.0f * volScale, 0.20f, 8.5f);
            }

            if (desc.isSerpentine) {
                // Cylindrical body mass approximation (~0.6 kg small viper to ~28 kg large python)
                float r = std::max(desc.chestRadiusX, 0.02f);
                float len = std::max(desc.bodyLength, 0.45f);
                float volume = 3.1415926f * r * r * len;
                return ClampFloat(volume * 950.0f * volScale, 0.45f, 35.0f);
            }

            // Terrestrial quadruped / reptile ellipsoid trunk volume (~0.08 kg gecko/rat up to ~650 kg bear/bison)
            float rx = std::max(desc.chestRadiusX, 0.03f);
            float rz = std::max(rx * 1.15f, desc.shoulderHeight * 0.28f);
            float len = std::max(desc.bodyLength, 0.18f);
            float trunkVolume = 2.094395f * rx * rz * len;
            float density = desc.canClimbWalls ? 780.0f : 980.0f;
            return ClampFloat(trunkVolume * density * volScale, 0.08f, 750.0f);
        }

        inline void StabilizeProxyPedPhysics(CPed* ped, bool airborneOrProtected) {
            if (!ped) return;
            // +0x40 bit 1 (0x02) = bApplyGravity, +0x46C bit 0 (0x01) = bIsStanding
            // Never set +0x42 bit 4 (bIsStuck) or +0x40 bit 2 (bDisableCollisionForce) so vehicles never treat the proxy ped as infinite-mass geometry
            uint8_t* pedBytes = reinterpret_cast<uint8_t*>(ped);
            pedBytes[0x40] &= ~(0x02u | 0x04u | 0x40u);
            pedBytes[0x42] &= ~(0x02u | 0x10u);
            ped->m_vecMoveSpeed.z = 0.0f;
            if (airborneOrProtected) {
                pedBytes[0x46C] |= 0x01u;
            }
        }

// CEntity entity flags at offset 0x1C (GTA_SA.EXE v1.0 US):
// bit 0 (0x01) = bUsesCollision, bit 7 (0x80) = bIsVisible
inline void SetEntityVisible(CEntity* entity, bool visible) {
    if (!entity) return;
    uint8_t& flags = *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(entity) + 0x1C);
    if (visible) flags |= 0x80u;
    else flags &= ~0x80u;
}

inline bool IsEntityVisible(const CEntity* entity) {
    if (!entity) return false;
    const uint8_t flags = *reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(entity) + 0x1C);
    return (flags & 0x80u) != 0;
}

inline void SetEntityUsesCollision(CEntity* entity, bool usesCollision) {
    if (!entity) return;
    uint8_t& flags = *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(entity) + 0x1C);
    if (usesCollision) flags |= 0x01u;
    else flags &= ~0x01u;
}

RpAtomic* NoOpAtomicRenderCallback(RpAtomic* atomic) {
    return atomic;
}

RpAtomic* HideAtomicRenderCallback(RpAtomic* atomic, void* data) {
    (void)data;
    if (atomic) {
        atomic->object.object.flags &= ~rpATOMICRENDER;
        // Override render callback so shader/shadow passes that ignore rpATOMICRENDER still skip the human mesh
        atomic->renderCallBack = NoOpAtomicRenderCallback;
    }
    return atomic;
}

void HideProxyPedHumanMesh(CPed* ped) {
    if (ped && ped->m_pRwClump) {
        // CPed +0x474 bit 1 (0x02) = m_nPedFlags.bDontRender (GTA_SA.EXE v1.0 US)
        reinterpret_cast<uint8_t*>(ped)[0x474] |= 0x02u;
        RpClumpForAllAtomics(ped->m_pRwClump, HideAtomicRenderCallback, nullptr);
    }
}

inline Vec3 RotateAroundAxisZCached(const Vec3& v, float cosA, float sinA) {
    return { v.x * cosA - v.y * sinA, v.x * sinA + v.y * cosA, v.z };
}

Vec3 RotateAroundAxisZ(const Vec3& v, float angleRad) {
    return RotateAroundAxisZCached(v, std::cos(angleRad), std::sin(angleRad));
}
    } // namespace

uint32_t AnimalManager::NextRand() {
    uint32_t x = rngState_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState_ = x;
    return x;
}

float AnimalManager::NextRand01() {
    return static_cast<float>(NextRand() & 0xFFFFu) / 65535.0f;
}

void AnimalManager::Init(const ModConfig& cfg) {
    ProceduralMeshBuilder::BuildAllTemplates(templates_);
    pool_.clear();
    pool_.reserve(static_cast<size_t>(cfg.GetMaxConfiguredAnimalCap()) + 16);
    activeCount_ = 0;
    deadCorpseCount_ = 0;
    deadSlotCount_ = 0;
    lastBiomeSamplePos_ = { 0.0f, 0.0f, -9999.0f };
    cachedPlayerRefZ_ = 0.0f;
    hasCachedPlayerRefZ_ = false;
    playerRefZCooldown_ = 0.0f;
    biomeSampleCooldown_ = 0.0f;
    autoSpawnCooldown_ = 0.0f;
    poolCompactCooldown_ = 0.0f;
    proxyModelLoaded_ = false;
    playerIsAiming_ = false;
    lastPlayerWeaponId_ = 0;
    lastPlayerTotalAmmo_ = 0;
    pedStimuli_.Clear();
    vehStimuli_.Clear();
    expStimuli_.Clear();
    acousticStimuli_.Clear();
}

void AnimalManager::Shutdown(const ModConfig& cfg) {
    ClearAll(cfg);
    pool_.clear();
    pool_.shrink_to_fit();
    activeCount_ = 0;
    deadCorpseCount_ = 0;
    deadSlotCount_ = 0;
    hasCachedPlayerRefZ_ = false;
    proxyModelLoaded_ = false;
}

void AnimalManager::ClearAll(const ModConfig& cfg) {
    (void)cfg;
    for (auto& a : pool_) {
        if (a.proxyPed) {
            DestroyProxyPed(a);
        }
        if (a.active) {
            a.active = false;
            a.isDead = false;
            a.generation++;
        }
    }
    activeCount_ = 0;
    deadCorpseCount_ = 0;
    deadSlotCount_ = pool_.size();
    acousticStimuli_.Clear();
}

bool AnimalManager::IsAnimalProxyPed(const CEntity* entity) const {
    if (!entity || activeCount_ == 0 || !CPools::ms_pPedPool || !CPools::ms_pPedPool->m_pObjects) {
        return false;
    }

    const uintptr_t base = reinterpret_cast<uintptr_t>(CPools::ms_pPedPool->m_pObjects);
    const uintptr_t ptr = reinterpret_cast<uintptr_t>(entity);
    const size_t poolBytes = static_cast<size_t>(CPools::ms_pPedPool->m_nSize) * sizeof(CPed);
    if (ptr < base || ptr >= base + poolBytes) {
        return false;
    }

    // O(1) fast-reject: all proxy peds are spawned with m_nCreatedBy == 2 (MISSION_PED)
    if (reinterpret_cast<const CPed*>(entity)->m_nCreatedBy != 2) {
        return false;
    }

    for (const auto& a : pool_) {
        if (a.active && a.proxyPed == entity) {
            return true;
        }
    }
    return false;
}

bool AnimalManager::IsProxyPedValid(CPed* ped) const {
    if (!ped || !CPools::ms_pPedPool) {
        return false;
    }

    int idx = CPools::ms_pPedPool->GetIndex(ped);
    if (idx < 0 || idx >= CPools::ms_pPedPool->m_nSize) {
        return false;
    }

    if (CPools::ms_pPedPool->IsFreeSlotAtIndex(idx)) {
        return false;
    }

    const uintptr_t vtable = *reinterpret_cast<const uintptr_t*>(ped);
    if (vtable == 0 || vtable == 0x00863C40u) {
        return false;
    }

    if (!ped->m_pRwClump) {
        return false;
    }

    return true;
}

CPed* AnimalManager::CreateProxyPedForAnimal(AnimalEntity& a, const SpeciesDescriptor& desc, const ModConfig& cfg) {
    if (!cfg.IsNativeWorldWriteAllowed()) {
        return nullptr;
    }

    if (!CPools::ms_pPedPool) {
        return nullptr;
    }

    int totalSlots = CPools::ms_pPedPool->m_nSize;
    int usedSlots = CPools::ms_pPedPool->GetNoOfUsedSpaces();
    if ((totalSlots - usedSlots) <= cfg.minFreePedPoolSlots) {
        return nullptr;
    }

    if (!proxyModelLoaded_ || CStreaming::ms_aInfoForModel[kProxyPedModelId].m_nLoadState != 1) {
        // 0x12 = STREAMING_MISSION_REQUIRED (0x02) | STREAMING_PRIORITY_REQUEST (0x10)
        CStreaming::RequestModel(kProxyPedModelId, 0x12);
        CStreaming::LoadAllRequestedModels(true);
        proxyModelLoaded_ = (CStreaming::ms_aInfoForModel[kProxyPedModelId].m_nLoadState == 1);
    }

    CBaseModelInfo* modelInfo = CModelInfo::GetModelInfo(kProxyPedModelId);
    if (!proxyModelLoaded_ || !modelInfo || !modelInfo->m_pRwObject) {
        return nullptr;
    }

    CCivilianPed* ped = new CCivilianPed(PED_TYPE_MISSION1, kProxyPedModelId);
    if (!ped) {
        return nullptr;
    }

    if (!ped->m_pIntelligence || !ped->m_pRwClump) {
        delete ped;
        return nullptr;
    }

    ped->m_nCreatedBy = 2; // MISSION_PED: prevent ambient population cleanup

    // Mute and disable CAEPedSpeechAudioEntity (embedded at CPed + 0x298 in GTA_SA.EXE v1.0 US)
    uint8_t* speechEntity = reinterpret_cast<uint8_t*>(ped) + 0x298;
    *reinterpret_cast<bool*>(speechEntity + 0x91) = true;     // m_bDisabled
    *reinterpret_cast<bool*>(speechEntity + 0x93) = true;     // m_bIsMuted
    *reinterpret_cast<int16_t*>(speechEntity + 0x94) = -1;    // m_nVoiceType
    *reinterpret_cast<int16_t*>(speechEntity + 0x96) = -1;    // m_nVoiceId

    // Keep bIsVisible disabled so CRenderer and shader/night shadow passes never treat the proxy CPed as a shadow caster;
    // bullet raycasts, explosions, and vehicle roadkill rely on bUsesCollision, not bIsVisible
    SetEntityVisible(ped, false);
    SetEntityUsesCollision(ped, true);
    StabilizeProxyPedPhysics(ped, a.anim.isAirborne);
    HideProxyPedHumanMesh(ped);

    ped->SetPosn(CVector(a.anim.position.x, a.anim.position.y, a.anim.position.z + kProxyPedPelvisOffsetZ));
    ped->SetHeading(a.anim.yaw);

    // Keep native physics solver mass within [2.5f, 160.0f] to prevent angular impulse clamping / bIsStuck,
    // while retaining exact biological mass in a.cachedBodyMass for damage & knockback
    float solverMass = ClampFloat(a.cachedBodyMass, 2.5f, 160.0f);
    ped->m_fMass = solverMass;
    ped->m_fTurnMass = solverMass * 1.4f;

    // Initialize bone hierarchy so bullet CColSpheres match exact animal height/position
    ped->UpdateRpHAnim();
    reinterpret_cast<uint8_t*>(ped)[0x332] = 0;

    float maxHp = desc.isAvian
        ? ClampFloat(14.0f + a.cachedBodyMass * 2.5f, 15.0f, 35.0f)
        : ClampFloat(18.0f + std::sqrt(a.cachedBodyMass) * 11.5f, 20.0f, 220.0f);
    ped->m_fHealth = maxHp;
    ped->m_fMaxHealth = maxHp;
    a.lastProxyHealth = maxHp;

    CWorld::Add(ped);
    return ped;
}

void AnimalManager::DestroyProxyPed(AnimalEntity& a) {
    if (!a.proxyPed) return;
    if (IsProxyPedValid(a.proxyPed)) {
        CWorld::Remove(a.proxyPed);
        delete a.proxyPed;
    }
    a.proxyPed = nullptr;
}

void AnimalManager::SpawnBloodSplatter(const Vec3& pos, const Vec3& dir, int count) {
    CVector cPos(pos.x, pos.y, pos.z);
    CVector cDir(dir.x, dir.y, dir.z);
    g_fx.AddBlood(cPos, cDir, count, 1.0f);
}

void AnimalManager::SubmitProportionalShadow(const AnimalEntity& a, const Vec3& playerPos, void* shadowTexPtr) {
    RwTexture* shadowTex = static_cast<RwTexture*>(shadowTexPtr);
    if (!shadowTex) return;

    float distSq = (a.anim.position - playerPos).Length2DSq();
    if (distSq > 65.0f * 65.0f) return;

    float groundZ = a.anim.position.z;
    float intensityScale = 1.0f;
    float radiusScale = 1.0f;

    if (a.anim.isAirborne) {
        if (a.cachedOverWaterNow) return;
        if (a.cachedGroundValid) {
            groundZ = a.cachedGroundZ;
        }
        else {
            GroundSample gs = BiomeDetector::SampleGround(a.anim.position.x, a.anim.position.y, a.anim.position.z + 0.5f, 0.0f);
            if (!gs.valid || gs.underwater) return;
            groundZ = gs.point.z;
        }
        float height = a.anim.position.z - groundZ;
        if (height < 0.0f || height > 7.5f) return;
        float hRatio = 1.0f - (height / 7.5f);
        intensityScale = hRatio * hRatio * 0.8f;
        radiusScale = 1.0f + (1.0f - hRatio) * 0.45f;
    }
    else if (a.isDead) {
        groundZ = a.corpseGroundPos.z;
        intensityScale = 0.85f;
    }

    if (a.fadeAlpha <= 0.02f) return;

    constexpr float kInvMaxShadowDistSq = 1.0f / (65.0f * 65.0f);
    float distFade = ClampFloat(1.0f - (distSq * kInvMaxShadowDistSq), 0.0f, 1.0f);
    short intensity = static_cast<short>(96.0f * intensityScale * distFade * a.fadeAlpha);
    if (intensity <= 4) return;

    float fx = a.anim.forwardDir.x;
    float fy = a.anim.forwardDir.y;
    float len2D = std::sqrt(fx * fx + fy * fy);
    if (len2D > 1e-4f) {
        float invLen = 1.0f / len2D;
        fx *= invLen;
        fy *= invLen;
    } else {
        fx = 0.0f;
        fy = 1.0f;
    }
    float sx = -fy;
    float sy = fx;

    float halfLen = a.cachedShadowHalfLen * radiusScale;
    float halfWid = (a.isDead ? a.cachedDeadShadowHalfWid : a.cachedShadowHalfWid) * radiusScale;

    CVector shadowPos(a.anim.position.x, a.anim.position.y, groundZ + 0.05f);
    plugin::Call<
        0x707390,
        unsigned char, RwTexture*, CVector*,
        float, float, float, float,
        short, unsigned char, unsigned char, unsigned char,
        float, bool, float, void*, bool
    >(
        2, // SHADOWTYPE_DARK (subtractive dark shadow)
        shadowTex,
        &shadowPos,
        fx * halfLen,
        fy * halfLen,
        sx * halfWid,
        sy * halfWid,
        intensity,
        0, 0, 0,
        2.2f,
        false,
        1.0f,
        nullptr,
        true
    );
}

void AnimalManager::SyncProxyPedAndDamage(
    AnimalEntity& a,
    const SpeciesDescriptor& desc,
    float dt,
    bool allowTransformSync,
    const ModConfig& cfg) {

    if (!cfg.IsNativeWorldWriteAllowed()) {
        if (a.proxyPed) {
            DestroyProxyPed(a);
        }
        return;
    }

    if (!a.proxyPed) {
        if (!a.isDead) {
            a.proxyPed = CreateProxyPedForAnimal(a, desc, cfg);
        }
        return;
    }

    if (!IsProxyPedValid(a.proxyPed)) {
        a.proxyPed = nullptr;
        return;
    }

    CPed* ped = a.proxyPed;

    if (a.landingGraceTimer > 0.0f) {
        a.landingGraceTimer = std::max(0.0f, a.landingGraceTimer - dt);
    }

    if (a.isDead) {
        if (a.proxyPed) {
            CWorld::Remove(a.proxyPed);
            delete a.proxyPed;
            a.proxyPed = nullptr;
        }
        return;
    }

    const bool isWallClimbing = (a.aiState == AnimalAIState::WallClimb);
    const bool fallProtected = a.anim.isAirborne || isWallClimbing || (a.landingGraceTimer > 0.0f) || a.fadingOut;
    StabilizeProxyPedPhysics(ped, fallProtected);

    // Keep proxy hidden from shader/realtime shadow passes if an external mod toggles entity or atomic flags
    if (IsEntityVisible(ped)) {
        SetEntityVisible(ped, false);
    }
    if (allowTransformSync) {
        HideProxyPedHumanMesh(ped);
    }

    // Block native GTA SA fall damage (WEAPON_FALL) so birds landing from sea never die on touchdown
    if (!a.isDead && ped->m_nLastWeaponDamage == kWeaponTypeFall) {
        ped->m_fHealth = a.lastProxyHealth;
        ped->m_nLastWeaponDamage = static_cast<eWeaponType>(0);
        if (ped->m_ePedState == PEDSTATE_DIE || ped->m_ePedState == PEDSTATE_DEAD) {
            ped->m_ePedState = PEDSTATE_IDLE;
        }
    }

    // Read collision impulse BEFORE clearing move speed so mid-air vehicle strikes register cleanly
    float knockSpeedSq = ped->m_vecMoveSpeed.x * ped->m_vecMoveSpeed.x
        + ped->m_vecMoveSpeed.y * ped->m_vecMoveSpeed.y;

    bool directAirVehicleHit = false;
    Vec3 externalImpactVel{ 0.0f, 0.0f, 0.0f };
    bool hasExternalImpactVel = false;
    if (!a.isDead && a.anim.isAirborne && !a.fadingOut) {
        for (size_t i = 0; i < vehStimuli_.Size(); ++i) {
            const VehicleStimulus& veh = vehStimuli_[i];
            if (veh.speedMps <= 2.5f) continue;

            Vec3 delta = a.anim.position - veh.pos;
            if (veh.isHelicopter || veh.isPlane) {
                // Wider lateral envelope for rotors/wings, tighter vertical margin around fuselage
                const float maxLatSq = veh.isPlane ? (3.8f * 3.8f) : (3.5f * 3.5f);
                const float minDz = veh.isPlane ? -0.90f : -0.75f;
                const float maxDz = veh.isPlane ? 1.25f : 1.35f;
                if (delta.z >= minDz && delta.z <= maxDz && delta.Length2DSq() < maxLatSq) {
                    directAirVehicleHit = true;
                    externalImpactVel = veh.forward * veh.speedMps;
                    hasExternalImpactVel = true;
                    break;
                }
            }
            else {
                // Tight oriented ground-vehicle body bounds (replaces the oversized 2.4m sphere)
                if (delta.z >= -0.55f && delta.z <= 0.88f) {
                    float fx = veh.forward.x;
                    float fy = veh.forward.y;
                    float fLenSq = fx * fx + fy * fy;
                    if (fLenSq > 1e-4f) {
                        float invLen = 1.0f / std::sqrt(fLenSq);
                        fx *= invLen;
                        fy *= invLen;
                    }
                    else {
                        fx = 0.0f;
                        fy = 1.0f;
                    }
                    float along = delta.x * fx + delta.y * fy;
                    float lat = -delta.x * fy + delta.y * fx;
                    if (std::abs(along) <= 2.05f && std::abs(lat) <= 0.95f) {
                        directAirVehicleHit = true;
                        externalImpactVel = veh.forward * veh.speedMps;
                        hasExternalImpactVel = true;
                        break;
                    }
                }
            }
        }
    }

    // Expanded explosion blast & shockwave detection (22.0m radius: lethal core <= 14.5m, shockwave <= 22.0m)
    bool directExplosionKill = false;
    float shockwaveDmg = 0.0f;
    if (!a.isDead && !a.fadingOut && ped->m_fHealth > 0.0f) {
        for (size_t i = 0; i < expStimuli_.Size(); ++i) {
            Vec3 blastDelta = a.anim.position - expStimuli_[i].pos;
            float distSq = blastDelta.LengthSq();
            if (distSq <= 14.5f * 14.5f) {
                directExplosionKill = true;
                Vec3 blastDir = (distSq > 1e-4f) ? (blastDelta * (1.0f / std::sqrt(distSq))) : Vec3{ 0.0f, 0.0f, 1.0f };
                externalImpactVel = blastDir * 16.0f;
                hasExternalImpactVel = true;
                break;
            }
            else if (distSq <= 22.0f * 22.0f) {
                float dist = std::sqrt(distSq);
                float falloff = 1.0f - ClampFloat((dist - 14.5f) / 7.5f, 0.0f, 1.0f);
                shockwaveDmg = std::max(shockwaveDmg, falloff * 135.0f);
            }
        }

        if (directAirVehicleHit || directExplosionKill) {
            ped->m_fHealth = 0.0f;
        }
        else {
            float totalCollisionDmg = shockwaveDmg;
            // Ignore proxy CPed knock impulses while wall-climbing or airborne (air strikes use the tight vehicle box above)
            if (!isWallClimbing && !a.anim.isAirborne && knockSpeedSq > 0.020f) {
                float massScale = ClampFloat(35.0f / std::max(a.cachedBodyMass, 1.0f), 0.40f, 1.85f);
                totalCollisionDmg = std::max(totalCollisionDmg, std::sqrt(knockSpeedSq) * 260.0f * massScale);
            }
            if (totalCollisionDmg > 0.0f) {
                ped->m_fHealth = std::max(0.0f, ped->m_fHealth - totalCollisionDmg);
            }
        }
    }

    if (fallProtected) {
        ped->m_vecMoveSpeed.x = 0.0f;
        ped->m_vecMoveSpeed.y = 0.0f;
    }

    float curHp = ped->m_fHealth;
    bool engineDied = (curHp <= 0.0f) || (ped->m_ePedState == PEDSTATE_DIE) || (ped->m_ePedState == PEDSTATE_DEAD);

    if (curHp < a.lastProxyHealth - 0.1f) {
        animalDamagedThisFrame_ = true;
        allowTransformSync = true;

        Vec3 woundPos = a.anim.position + a.anim.surfaceNormal * (a.cachedProbeOriginZ * 1.05f);
        Vec3 splashDir{ (NextRand01() - 0.5f) * 1.4f, (NextRand01() - 0.5f) * 1.4f, 1.2f };
        SpawnBloodSplatter(woundPos, splashDir, engineDied ? 18 : 9);

        if (!engineDied) {
            a.anim.hitFlinchBlend = 1.0f;
            Vec3 threatPos = a.anim.position - a.anim.forwardDir * 4.0f;
            if (ped->m_pDamageEntity) {
                CVector dmgSrc = ped->m_pDamageEntity->GetPosition();
                threatPos = { dmgSrc.x, dmgSrc.y, dmgSrc.z };
            }

            if (desc.isAvian) {
                if (a.flockId != 0) {
                    TriggerFlockTakeoff(a.flockId, threatPos);
                } else {
                    a.aiState = AnimalAIState::BirdFlight;
                    a.threatSourcePos = threatPos;
                    a.takeoffDelay = 0.0f;
                    a.flightTimer = 0.0f;
                }
            } else {
                a.aiState = AnimalAIState::Flee;
                a.threatSourcePos = threatPos;
                a.stateTimer = 2.6f;
                a.alertTimer = 0.0f;
                a.obstacleAvoidTimer = 0.0f;
                Vec3 away = a.anim.position - threatPos;
                away.z = 0.0f;
                if (away.LengthSq() > 0.01f) {
                    Vec3 bestFlee = ComputeContextFleeDirection(a, away.Normalized());
                    a.desiredForward = ProjectOntoPlane(bestFlee, a.anim.surfaceNormal);
                }
            }
        }
    }
    a.lastProxyHealth = curHp;

    const float corpseSideLift = a.cachedCorpseSideLift;

    if (engineDied && !a.isDead) {
        const bool diedInMidAir = a.anim.isAirborne;
        const Vec3 deathAirPos = a.anim.position;

        animalDamagedThisFrame_ = true;
        allowTransformSync = true;
        a.isDead = true;
        a.aiState = AnimalAIState::Idle;
        a.corpseTimer = cfg.corpsePersistSeconds;
        a.anim.isAirborne = false;

        GroundSample gs = BiomeDetector::SampleGround(a.anim.position.x, a.anim.position.y, a.anim.position.z + 1.2f, 0.0f);
        a.corpseGroundPos = gs.valid ? gs.point : a.anim.position;
        a.corpseGroundNormal = gs.valid ? gs.normal : a.anim.surfaceNormal;

        Vec3 pushDir{ 0.0f, 0.0f, 0.0f };
        bool hasPush = false;
        if (ped->m_pDamageEntity) {
            CVector atkPos = ped->m_pDamageEntity->GetPosition();
            Vec3 away{ a.anim.position.x - atkPos.x, a.anim.position.y - atkPos.y, 0.0f };
            if (away.LengthSq() > 0.0025f) {
                pushDir = away.Normalized();
                hasPush = true;
            }
        }
        else if (knockSpeedSq > 0.002f) {
            Vec3 imp{ ped->m_vecMoveSpeed.x, ped->m_vecMoveSpeed.y, 0.0f };
            if (imp.LengthSq() > 1e-6f) {
                pushDir = imp.Normalized();
                hasPush = true;
            }
        }

        if (!hasPush && hasExternalImpactVel && externalImpactVel.Length2DSq() > 0.04f) {
            Vec3 extDir{ externalImpactVel.x, externalImpactVel.y, 0.0f };
            pushDir = extDir.Normalized();
            hasPush = true;
        }

        if (hasPush) {
            // Mass-scaled knockback impulse: light animals launch farther, heavy wildlife thuds realistically
            float massFactor = ClampFloat(std::pow(18.0f / std::max(a.cachedBodyMass, 0.25f), 0.32f), 0.38f, 2.15f);
            float knockSpeed = 1.85f * massFactor;
            float hopSpeed = 1.05f * massFactor;
            if (hasExternalImpactVel) {
                float impactBoost = ClampFloat(externalImpactVel.Length2D() * 0.22f * massFactor, 0.0f, 6.5f);
                knockSpeed += impactBoost;
                hopSpeed = std::max(hopSpeed, std::min(3.2f, impactBoost * 0.45f));
            }
            a.corpseKnockVel = { pushDir.x * knockSpeed, pushDir.y * knockSpeed, hopSpeed };
            a.corpseKnockActive = true;

            float crossZ = a.anim.forwardDir.x * pushDir.y - a.anim.forwardDir.y * pushDir.x;
            a.anim.deathRollSign = (crossZ >= 0.0f) ? 1.0f : -1.0f;
        }
        else {
            a.corpseKnockVel = { 0.0f, 0.0f, 0.0f };
            a.corpseKnockActive = false;
            a.anim.deathRollSign = (NextRand01() >= 0.5f) ? 1.0f : -1.0f;
        }

        if (diedInMidAir && (!gs.valid || deathAirPos.z > a.corpseGroundPos.z + 0.15f)) {
            a.corpseGroundPos = deathAirPos;
            if (directAirVehicleHit && hasExternalImpactVel) {
                a.corpseKnockVel.x += externalImpactVel.x * 0.35f;
                a.corpseKnockVel.y += externalImpactVel.y * 0.35f;
                a.corpseKnockVel.z = std::max(a.corpseKnockVel.z, 2.2f);
            }
            a.corpseKnockActive = true;
        }

        a.anim.surfaceNormal = a.corpseGroundNormal;
        a.anim.position = a.corpseGroundPos + a.corpseGroundNormal * corpseSideLift;

        // Immediately remove & destroy proxy CPed on death so CWorld/CPedIntelligence
        // and proximity hooks never tick a dead proxy ped
        CWorld::Remove(ped);
        delete ped;
        a.proxyPed = nullptr;
        deadCorpseCount_++;
        return;
    }

    auto moveProxySmooth = [&](float x, float y, float proxyZ) {
        ped->m_vecMoveSpeed.z = 0.0f;
        if (fallProtected) {
            ped->m_vecMoveSpeed.x = 0.0f;
            ped->m_vecMoveSpeed.y = 0.0f;
        }
        if (ped->m_matrix) {
            ped->m_matrix->pos.x = x;
            ped->m_matrix->pos.y = y;
            ped->m_matrix->pos.z = proxyZ;
            ped->UpdateRwMatrix();
            ped->UpdateRwFrame();
        }
        else {
            ped->SetPosn(CVector(x, y, proxyZ));
        }
        };

    if (!isWallClimbing && !a.anim.isAirborne && knockSpeedSq > 0.015f) {
        CVector pPos = ped->GetPosition();
        GroundSample gs = BiomeDetector::SampleGround(pPos.x, pPos.y, pPos.z + 0.5f, 0.0f);
        if (gs.valid && !gs.underwater) {
            a.anim.position = gs.point;
            a.anim.surfaceNormal = gs.normal;
        }
        ped->SetHeading(a.anim.yaw);
    }
    else if (allowTransformSync) {
        // Center proxy CPed pelvis directly on the gecko's body height while offsetting outward along the wall normal
        const float proxyX = isWallClimbing
            ? (a.anim.position.x + a.anim.surfaceNormal.x * 0.36f)
            : a.anim.position.x;
        const float proxyY = isWallClimbing
            ? (a.anim.position.y + a.anim.surfaceNormal.y * 0.36f)
            : a.anim.position.y;
        const float proxyZ = isWallClimbing
            ? a.anim.position.z
            : (a.anim.position.z + kProxyPedPelvisOffsetZ);
        moveProxySmooth(proxyX, proxyY, proxyZ);
        ped->SetHeading(a.anim.yaw);
    }
}

int AnimalManager::SpawnBirdFlockAt(
    SpeciesId birdSpecies,
    const Vec3& centerPos,
    int count,
    const ModConfig& cfg,
    bool startAirborne,
    const Vec3& inlandHint,
    BiomeType spawnBiome) {

    const SpeciesDescriptor& desc = ProceduralMeshBuilder::GetDescriptor(birdSpecies);
    const BiomeType resolvedBiome = (spawnBiome != BiomeType::Count) ? spawnBiome : desc.nativeBiome;
    const int maxAllowed = cfg.GetEffectiveMaxAnimals(resolvedBiome);
    if (maxAllowed <= 0) {
        return 0;
    }

    uint32_t flockId = nextFlockId_++;
    int spawned = 0;

    float baseAirYaw = NextRand01() * kTwoPi;
    Vec3 toInland = inlandHint - centerPos;
    toInland.z = 0.0f;
    const bool hasValidInlandHint = startAirborne && (toInland.Length2DSq() > 0.25f);
    if (hasValidInlandHint) {
        Vec3 dir = toInland.Normalized();
        baseAirYaw = std::atan2(-dir.x, dir.y);
    }
    const Vec3* takeoffHintPtr = hasValidInlandHint ? &inlandHint : nullptr;

    for (int i = 0; i < count; ++i) {
        if (static_cast<int>(activeCount_) >= maxAllowed) break;
        float angle = (static_cast<float>(i) / static_cast<float>(count)) * kTwoPi + NextRand01() * 0.5f;
        float r = 0.85f + NextRand01() * 2.2f;
        Vec3 offsetPos{
            centerPos.x + std::cos(angle) * r,
            centerPos.y + std::sin(angle) * r,
            centerPos.z + (startAirborne ? ((NextRand01() - 0.5f) * 1.4f) : 0.0f)
        };

        if (!startAirborne) {
            GroundSample memberGs = BiomeDetector::SampleGround(offsetPos.x, offsetPos.y, centerPos.z + 1.5f, 0.0f);
            if (!memberGs.valid || memberGs.underwater || BiomeDetector::IsPointInWater(memberGs.point.x, memberGs.point.y, memberGs.point.z, nullptr)) {
                continue;
            }
            offsetPos = memberGs.point;
        }

        float yaw = startAirborne
            ? (baseAirYaw + (NextRand01() - 0.5f) * 0.65f)
            : (NextRand01() * kTwoPi);
        uint32_t seed = NextRand();
        float scale = 0.90f + NextRand01() * 0.20f;
        if (SpawnAnimalAt(birdSpecies, offsetPos, yaw, seed, scale, cfg, flockId, startAirborne, resolvedBiome, takeoffHintPtr)) {
            spawned++;
        }
    }
    return spawned;
}

bool AnimalManager::SpawnAnimalAt(
    SpeciesId species,
    const Vec3& pos,
    float yaw,
    uint32_t coatSeed,
    float scale,
    const ModConfig& cfg,
    uint32_t flockId,
    bool startAirborne,
    BiomeType spawnBiome,
    const Vec3* customTakeoffOrigin) {

    const SpeciesDescriptor& desc = ProceduralMeshBuilder::GetDescriptor(species);
    const BiomeType resolvedBiome = (spawnBiome != BiomeType::Count) ? spawnBiome : desc.nativeBiome;
    const int maxAllowed = cfg.GetEffectiveMaxAnimals(resolvedBiome);
    if (maxAllowed <= 0 || static_cast<int>(activeCount_) >= maxAllowed) {
        return false;
    }

    const bool spawnInAir = desc.isAvian && startAirborne;

    Vec3 spawnPos = pos;
    Vec3 normal{ 0.0f, 0.0f, 1.0f };

    if (!spawnInAir) {
        GroundSample gs = BiomeDetector::SampleGround(pos.x, pos.y, pos.z + 1.5f, 0.0f);
        if (gs.valid && gs.underwater) {
            return false;
        }
        spawnPos = gs.valid ? gs.point : pos;
        normal = gs.valid ? gs.normal : Vec3{ 0.0f, 0.0f, 1.0f };

        if (BiomeDetector::IsPointInWater(spawnPos.x, spawnPos.y, spawnPos.z, nullptr)) {
            return false;
        }
    }

    // Prevent spawning directly on top of an existing active animal
    const float newSepRadius = ClampFloat(std::max(desc.bodyLength * 0.85f, desc.chestRadiusX * 3.2f) * scale, 0.45f, 1.85f);
    for (const auto& existing : pool_) {
        if (!existing.active || existing.isDead || existing.fadingOut) continue;
        float minSpacing = (newSepRadius + existing.cachedSeparationRadius) * 0.65f;
        if (std::abs(existing.anim.position.z - spawnPos.z) <= 1.2f &&
            (existing.anim.position - spawnPos).Length2DSq() < minSpacing * minSpacing) {
            return false;
        }
    }

    AnimalEntity* slot = nullptr;
    for (auto& e : pool_) {
        if (!e.active) {
            uint32_t nextGen = e.generation + 1;
            e = AnimalEntity{};
            e.generation = nextGen;
            slot = &e;
            if (deadSlotCount_ > 0) deadSlotCount_--;
            break;
        }
    }

    if (!slot) {
        const size_t poolCap = static_cast<size_t>(std::max(maxAllowed, cfg.GetMaxConfiguredAnimalCap()));
        if (pool_.size() >= poolCap) return false;
        pool_.emplace_back();
        slot = &pool_.back();
    }

    Vec3 fwd{ -std::sin(yaw), std::cos(yaw), 0.0f };

    slot->active = true;
    slot->isDead = false;
    slot->flockId = flockId;
    slot->species = species;
    slot->biome = desc.nativeBiome;
    slot->coatSeed = coatSeed;
    slot->aiState = spawnInAir ? AnimalAIState::BirdFlight : (desc.isAvian ? AnimalAIState::BirdForage : AnimalAIState::Wander);
    slot->idleSub = IdleSubBehavior::LookAround;
    slot->lod = LogicLOD::Near;

    slot->anim.position = spawnPos;
    slot->anim.surfaceNormal = normal;
    slot->anim.forwardDir = ProjectOntoPlane(fwd, normal);
    slot->anim.yaw = yaw;
    slot->anim.scale = scale;
    slot->anim.isAirborne = spawnInAir;
    slot->anim.speed = spawnInAir ? desc.moveSpeedRun : (desc.isAvian ? 0.0f : desc.moveSpeedWalk);
    slot->desiredForward = slot->anim.forwardDir;
    slot->stuckCheckPos = spawnPos;
    slot->lastSafeGroundPos = spawnPos;
    slot->takeoffOriginPos = (customTakeoffOrigin != nullptr) ? *customTakeoffOrigin : spawnPos;
    slot->stuckTimer = 0.0f;
    slot->submergedTimer = 0.0f;
    slot->flightTimer = 0.0f;
    slot->takeoffDelay = 0.0f;
    slot->stateTimer = 2.0f + NextRand01() * 4.0f;
    slot->idleSubTimer = 1.5f + NextRand01() * 2.5f;

    // Stagger delta-time accumulators across animals so raycasts never burst on the same frame
    slot->stimulusAccumDt = NextRand01() * 0.05f;
    slot->obstacleAccumDt = NextRand01() * 0.05f;
    slot->groundAccumDt = NextRand01() * 0.03f;
    slot->ikAccumDt = NextRand01() * 0.05f;
    slot->proxySyncAccumDt = NextRand01() * 0.03f;

    // One-time precomputed scale-dependent dimensions, realistic mass & strict visual hitbox metrics
    slot->cachedBodyMass = ComputeRealisticAnimalMass(desc, scale);
    slot->cachedSeparationRadius = newSepRadius;
    slot->cachedCorpseSideLift = (desc.isAvian ? desc.chestRadiusX * 0.65f : desc.chestRadiusX * 0.96f) * scale + 0.03f;
    slot->cachedShadowHalfLen = (desc.bodyLength * 0.58f + 0.12f) * scale;
    slot->cachedShadowHalfWid = (desc.chestRadiusX * 1.55f + 0.08f) * scale;
    float deadSpread = desc.shoulderHeight * 0.62f * scale + 0.08f;
    slot->cachedDeadShadowHalfWid = (deadSpread > slot->cachedShadowHalfWid) ? deadSpread : slot->cachedShadowHalfWid;
    slot->cachedProbeOriginZ = ClampFloat(desc.shoulderHeight * scale * 0.72f, 0.16f, 0.55f);
    slot->cachedProbeDist = ClampFloat(desc.bodyLength * scale * 1.15f + 0.45f, 0.65f, 1.35f);
    // Ceiling-aware step probe height: starts just above the animal's back so tunnels & underpasses are enterable
    slot->cachedStepProbeTopZ = ClampFloat(desc.shoulderHeight * scale * 1.25f + 0.25f, 0.48f, 1.45f);
    slot->cachedIkHalfLen = desc.bodyLength * 0.40f * scale;
    slot->cachedIkLat = desc.chestRadiusX * 0.85f * scale;
    slot->cachedMaxStepUp = 0.36f * scale;
    slot->cachedMaxDropDown = 1.15f * scale;
    float standoffDist = desc.isAvian ? 28.0f : (desc.bodyLength > 0.95f ? 24.0f : 18.0f);
    slot->cachedStandoffDistSq = standoffDist * standoffDist;

    slot->proxyPed = CreateProxyPedForAnimal(*slot, desc, cfg);

    slot->fadeAlpha = 0.0f;
    slot->fadingOut = false;
    slot->landingGraceTimer = spawnInAir ? 0.50f : 0.15f;
    slot->flightProbeAccumDt = NextRand01() * 0.08f;

    activeCount_++;
    return true;
}

void AnimalManager::PushAcousticEvent(const Vec3& pos, float radius, bool isHighPriority, float ttl) {
    const float radiusSq = radius * radius;
    for (size_t i = 0; i < acousticStimuli_.Size(); ++i) {
        AcousticStimulus& ev = acousticStimuli_[i];
        if ((ev.pos - pos).LengthSq() < 4.5f * 4.5f && ev.isHighPriority == isHighPriority) {
            ev.pos = pos;
            if (radiusSq > ev.radiusSq) ev.radiusSq = radiusSq;
            if (ttl > ev.ttl) ev.ttl = ttl;
            return;
        }
    }
    acousticStimuli_.Push({ pos, radiusSq, ttl, isHighPriority });
}

void AnimalManager::BuildWorldStimuli(float dt, const Vec3& playerPos, const Vec3& playerVel, float playerSpeed2D) {
    pedStimuli_.Clear();
    vehStimuli_.Clear();
    expStimuli_.Clear();
    playerIsAiming_ = false;

    // Advance TTL on persisted acoustic events so 1-frame gunshots/explosions/horns are never missed by LOD throttling
    for (size_t i = 0; i < acousticStimuli_.Size(); ) {
        acousticStimuli_[i].ttl -= dt;
        if (acousticStimuli_[i].ttl <= 0.0f) {
            acousticStimuli_.RemoveAtSwap(i);
        } else {
            ++i;
        }
    }

    // Skip world pool scans completely when no animals are active
    if (activeCount_ == 0) {
        return;
    }

    CPlayerPed* player = FindPlayerPed();
    auto pushPedStimulus = [&](CPed* ped, bool isPlayerPed) {
        if (!ped) return;
        CVector p = ped->GetPosition();
        Vec3 pos{ p.x, p.y, p.z };
        if (!isPlayerPed && (pos - playerPos).LengthSq() > 145.0f * 145.0f) return;

        Vec3 vel = isPlayerPed
            ? playerVel
            : Vec3{ ped->m_vecMoveSpeed.x * 50.0f, ped->m_vecMoveSpeed.y * 50.0f, ped->m_vecMoveSpeed.z * 50.0f };
        float speedMps = isPlayerPed ? playerSpeed2D : std::sqrt(vel.x * vel.x + vel.y * vel.y);

        const uint8_t* pedBytes = reinterpret_cast<const uint8_t*>(ped);
        const uint8_t pedFlags0 = pedBytes[0x46C];
        const uint8_t pedFlags1 = pedBytes[0x46D];
        const uint8_t pedFlags2 = pedBytes[0x46E];
        const uint8_t pedFlags3 = pedBytes[0x46F];
        const uint8_t runState = pedBytes[0x534];

        bool weaponFiring = false;
        bool holdingFirearm = false;
        uint32_t weaponId = 0;
        const uint8_t weaponSlot = pedBytes[0x718];
        if (weaponSlot < 13) {
            const uint8_t* weaponPtr = pedBytes + 0x5A0 + static_cast<size_t>(weaponSlot) * 0x1C;
            weaponId = *reinterpret_cast<const uint32_t*>(weaponPtr + 0x00);
            const uint32_t weaponState = *reinterpret_cast<const uint32_t*>(weaponPtr + 0x04);
            const uint32_t totalAmmo = *reinterpret_cast<const uint32_t*>(weaponPtr + 0x0C);
            weaponFiring = (weaponState == 1u);
            holdingFirearm = (weaponId >= 22u && weaponId <= 38u);

            if (isPlayerPed) {
                if (holdingFirearm && weaponId == lastPlayerWeaponId_ && totalAmmo < lastPlayerTotalAmmo_) {
                    weaponFiring = true;
                }
                lastPlayerWeaponId_ = weaponId;
                lastPlayerTotalAmmo_ = totalAmmo;
            }
        }

        const bool isFiring = ((pedFlags3 & 0x04u) != 0)
            || weaponFiring
            || (ped->m_ePedState == PEDSTATE_ATTACK && holdingFirearm);
        const bool isSilenced = (weaponId == 23u);

        if (isFiring && holdingFirearm) {
            // Expanded gunshot acoustic detection: 145m unsuppressed, 32m silenced 9mm (ID 23)
            float gunshotRadius = isSilenced ? 32.0f : 145.0f;
            PushAcousticEvent(pos, gunshotRadius, true, 0.85f);
        }

        bool isAiming = (ped->m_pTargetedObject != nullptr);
        if (isPlayerPed && holdingFirearm && player && player->m_pPlayerData) {
            const uint32_t playerFlags = *reinterpret_cast<const uint32_t*>(
                reinterpret_cast<const uint8_t*>(player->m_pPlayerData) + 0x34);
            if ((playerFlags & (0x04u | 0x08u)) != 0) {
                isAiming = true;
            }
        }
        if (isPlayerPed && isAiming) {
            playerIsAiming_ = true;
        }

        const bool isCrouching = ((pedFlags2 & 0x01u) != 0);
        const bool isAirborne = ((pedFlags0 & 0x01u) == 0) || ((pedFlags1 & 0x02u) != 0);
        const bool isRunning = !isCrouching && (speedMps > 1.75f || runState >= 4 || isAirborne);

        const float heading = ped->GetHeading();
        PedStimulus stim{};
        stim.pos = pos;
        stim.forward = { -std::sin(heading), std::cos(heading), 0.0f };
        stim.vel = vel;
        stim.speedMps = speedMps;
        stim.isFiring = isFiring;
        stim.isSilenced = isSilenced;
        stim.isAiming = isAiming;
        stim.isRunning = isRunning;
        stim.isCrouching = isCrouching;
        stim.isAirborne = isAirborne;
        stim.isPlayer = isPlayerPed;
        stim.isInWater = ((pos - playerPos).Length2DSq() < 35.0f * 35.0f)
            ? BiomeDetector::IsPointInWater(pos.x, pos.y, pos.z - 0.85f, nullptr)
            : false;
        pedStimuli_.Push(stim);
    };

    if (player) {
        pushPedStimulus(player, true);
    }

    if (CPools::ms_pPedPool) {
        int size = CPools::ms_pPedPool->m_nSize;
        for (int i = 0; i < size; ++i) {
            CPed* ped = CPools::ms_pPedPool->GetAt(i);
            if (!ped || ped == player || !IsEntityVisible(ped) || ped->m_nCreatedBy == 2) continue;
            pushPedStimulus(ped, false);
        }
    }

    if (CPools::ms_pVehiclePool) {
        int size = CPools::ms_pVehiclePool->m_nSize;
        for (int i = 0; i < size; ++i) {
            CVehicle* veh = CPools::ms_pVehiclePool->GetAt(i);
            if (!veh) continue;

            CVector p = veh->GetPosition();
            Vec3 pos{ p.x, p.y, p.z };
            bool isHeli = (veh->m_nVehicleSubClass == VEHICLE_HELI);
            bool isPlane = (veh->m_nVehicleSubClass == VEHICLE_PLANE);
            float maxScanDistSq = (isHeli || isPlane) ? (125.0f * 125.0f) : (85.0f * 85.0f);
            if ((pos - playerPos).Length2DSq() > maxScanDistSq) continue;

            Vec3 vel{ veh->m_vecMoveSpeed.x * 50.0f, veh->m_vecMoveSpeed.y * 50.0f, veh->m_vecMoveSpeed.z * 50.0f };
            float speedSq = vel.LengthSq();
            float speedMps = 0.0f;
            Vec3 fwd{ 0.0f, 1.0f, 0.0f };
            if (speedSq > 0.16f) {
                float invSpeed = 1.0f / std::sqrt(speedSq);
                speedMps = speedSq * invSpeed;
                fwd = vel * invSpeed;
            }
            else if (veh->m_matrix) {
                fwd = Vec3{ veh->m_matrix->up.x, veh->m_matrix->up.y, veh->m_matrix->up.z };
            }

            const uint8_t* vehBytes = reinterpret_cast<const uint8_t*>(veh);
            // CVehicle::m_nVehicleFlags (GTA_SA.EXE v1.0 US):
            // +0x428 bit 4 (0x10) = bEngineOn, +0x42D bit 7 (0x80) = bSirenOrAlarm
            const bool engineRunning = ((vehBytes[0x428] & 0x10u) != 0)
                || (veh->m_pDriver != nullptr)
                || (speedMps > 0.8f);
            const bool isSiren = ((vehBytes[0x42D] & 0x80u) != 0)
                || (*reinterpret_cast<const uint32_t*>(vehBytes + 0x514) != 0);
            const bool isHonking = (veh->m_nHornCounter > 0);

            if (isSiren) {
                PushAcousticEvent(pos, 62.0f, true, 0.55f);
            } else if (isHonking) {
                PushAcousticEvent(pos, 28.0f, true, 0.50f);
            }

            vehStimuli_.Push({ pos, fwd, speedMps, isHeli, isPlane, engineRunning, isSiren, isHonking });
        }
    }

    const CExplosion* explosions = reinterpret_cast<const CExplosion*>(0xC88950);
    for (int i = 0; i < 16; ++i) {
        if (explosions[i].m_nActiveCounter != 0) {
            const CVector& ep = explosions[i].m_vecPosition;
            Vec3 expPos{ ep.x, ep.y, ep.z };
            expStimuli_.Push({ expPos });
            PushAcousticEvent(expPos, 185.0f, true, 1.10f);
        }
    }
}

void AnimalManager::TriggerFlockTakeoff(uint32_t flockId, const Vec3& threatPos) {
    if (flockId == 0) return;
    for (auto& member : pool_) {
        if (!member.active || member.flockId != flockId || member.isDead) continue;

        Vec3 away = (member.anim.position - threatPos);
        away.z = 0.0f;
        if (away.LengthSq() < 0.01f) {
            float randAng = NextRand01() * kTwoPi;
            away = { std::cos(randAng), std::sin(randAng), 0.0f };
        }
        Vec3 awayNorm = away.Normalized();

        if (member.aiState == AnimalAIState::BirdFlight) {
            // Re-frighten airborne birds if they were descending to land near a new gunshot/explosion/heli
            member.threatSourcePos = threatPos;
            member.flightTimer = 0.0f;
            member.anim.flightPitch = std::max(member.anim.flightPitch, 0.24f);
            member.anim.forwardDir = ProjectOntoPlane(Vec3::Lerp(member.anim.forwardDir, awayNorm, 0.55f), { 0.0f, 0.0f, 1.0f });
            member.desiredForward = awayNorm;
            continue;
        }

        member.takeoffOriginPos = member.anim.position;
        member.aiState = AnimalAIState::BirdFlight;
        member.threatSourcePos = threatPos;
        member.takeoffDelay = NextRand01() * 0.28f;
        member.flightTimer = 0.0f;
        member.anim.flightPitch = 0.22f;
        member.desiredForward = awayNorm;
    }
}

Vec3 AnimalManager::ComputeContextFleeDirection(const AnimalEntity& a, const Vec3& rawAwayDir) {
    const bool canClimbWalls = ProceduralMeshBuilder::GetDescriptor(a.species).canClimbWalls;
    const float normLenSq = a.anim.surfaceNormal.LengthSq();
    Vec3 U = (std::abs(normLenSq - 1.0f) < 1e-3f) ? a.anim.surfaceNormal : a.anim.surfaceNormal.Normalized();
    Vec3 baseAway = ProjectOntoPlane(rawAwayDir, U);
    if (baseAway.LengthSq() < 1e-4f) {
        baseAway = ProjectOntoPlane(a.anim.forwardDir, U);
    }

    Vec3 origin = a.anim.position + U * a.cachedProbeOriginZ;
    float checkDist = a.cachedProbeDist * 1.45f;
    CVector cStart(origin.x, origin.y, origin.z);

    auto evaluateCandidate = [&](const Vec3& cand, float& outClearance, bool& outLeadsWater) -> float {
        CColPoint cp;
        CEntity* hitEnt = nullptr;
        CVector cEnd(origin.x + cand.x * checkDist, origin.y + cand.y * checkDist, origin.z + cand.z * checkDist);
        bool hit = CWorld::ProcessLineOfSight(
            cStart, cEnd, cp, hitEnt,
            true, true, false, true, false,
            false, false, false
        );

        outClearance = 1.0f;
        if (hit && cp.m_vecNormal.z <= 0.72f) {
            Vec3 hitPt{ cp.m_vecPoint.x, cp.m_vecPoint.y, cp.m_vecPoint.z };
            outClearance = ClampFloat((hitPt - origin).Length() / checkDist, 0.0f, 1.0f);
        }

        Vec3 endPt = origin + cand * checkDist;
        outLeadsWater = BiomeDetector::IsPointInWater(endPt.x, endPt.y, a.anim.position.z, nullptr);

        float awayAlign = Vec3::Dot(cand, baseAway);
        float momentumAlign = Vec3::Dot(cand, a.anim.forwardDir);
        // Wall-climbing species (geckos) treat walls as climbable escape paths rather than obstacles to repel
        float effectiveClearance = canClimbWalls ? 1.0f : outClearance;
        float blockedPenalty = (!canClimbWalls && outClearance < 0.45f) ? -1.35f : 0.0f;
        float waterPenalty = outLeadsWater ? -4.5f : 0.0f;
        return effectiveClearance * 1.75f + awayAlign * 0.85f + momentumAlign * 0.30f + blockedPenalty + waterPenalty;
    };

    // Fast early-exit: if direct escape path is open and dry, skip lateral fan raycasts
    float bestClear = 1.0f;
    bool directWater = false;
    float bestScore = evaluateCandidate(baseAway, bestClear, directWater);
    if (bestClear >= 0.85f && !directWater) {
        return baseAway;
    }

    Vec3 bestDir = baseAway;
    // Precomputed cos/sin for +/-0.60 rad and +/-1.35 rad
    constexpr float kCos[4] = { 0.8253356f,  0.8253356f, 0.2190067f,  0.2190067f };
    constexpr float kSin[4] = { 0.5646425f, -0.5646425f, 0.9757234f, -0.9757234f };

    for (int i = 0; i < 4; ++i) {
        Vec3 cand = ProjectOntoPlane(RotateAroundAxisZCached(baseAway, kCos[i], kSin[i]), U);
        if (cand.LengthSq() < 1e-4f) continue;

        float clearance = 1.0f;
        bool leadsWater = false;
        float score = evaluateCandidate(cand, clearance, leadsWater);
        if (score > bestScore) {
            bestScore = score;
            bestDir = cand;
        }
    }

    return bestDir;
}

void AnimalManager::EvaluateStimuliForAnimal(AnimalEntity& a, const SpeciesDescriptor& desc) {
    if (a.isDead) return;

    const bool isAirborneBird = (a.aiState == AnimalAIState::BirdFlight);
    a.hasLookTarget = false;
    bool panicTriggered = false;
    bool highPriorityPanic = false;
    Vec3 panicThreatPos{};

    // 1. Check persisted acoustic stimuli (gunshots, explosions, sirens, horns) so no 1-frame event is missed
    for (size_t i = 0; i < acousticStimuli_.Size(); ++i) {
        const AcousticStimulus& ac = acousticStimuli_[i];
        float distSq = (a.anim.position - ac.pos).LengthSq();
        if (distSq < ac.radiusSq) {
            panicTriggered = true;
            if (ac.isHighPriority) highPriorityPanic = true;
            panicThreatPos = ac.pos;
            break;
        }
    }

    // 2. Check active helicopter rotor downwash column & aircraft proximity
    if (!panicTriggered) {
        for (size_t i = 0; i < vehStimuli_.Size(); ++i) {
            const VehicleStimulus& veh = vehStimuli_[i];
            if (veh.isHelicopter && veh.engineRunning) {
                float dz = veh.pos.z - a.anim.position.z;
                if (dz >= -2.5f && dz <= 65.0f) {
                    float groundProximity = ClampFloat(1.0f - (dz / 65.0f), 0.0f, 1.0f);
                    float washRadius = 26.0f + groundProximity * 6.0f;
                    if ((a.anim.position - veh.pos).Length2DSq() < washRadius * washRadius) {
                        panicTriggered = true;
                        highPriorityPanic = true;
                        panicThreatPos = veh.pos;
                        break;
                    }
                }
            } else if (veh.isPlane && veh.engineRunning) {
                if ((a.anim.position - veh.pos).LengthSq() < 52.0f * 52.0f) {
                    panicTriggered = true;
                    highPriorityPanic = true;
                    panicThreatPos = veh.pos;
                    break;
                }
            }
        }
    }

    // Airborne birds only react to high-priority acoustic/aircraft threats (handled below)
    if (isAirborneBird) {
        if (panicTriggered && highPriorityPanic) {
            if (a.flockId != 0) {
                TriggerFlockTakeoff(a.flockId, panicThreatPos);
            } else {
                Vec3 away = a.anim.position - panicThreatPos;
                away.z = 0.0f;
                if (away.LengthSq() < 0.01f) {
                    float randAng = NextRand01() * kTwoPi;
                    away = { std::cos(randAng), std::sin(randAng), 0.0f };
                }
                Vec3 awayNorm = away.Normalized();
                a.threatSourcePos = panicThreatPos;
                a.flightTimer = 0.0f;
                a.anim.flightPitch = std::max(a.anim.flightPitch, 0.24f);
                a.anim.forwardDir = ProjectOntoPlane(Vec3::Lerp(a.anim.forwardDir, awayNorm, 0.55f), { 0.0f, 0.0f, 1.0f });
                a.desiredForward = awayNorm;
            }
        }
        return;
    }

    // 3. Check nearby peds (firing, aiming, sprinting, stealth, friendly companions)
    if (!panicTriggered) {
        const bool isCuriousCompanion = desc.isFriendly || (a.species == SpeciesId::CityCat);

        for (size_t i = 0; i < pedStimuli_.Size(); ++i) {
            const PedStimulus& ped = pedStimuli_[i];
            Vec3 toPed = ped.pos - a.anim.position;
            float distSq = toPed.LengthSq();

            const float fireAlertRadius = ped.isSilenced ? 32.0f : 145.0f;
            if (ped.isFiring && distSq < fireAlertRadius * fireAlertRadius) {
                panicTriggered = true;
                highPriorityPanic = true;
                panicThreatPos = ped.pos;
                break;
            }

            const bool isStealthApproach = ped.isPlayer
                && ped.isCrouching
                && (ped.speedMps <= 1.35f)
                && !ped.isFiring
                && !ped.isAiming;

            const float aimAlertRadius = desc.isAvian ? 13.5f : 10.5f;
            if (!isStealthApproach && ped.isAiming && distSq < aimAlertRadius * aimAlertRadius) {
                Vec3 fromPed = a.anim.position - ped.pos;
                fromPed.z = 0.0f;
                float len2D = fromPed.Length2D();
                float aimDot = (len2D > 0.05f) ? Vec3::Dot(fromPed * (1.0f / len2D), ped.forward) : 1.0f;
                if (aimDot > 0.84f || distSq < 5.5f * 5.5f) {
                    panicTriggered = true;
                    highPriorityPanic = true;
                    panicThreatPos = ped.pos;
                    break;
                }
            }

            const float runAlertRadius = desc.isAvian ? 11.5f : 8.5f;
            if (!isStealthApproach && (ped.isRunning || ped.isAirborne) && distSq < runAlertRadius * runAlertRadius) {
                Vec3 fromPed = a.anim.position - ped.pos;
                float closingRate = Vec3::Dot(ped.vel, fromPed);
                bool closingIn = (closingRate > 0.35f) || (distSq < 4.5f * 4.5f);
                if (closingIn && (!isCuriousCompanion || (distSq < 4.2f * 4.2f && ped.speedMps > 3.6f))) {
                    panicTriggered = true;
                    if (distSq < 3.6f * 3.6f) highPriorityPanic = true;
                    panicThreatPos = ped.pos;
                    break;
                }
            }

            if (desc.isAvian && !isStealthApproach) {
                if (distSq < 7.5f * 7.5f) {
                    panicTriggered = true;
                    panicThreatPos = ped.pos;
                    break;
                }
                if (distSq < 11.5f * 11.5f) {
                    a.hasLookTarget = true;
                    a.lookTargetPos = ped.pos + Vec3{ 0.0f, 0.0f, 0.75f };
                    a.anim.speed = 0.0f;
                }
            }

            if (distSq < 8.5f * 8.5f) {
                a.hasLookTarget = true;
                a.lookTargetPos = ped.pos + Vec3{ 0.0f, 0.0f, isStealthApproach ? 0.25f : 0.6f };
                const bool pedInWater = ped.isInWater;

                if (isStealthApproach) {
                    if (isCuriousCompanion && a.aiState != AnimalAIState::Flee && distSq > 1.75f * 1.75f && !pedInWater) {
                        a.aiState = AnimalAIState::ApproachFriendly;
                        if (a.obstacleAvoidTimer <= 0.0f) {
                            a.desiredForward = ProjectOntoPlane(toPed, a.anim.surfaceNormal);
                        }
                        a.stateTimer = 2.0f;
                    }
                    continue;
                }

                if (isCuriousCompanion && a.aiState != AnimalAIState::Flee && a.aiState != AnimalAIState::EvadeVehicle) {
                    if (pedInWater) {
                        if (a.aiState == AnimalAIState::ApproachFriendly) {
                            a.aiState = AnimalAIState::Idle;
                            a.idleSub = IdleSubBehavior::LookAround;
                            a.stateTimer = 2.2f;
                        }
                    }
                    else if (ped.speedMps <= 2.35f && distSq > 1.75f * 1.75f) {
                        a.aiState = AnimalAIState::ApproachFriendly;
                        if (a.obstacleAvoidTimer <= 0.0f) {
                            a.desiredForward = ProjectOntoPlane(toPed, a.anim.surfaceNormal);
                        }
                        a.stateTimer = 2.2f;
                    }
                    else if (distSq <= 1.75f * 1.75f) {
                        a.aiState = AnimalAIState::Idle;
                        a.idleSub = IdleSubBehavior::LookAround;
                        a.stateTimer = 2.5f;
                    }
                }
                else if (!isCuriousCompanion && !desc.canClimbWalls) {
                    if (distSq < 3.8f * 3.8f) {
                        panicTriggered = true;
                        if (distSq < 2.6f * 2.6f) highPriorityPanic = true;
                        panicThreatPos = ped.pos;
                        break;
                    }
                    else if (a.aiState == AnimalAIState::Wander) {
                        a.aiState = AnimalAIState::Idle;
                        a.idleSub = IdleSubBehavior::LookAround;
                        a.alertTimer = 0.9f;
                        a.stateTimer = 1.2f;
                    }
                }
            }
        }
    }

    // 4. Check oncoming ground vehicles & sirens/horns
    if (!panicTriggered) {
        for (size_t i = 0; i < vehStimuli_.Size(); ++i) {
            const VehicleStimulus& veh = vehStimuli_[i];
            if (veh.isHelicopter || veh.isPlane) continue;

            Vec3 toAnimal = a.anim.position - veh.pos;
            float distSq = toAnimal.LengthSq();

            if (veh.isSiren && distSq < 62.0f * 62.0f) {
                panicTriggered = true;
                highPriorityPanic = true;
                panicThreatPos = veh.pos;
                break;
            }

            if (veh.isHonking && distSq < 28.0f * 28.0f) {
                panicTriggered = true;
                highPriorityPanic = true;
                panicThreatPos = veh.pos;
                break;
            }

            if (veh.speedMps > 0.6f) {
                float alongPath = Vec3::Dot(toAnimal, veh.forward);
                if (alongPath < -3.0f) continue;

                if (veh.speedMps > 10.5f && distSq < 14.0f * 14.0f) {
                    Vec3 lateral = toAnimal - veh.forward * alongPath;
                    if (lateral.Length2DSq() < 7.5f * 7.5f) {
                        panicTriggered = true;
                        highPriorityPanic = true;
                        panicThreatPos = veh.pos;
                        break;
                    }
                }

                if (distSq < 11.5f * 11.5f && alongPath < 10.5f) {
                    Vec3 lateral = toAnimal - veh.forward * alongPath;
                    if (lateral.Length2DSq() < 4.5f * 4.5f) {
                        a.aiState = AnimalAIState::EvadeVehicle;
                        a.stateTimer = 1.35f;
                        if (a.obstacleAvoidTimer <= 0.0f) {
                            Vec3 sideDir{ -veh.forward.y, veh.forward.x, 0.0f };
                            if (Vec3::Dot(sideDir, lateral) < 0.0f) sideDir = sideDir * -1.0f;
                            a.desiredForward = ProjectOntoPlane(sideDir, a.anim.surfaceNormal);
                        }
                        a.hasLookTarget = true;
                        a.lookTargetPos = veh.pos;
                    }
                }
            }
        }
    }

    if (panicTriggered) {
        if (!highPriorityPanic) {
            if (a.aiState == AnimalAIState::Flee) {
                return;
            }
            if (a.fleeCalmCooldown > 0.0f) {
                return;
            }
        }

        if (desc.isAvian) {
            if (a.flockId != 0) {
                TriggerFlockTakeoff(a.flockId, panicThreatPos);
            } else {
                a.takeoffOriginPos = a.anim.position;
                a.aiState = AnimalAIState::BirdFlight;
                a.threatSourcePos = panicThreatPos;
                a.takeoffDelay = 0.0f;
                a.flightTimer = 0.0f;
            }
            return;
        }

        // Keep wall-climbing animals on the wall plane when startled so horizontal Flee physics never traps them
        if (a.aiState == AnimalAIState::WallClimb) {
            Vec3 U = (a.anim.surfaceNormal.LengthSq() > 1e-4f) ? a.anim.surfaceNormal.Normalized() : Vec3{ 0.0f, 0.0f, 1.0f };
            Vec3 wallAway = ProjectOntoPlane(a.anim.position - panicThreatPos, U);
            if (wallAway.LengthSq() > 1e-4f) {
                a.desiredForward = wallAway.Normalized();
            }
            else {
                Vec3 wallUp = ProjectOntoPlane({ 0.0f, 0.0f, 1.0f }, U);
                a.desiredForward = (wallUp.LengthSq() > 1e-4f) ? wallUp.Normalized() : Vec3{ 0.0f, 0.0f, 1.0f };
            }
            a.stateTimer = 1.5f;
            return;
        }

        // All ground animals — including friendly dogs and cats — flee from high-priority threats
        bool wasAlreadyFleeing = (a.aiState == AnimalAIState::Flee);
        a.aiState = AnimalAIState::Flee;
        a.threatSourcePos = panicThreatPos;
        a.alertTimer = 0.0f;
        if (!wasAlreadyFleeing) {
            a.stateTimer = 2.35f + NextRand01() * 1.15f;
        } else if (highPriorityPanic) {
            a.stateTimer = std::max(a.stateTimer, 2.10f);
        }

        // Never overwrite active obstacle-avoidance steering; prevents wall-hugging zig-zag vibration
        if (a.obstacleAvoidTimer <= 0.0f) {
            Vec3 away = a.anim.position - panicThreatPos;
            away.z = 0.0f;
            if (away.LengthSq() < 0.01f) {
                float ang = NextRand01() * kTwoPi;
                away = { std::cos(ang), std::sin(ang), 0.0f };
            }
            Vec3 bestFlee = ComputeContextFleeDirection(a, away.Normalized());
            a.desiredForward = ProjectOntoPlane(bestFlee, a.anim.surfaceNormal);
        }
    }
}

void AnimalManager::RebuildSpatialGrid() {
    spatialHead_.fill(-1);
    const size_t count = std::min(pool_.size(), kMaxSpatialEntities);
    for (size_t i = 0; i < count; ++i) {
        const AnimalEntity& e = pool_[i];
        if (!e.active || e.isDead || e.fadingOut) {
            spatialNext_[i] = -1;
            continue;
        }
        const int cx = static_cast<int>(std::floor(e.anim.position.x * 0.25f)) & 15;
        const int cy = static_cast<int>(std::floor(e.anim.position.y * 0.25f)) & 15;
        const size_t cell = static_cast<size_t>((cy << 4) | cx);
        spatialNext_[i] = spatialHead_[cell];
        spatialHead_[cell] = static_cast<int16_t>(i);
    }
}

void AnimalManager::ComputeAnimalSeparation(
    size_t selfIdx,
    const AnimalEntity& a,
    bool is3D,
    Vec3& outRepelDir,
    float& outMaxOverlap,
    float& outForwardBlock) const {

    outRepelDir = { 0.0f, 0.0f, 0.0f };
    outMaxOverlap = 0.0f;
    outForwardBlock = 0.0f;

    if (a.lod == LogicLOD::Far || selfIdx >= kMaxSpatialEntities) {
        return;
    }

    Vec3 accum{ 0.0f, 0.0f, 0.0f };
    const float selfRadius = a.cachedSeparationRadius;
    const int baseCx = static_cast<int>(std::floor(a.anim.position.x * 0.25f));
    const int baseCy = static_cast<int>(std::floor(a.anim.position.y * 0.25f));

    for (int oy = -1; oy <= 1; ++oy) {
        const int ny = (baseCy + oy) & 15;
        for (int ox = -1; ox <= 1; ++ox) {
            const int nx = (baseCx + ox) & 15;
            const size_t cell = static_cast<size_t>((ny << 4) | nx);

            for (int16_t idx = spatialHead_[cell]; idx >= 0; idx = spatialNext_[static_cast<size_t>(idx)]) {
                const size_t j = static_cast<size_t>(idx);
                if (j == selfIdx) continue;
                const AnimalEntity& other = pool_[j];
                if (other.anim.isAirborne != a.anim.isAirborne) continue;

                float pairSpacing = (selfRadius + other.cachedSeparationRadius) * 0.72f;
                if (pairSpacing < 0.45f) pairSpacing = 0.45f;

                float dx = a.anim.position.x - other.anim.position.x;
                float dy = a.anim.position.y - other.anim.position.y;
                if (std::abs(dx) > pairSpacing || std::abs(dy) > pairSpacing) continue;

                float dz = a.anim.position.z - other.anim.position.z;
                if (!is3D) {
                    if (std::abs(dz) > 1.15f) continue;
                    dz = 0.0f;
                }
                else if (std::abs(dz) > pairSpacing) {
                    continue;
                }

                float distSq = dx * dx + dy * dy + dz * dz;
                float spacingSq = pairSpacing * pairSpacing;
                if (distSq >= spacingSq) continue;

                float dist = std::sqrt(distSq);
                float overlap = 1.0f - (dist / pairSpacing);
                Vec3 awayDir{};
                if (dist > 1e-3f) {
                    float invDist = 1.0f / dist;
                    awayDir = { dx * invDist, dy * invDist, dz * invDist };
                }
                else {
                    float tieAngle = static_cast<float>(selfIdx) * 2.3999632f;
                    awayDir = { std::cos(tieAngle), std::sin(tieAngle), 0.0f };
                }

                accum += awayDir * overlap;
                if (overlap > outMaxOverlap) {
                    outMaxOverlap = overlap;
                }

                float toNeighborDot = -(awayDir.x * a.anim.forwardDir.x + awayDir.y * a.anim.forwardDir.y);
                if (toNeighborDot > 0.30f) {
                    float blockFactor = overlap * toNeighborDot;
                    if (blockFactor > outForwardBlock) {
                        outForwardBlock = blockFactor;
                    }
                }
            }
        }
    }

    if (outMaxOverlap > 0.0f && accum.LengthSq() > 1e-6f) {
        outRepelDir = accum.Normalized();
    }
}

void AnimalManager::SteerAroundObstacles(AnimalEntity& a, float stepDt) {
    const float normLenSq = a.anim.surfaceNormal.LengthSq();
    Vec3 U = (std::abs(normLenSq - 1.0f) < 1e-3f) ? a.anim.surfaceNormal : a.anim.surfaceNormal.Normalized();
    Vec3 fwd = ProjectOntoPlane(a.anim.forwardDir, U);
    if (fwd.LengthSq() < 1e-4f) return;

    Vec3 origin = a.anim.position + U * a.cachedProbeOriginZ;
    float probeDist = a.cachedProbeDist;

    auto probeRay = [&](const Vec3& dir, float maxDist, float& outClearFrac, Vec3* outHitNormal) -> bool {
        CColPoint cp;
        CEntity* hitEnt = nullptr;
        CVector cStart(origin.x, origin.y, origin.z);
        CVector cEnd(origin.x + dir.x * maxDist, origin.y + dir.y * maxDist, origin.z + dir.z * maxDist);
        bool hit = CWorld::ProcessLineOfSight(
            cStart, cEnd, cp, hitEnt,
            true,  // buildings
            true,  // vehicles
            false, // peds
            true,  // objects (fences, poles, props)
            false, // dummies
            false, false, false
        );
        if (!hit) {
            outClearFrac = 1.0f;
            return false;
        }
        if (cp.m_vecNormal.z > 0.72f) {
            outClearFrac = 1.0f;
            return false;
        }
        Vec3 hitPt{ cp.m_vecPoint.x, cp.m_vecPoint.y, cp.m_vecPoint.z };
        outClearFrac = ClampFloat((hitPt - origin).Length() / maxDist, 0.0f, 1.0f);
        if (outHitNormal) {
            *outHitNormal = { cp.m_vecNormal.x, cp.m_vecNormal.y, cp.m_vecNormal.z };
        }
        return true;
    };

    auto probeWater = [&](const Vec3& dir, float maxDist, float& outDryFrac) -> bool {
        auto checkStep = [&](float frac) -> bool {
            Vec3 p = a.anim.position + dir * (maxDist * frac);
            // Fast water-level check avoids 6 vertical raycasts per animal unless water is actually present
            if (!BiomeDetector::IsPointInWater(p.x, p.y, a.anim.position.z - 0.35f, nullptr)) {
                return false;
            }
            GroundSample gs = BiomeDetector::SampleGround(p.x, p.y, a.anim.position.z + a.cachedStepProbeTopZ, 0.0f);
            float checkZ = gs.valid ? gs.point.z : a.anim.position.z;
            return BiomeDetector::IsPointInWater(p.x, p.y, checkZ, nullptr);
        };
        if (checkStep(0.55f)) {
            outDryFrac = 0.35f;
            return true;
        }
        if (checkStep(1.0f)) {
            outDryFrac = 0.75f;
            return true;
        }
        outDryFrac = 1.0f;
        return false;
    };

    float centerClear = 1.0f;
    float leftClear = 1.0f;
    float rightClear = 1.0f;
    Vec3 centerHitNormal{ 0.0f, 0.0f, 0.0f };
    Vec3 sideHitNormal{ 0.0f, 0.0f, 0.0f };

    constexpr float kCos38 = 0.7899922f;
    constexpr float kSin38 = 0.6131169f;
    Vec3 leftDir = ProjectOntoPlane(RotateAroundAxisZCached(fwd, kCos38, kSin38), U); // +38 deg
    Vec3 rightDir = ProjectOntoPlane(RotateAroundAxisZCached(fwd, kCos38, -kSin38), U); // -38 deg

    bool hitCenter = probeRay(fwd, probeDist, centerClear, &centerHitNormal);
    bool hitLeft   = probeRay(leftDir, probeDist * 0.95f, leftClear, &sideHitNormal);
    bool hitRight  = probeRay(rightDir, probeDist * 0.95f, rightClear, hitLeft ? nullptr : &sideHitNormal);

    float waterLookAhead = std::max(probeDist * 1.45f, a.anim.speed * 0.75f + 1.15f);
    float centerDryFrac = 1.0f;
    float leftDryFrac = 1.0f;
    float rightDryFrac = 1.0f;
    bool waterCenter = probeWater(fwd, waterLookAhead, centerDryFrac);
    bool waterLeft   = probeWater(leftDir, waterLookAhead * 0.95f, leftDryFrac);
    bool waterRight  = probeWater(rightDir, waterLookAhead * 0.95f, rightDryFrac);

    if (hitCenter || waterCenter) {
        float effectiveLeftScore = leftClear * (waterLeft ? 0.12f : 1.0f);
        float effectiveRightScore = rightClear * (waterRight ? 0.12f : 1.0f);

        // Choose turn side with sticky hysteresis so left/right never oscillates frame-to-frame
        int8_t chosenSign = a.committedTurnSign;
        if (chosenSign == 0 || a.turnCommitTimer <= 0.0f) {
            if (effectiveLeftScore > effectiveRightScore + 0.08f) {
                chosenSign = 1;
            } else if (effectiveRightScore > effectiveLeftScore + 0.08f) {
                chosenSign = -1;
            } else {
                chosenSign = (NextRand01() >= 0.5f) ? 1 : -1;
            }
            a.committedTurnSign = chosenSign;
            a.turnCommitTimer = 0.60f;
        } else {
            // Flip committed side if current side leads into water or a dead-end while opposite side is dry & open
            if (chosenSign > 0 && (waterLeft || leftClear < 0.22f) && !waterRight && rightClear > 0.55f) {
                chosenSign = -1;
                a.committedTurnSign = chosenSign;
                a.turnCommitTimer = 0.60f;
            } else if (chosenSign < 0 && (waterRight || rightClear < 0.22f) && !waterLeft && leftClear > 0.55f) {
                chosenSign = 1;
                a.committedTurnSign = chosenSign;
                a.turnCommitTimer = 0.60f;
            }
        }

        Vec3 escapeDir = fwd;
        Vec3 wallN = ProjectOntoPlane(centerHitNormal, U);
        if (hitCenter && !waterCenter && wallN.LengthSq() > 0.04f && (leftClear > 0.30f || rightClear > 0.30f)) {
            Vec3 tangentLeft = Vec3::Cross(U, wallN).Normalized();
            Vec3 tangentRight = tangentLeft * -1.0f;
            Vec3 preferredSideDir = (chosenSign > 0) ? leftDir : rightDir;
            Vec3 chosenTangent = (Vec3::Dot(tangentLeft, preferredSideDir) >= Vec3::Dot(tangentRight, preferredSideDir))
                ? tangentLeft
                : tangentRight;
            // Strong normal component (0.62f) keeps clean stand-off distance instead of scraping the wall
            escapeDir = ProjectOntoPlane(chosenTangent + wallN * 0.62f, U);
        } else {
            // Precomputed cos/sin for 2.20 rad (urgent) and 1.62 rad (standard) escape turns
            const bool urgentTurn = (centerClear < 0.35f) || (centerDryFrac < 0.50f);
            const float cosEsc = urgentTurn ? -0.5885011f : -0.0491838f;
            const float sinEsc = static_cast<float>(chosenSign) * (urgentTurn ? 0.8084964f : 0.9987897f);
            escapeDir = ProjectOntoPlane(RotateAroundAxisZCached(fwd, cosEsc, sinEsc), U);
        }

        a.desiredForward = escapeDir;
        a.obstacleAvoidTimer = 0.52f;
        a.unstuckBoostTimer = std::max(a.unstuckBoostTimer, 0.38f);
        a.stateTimer = std::max(a.stateTimer, 1.8f);

        // Apply immediate heading assist when dangerously close to wall or shoreline
        if (centerClear < 0.38f || centerDryFrac < 0.50f) {
            a.anim.forwardDir = ProjectOntoPlane(Vec3::Lerp(fwd, escapeDir, 0.40f), U);
        }
    } else if ((hitLeft || waterLeft) && !(hitRight || waterRight)) {
        // Gentle stand-off steer away from left wall or shoreline using precomputed 0.78 / 0.68 rad trig
        a.committedTurnSign = -1;
        a.turnCommitTimer = std::max(a.turnCommitTimer, 0.36f);
        a.obstacleAvoidTimer = std::max(a.obstacleAvoidTimer, 0.34f);
        const float cosSide = waterLeft ? 0.7109135f : 0.7775727f;
        const float sinSide = waterLeft ? -0.7032794f : -0.6287930f;
        a.desiredForward = ProjectOntoPlane(RotateAroundAxisZCached(fwd, cosSide, sinSide), U);
    } else if ((hitRight || waterRight) && !(hitLeft || waterLeft)) {
        // Gentle stand-off steer away from right wall or shoreline using precomputed 0.78 / 0.68 rad trig
        a.committedTurnSign = 1;
        a.turnCommitTimer = std::max(a.turnCommitTimer, 0.36f);
        a.obstacleAvoidTimer = std::max(a.obstacleAvoidTimer, 0.34f);
        const float cosSide = waterRight ? 0.7109135f : 0.7775727f;
        const float sinSide = waterRight ? 0.7032794f : 0.6287930f;
        a.desiredForward = ProjectOntoPlane(RotateAroundAxisZCached(fwd, cosSide, sinSide), U);
    }

    // Fast sliding-window stuck watchdog (0.28s real-time window, FPS-independent)
    if (a.anim.speed > 0.12f && a.anim.restBlend < 0.25f) {
        a.stuckTimer += stepDt;
        if (a.stuckTimer >= 0.28f) {
            float movedSq = (a.anim.position - a.stuckCheckPos).Length2DSq();
            float minExpected = a.anim.speed * a.stuckTimer * 0.32f;
            if (movedSq < minExpected * minExpected) {
                a.consecutiveStuckCount = static_cast<uint8_t>(std::min<int>(a.consecutiveStuckCount + 1, 6));

                constexpr float kTestSigns[4] = { 1.0f, -1.0f, 1.0f, -1.0f };
                constexpr float kTestCos[4] = { 0.2190067f,  0.2190067f, -0.7702313f, -0.7702313f };
                constexpr float kTestSin[4] = { 0.9757234f, -0.9757234f,  0.6377647f, -0.6377647f };
                float bestClear = -1.0f;
                int8_t bestSign = (a.committedTurnSign != 0) ? a.committedTurnSign : 1;
                Vec3 bestDir = ProjectOntoPlane(RotateAroundAxisZCached(fwd, -0.7038453f, 0.7103533f), U);
                for (int k = 0; k < 4; ++k) {
                    Vec3 cand = ProjectOntoPlane(RotateAroundAxisZCached(fwd, kTestCos[k], kTestSin[k]), U);
                    float cFrac = 0.0f;
                    float wFrac = 1.0f;
                    probeRay(cand, probeDist * 1.25f, cFrac, nullptr);
                    if (probeWater(cand, waterLookAhead, wFrac)) {
                        cFrac *= 0.05f;
                    }
                    if (cFrac > bestClear) {
                        bestClear = cFrac;
                        bestDir = cand;
                        bestSign = (kTestSigns[k] >= 0.0f) ? 1 : -1;
                    }
                }

                a.committedTurnSign = bestSign;
                a.turnCommitTimer = 0.65f;
                a.obstacleAvoidTimer = 0.55f;
                a.desiredForward = bestDir;
                a.anim.forwardDir = ProjectOntoPlane(Vec3::Lerp(fwd, bestDir, 0.65f), U);
                a.unstuckBoostTimer = 0.65f;
                a.stateTimer = std::max(a.stateTimer, 2.0f);

                if (a.consecutiveStuckCount >= 2 && bestClear > 0.35f) {
                    Vec3 nudgePos = a.anim.position + bestDir * 0.24f;
                    GroundSample gs = BiomeDetector::SampleGround(nudgePos.x, nudgePos.y, a.anim.position.z + a.cachedStepProbeTopZ, 0.0f);
                    if (gs.valid && !gs.underwater && !BiomeDetector::IsPointInWater(gs.point.x, gs.point.y, gs.point.z, nullptr)
                        && gs.normal.z >= 0.62f && std::abs(gs.point.z - a.anim.position.z) <= a.cachedMaxStepUp) {
                        a.anim.position = gs.point;
                        a.anim.surfaceNormal = gs.normal;
                    }
                }
            } else {
                a.consecutiveStuckCount = 0;
            }
            a.stuckCheckPos = a.anim.position;
            a.stuckTimer = 0.0f;
        }
    } else {
        a.stuckCheckPos = a.anim.position;
        a.stuckTimer = 0.0f;
        a.consecutiveStuckCount = 0;
    }
}

void AnimalManager::Update(float dt, const ModConfig& cfg) {
    CPed* player = FindPlayerPed();
    if (!player) return;

    bool writeAllowed = cfg.IsNativeWorldWriteAllowed();
    CWanted* playerWanted = writeAllowed ? FindPlayerWanted() : nullptr;

    CVector pPos = player->GetPosition();
    Vec3 playerPos{ pPos.x, pPos.y, pPos.z };
    float playerHeading = player->GetHeading();

    CVehicle* playerVeh = FindPlayerVehicle(-1, false);
    CVector rawVel = playerVeh ? playerVeh->m_vecMoveSpeed : player->m_vecMoveSpeed;
    Vec3 playerVel{ rawVel.x * 50.0f, rawVel.y * 50.0f, rawVel.z * 50.0f };
    float playerSpeed2D = playerVel.Length2D();

    Vec3 playerTravelDir{ -std::sin(playerHeading), std::cos(playerHeading), 0.0f };
    if (playerSpeed2D > 1.2f) {
        float invSpd = 1.0f / playerSpeed2D;
        playerTravelDir = { playerVel.x * invSpd, playerVel.y * invSpd, 0.0f };
    }

    // Infrequent player reference elevation cache (every 1.25s when grounded / non-airborne)
    playerRefZCooldown_ -= dt;
    if (!hasCachedPlayerRefZ_ || playerRefZCooldown_ <= 0.0f) {
        bool isAircraft = playerVeh && (playerVeh->m_nVehicleSubClass == VEHICLE_HELI || playerVeh->m_nVehicleSubClass == VEHICLE_PLANE);
        if (!isAircraft && std::abs(playerVel.z) < 4.5f) {
            cachedPlayerRefZ_ = playerPos.z;
            hasCachedPlayerRefZ_ = true;
        } else if (!hasCachedPlayerRefZ_) {
            cachedPlayerRefZ_ = playerPos.z;
            hasCachedPlayerRefZ_ = true;
        }
        playerRefZCooldown_ = 1.25f;
    }

    // Cached player biome check (re-sampled only every 0.45s or after 12m travel)
    biomeSampleCooldown_ -= dt;
    if (biomeSampleCooldown_ <= 0.0f || (playerPos - lastBiomeSamplePos_).Length2DSq() > 144.0f) {
        GroundSample playerGround = BiomeDetector::SampleGround(playerPos.x, playerPos.y, playerPos.z + 1.2f, 0.0f);
        if (playerGround.valid) {
            currentPlayerBiome_ = BiomeDetector::ClassifyLocation(playerPos, playerGround.surfaceId);
            lastBiomeSamplePos_ = playerPos;
        }
        biomeSampleCooldown_ = 0.45f;
    }

    // Keep read-only AI sensory receptors active even when EnableInteraction=0 (manual write cut-off)
    BuildWorldStimuli(dt, playerPos, playerVel, playerSpeed2D);

    // Precompute frame-level constants once
    animalDamagedThisFrame_ = false;
    const float effectiveDespawn = std::max(cfg.despawnDistance, 150.0f);
    const float despawnSq = effectiveDespawn * effectiveDespawn;
    const float lodMidSq = cfg.lodMidDistance * cfg.lodMidDistance;
    const float lodLowSq = cfg.lodLowDistance * cfg.lodLowDistance;
    const bool fastDriving = (playerSpeed2D > 5.5f);
    void* shadowTex = (cfg.enableShadows && activeCount_ > 0) ? *reinterpret_cast<void**>(0xC403E4) : nullptr;

    if (activeCount_ > 1) {
        RebuildSpatialGrid();
    }
    else {
        spatialHead_.fill(-1);
    }

    const float hardDespawnSq = (effectiveDespawn + 14.0f) * (effectiveDespawn + 14.0f);
    const float edgeFadeStart = std::max(40.0f, effectiveDespawn - 16.0f);
    const float edgeFadeStartSq = edgeFadeStart * edgeFadeStart;
    const float invEdgeFadeSpanSq = 1.0f / std::max(1.0f, despawnSq - edgeFadeStartSq);

    for (size_t i = 0; i < pool_.size(); ++i) {
        AnimalEntity& a = pool_[i];
        if (!a.active) continue;

        Vec3 relToPlayer = a.anim.position - playerPos;
        float distSq = relToPlayer.Length2DSq();
        bool highAirDespawn = (!a.isDead && a.aiState == AnimalAIState::BirdFlight && (a.anim.position.z - playerPos.z) > 48.0f);
        bool expiredCorpse = (a.isDead && a.corpseTimer <= 0.0f);
        bool submergedDespawn = (!a.isDead && a.submergedTimer >= 2.5f);

        // Rear-wake recycling: free slots left > 42m behind a moving vehicle so forward ring spawns stay populated
        bool rearWakeDespawn = false;
        if (fastDriving && distSq > 52.0f * 52.0f) {
            float alongTravel = relToPlayer.x * playerTravelDir.x + relToPlayer.y * playerTravelDir.y;
            if (alongTravel < -42.0f) {
                rearWakeDespawn = true;
            }
        }

        if (distSq > despawnSq || highAirDespawn || expiredCorpse || rearWakeDespawn || submergedDespawn) {
            if (!a.fadingOut) {
                a.fadingOut = true;
                if (a.proxyPed && IsProxyPedValid(a.proxyPed)) {
                    SetEntityUsesCollision(a.proxyPed, false);
                    SetEntityVisible(a.proxyPed, false);
                    StabilizeProxyPedPhysics(a.proxyPed, true);
                }
            }
        }

        // Advance per-animal fade-in / fade-out alpha
        if (a.fadingOut) {
            a.fadeAlpha = std::max(0.0f, a.fadeAlpha - dt * 1.85f);
        }
        else {
            a.fadeAlpha = std::min(1.0f, a.fadeAlpha + dt * 2.25f);
        }

        // Smooth squared-distance horizon fade near outer despawn ring (avoids sqrtf)
        if (!a.fadingOut && distSq > edgeFadeStartSq) {
            float horizonFactor = ClampFloat((despawnSq - distSq) * invEdgeFadeSpanSq, 0.0f, 1.0f);
            if (horizonFactor < a.fadeAlpha) {
                a.fadeAlpha = horizonFactor;
            }
        }

        if ((a.fadingOut && a.fadeAlpha <= 0.002f) || distSq > hardDespawnSq) {
            if (a.isDead && deadCorpseCount_ > 0) {
                deadCorpseCount_--;
            }
            DestroyProxyPed(a);
            a.active = false;
            a.isDead = false;
            a.fadeAlpha = 0.0f;
            a.generation++;
            if (activeCount_ > 0) activeCount_--;
            deadSlotCount_++;
            continue;
        }

        if (distSq < lodMidSq) {
            a.lod = LogicLOD::Near;
        } else if (distSq < lodLowSq) {
            a.lod = LogicLOD::Mid;
        } else {
            a.lod = LogicLOD::Far;
        }

        UpdateSingleAnimal(i, a, dt, cfg);
        if (a.active && cfg.enableShadows) {
            SubmitProportionalShadow(a, playerPos, shadowTex);
        }
    }

    if (writeAllowed && playerWanted) {
        if (animalDamagedThisFrame_) {
            if (playerWanted->m_nChaosLevel > trackedChaos_) {
                playerWanted->m_nChaosLevel = trackedChaos_;
            }
            if (playerWanted->m_nWantedLevel > trackedWantedLevel_) {
                playerWanted->m_nWantedLevel = trackedWantedLevel_;
            }
        }
        trackedChaos_ = playerWanted->m_nChaosLevel;
        trackedWantedLevel_ = playerWanted->m_nWantedLevel;
    }

    const int currentBiomeCap = cfg.GetEffectiveMaxAnimals(currentPlayerBiome_);
    if (cfg.biomeAutoSpawn && currentBiomeCap > 0 && static_cast<int>(activeCount_) < currentBiomeCap) {
        autoSpawnCooldown_ -= dt;
        if (autoSpawnCooldown_ <= 0.0f) {
            TryBiomeAutoSpawn(playerPos, playerTravelDir, playerSpeed2D, playerVeh != nullptr, cfg);
            if (playerSpeed2D > 5.0f) {
                autoSpawnCooldown_ = ClampFloat(0.42f - playerSpeed2D * 0.009f, 0.14f, 0.34f);
            }
            else {
                autoSpawnCooldown_ = (activeCount_ < 12) ? 0.32f : 0.68f;
            }
        }
    }

    MaybeCompactPool(dt);
}

void AnimalManager::SampleAnimalFeetIK(AnimalEntity& a) {
    Vec3 U = a.anim.surfaceNormal.Normalized();
    Vec3 F = ProjectOntoPlane(a.anim.forwardDir, U);
    Vec3 R = Vec3::Cross(F, U).Normalized();

    const float halfL = a.cachedIkHalfLen;
    const float lat = a.cachedIkLat;

    const Vec3 offsets[4] = {
        R * (-lat) + F * halfL,
        R * ( lat) + F * halfL,
        R * (-lat) - F * halfL,
        R * ( lat) - F * halfL
    };

    for (int i = 0; i < 4; ++i) {
        Vec3 pawWorld = a.anim.position + offsets[i];
        GroundSample footGs = BiomeDetector::SampleLineSegment(pawWorld + U * 0.45f, pawWorld - U * 0.55f);
        if (footGs.valid) {
            a.anim.footGroundOffsetZ[i] = Vec3::Dot(footGs.point - a.anim.position, U);
        } else {
            a.anim.footGroundOffsetZ[i] = 0.0f;
        }
    }
}

void AnimalManager::UpdateWallClimbingAnimal(AnimalEntity& a, const SpeciesDescriptor& desc, float dt) {
    Vec3 U = (a.anim.surfaceNormal.LengthSq() > 1e-4f) ? a.anim.surfaceNormal.Normalized() : Vec3{ 0.0f, 0.0f, 1.0f };
    Vec3 wallUp = ProjectOntoPlane({ 0.0f, 0.0f, 1.0f }, U);
    if (wallUp.LengthSq() < 1e-4f) {
        wallUp = ProjectOntoPlane({ 0.0f, 1.0f, 0.0f }, U);
    }
    wallUp = wallUp.Normalized();
    Vec3 wallRight = Vec3::Cross(wallUp, U);
    wallRight = (wallRight.LengthSq() > 1e-4f) ? wallRight.Normalized() : Vec3{ 1.0f, 0.0f, 0.0f };

    Vec3 desiredOnWall = ProjectOntoPlane(a.desiredForward, U);
    a.desiredForward = (desiredOnWall.LengthSq() > 1e-4f) ? desiredOnWall.Normalized() : wallUp;

    Vec3 curFwd = ProjectOntoPlane(a.anim.forwardDir, U);
    if (curFwd.LengthSq() < 1e-4f) {
        curFwd = a.desiredForward;
    }
    Vec3 blendedFwd = ProjectOntoPlane(
        Vec3::Lerp(curFwd, a.desiredForward, ClampFloat(dt * 4.5f, 0.0f, 1.0f)),
        U
    );
    a.anim.forwardDir = (blendedFwd.LengthSq() > 1e-4f) ? blendedFwd.Normalized() : wallRight;
    a.anim.speed = LerpFloat(a.anim.speed, desc.moveSpeedWalk, ClampFloat(dt * 4.0f, 0.0f, 1.0f));

    a.stateTimer -= dt;
    if (a.stateTimer <= 0.0f) {
        float sideBias = (NextRand01() - 0.5f) * 1.25f;
        // Preserve downward momentum when descending a cliff; otherwise favor upward climbing to the top
        Vec3 verticalIntent = (a.desiredForward.z < -0.25f) ? (wallUp * -1.0f) : wallUp;
        Vec3 chosen = ProjectOntoPlane(verticalIntent + wallRight * sideBias, U);
        a.desiredForward = (chosen.LengthSq() > 1e-4f) ? chosen.Normalized() : verticalIntent;
        a.stateTimer = 2.0f + NextRand01() * 3.0f;
    }

    auto exitToHorizontal = [&](const Vec3& groundPos, const Vec3& groundNormal, const Vec3& outwardDir) {
        Vec3 safeN = (groundNormal.LengthSq() > 1e-4f) ? groundNormal.Normalized() : Vec3{ 0.0f, 0.0f, 1.0f };
        Vec3 flatDir = ProjectOntoPlane(outwardDir, safeN);
        if (flatDir.LengthSq() < 1e-4f) {
            flatDir = ProjectOntoPlane({ 1.0f, 0.0f, 0.0f }, safeN);
        }
        flatDir = flatDir.Normalized();
        a.aiState = AnimalAIState::Wander;
        a.anim.position = groundPos;
        a.anim.surfaceNormal = safeN;
        a.anim.forwardDir = flatDir;
        a.desiredForward = flatDir;
        a.anim.yaw = std::atan2(-flatDir.x, flatDir.y);
        a.lastSafeGroundPos = groundPos;
        a.wallClimbCooldown = 2.5f;
        a.stateTimer = 2.5f + NextRand01() * 2.0f;
        };

    const Vec3 prevPos = a.anim.position;
    const Vec3 nextPos = prevPos + a.anim.forwardDir * (a.anim.speed * dt);
    a.groundAccumDt += dt;
    if (a.groundAccumDt >= 0.03f) {
        a.groundAccumDt = 0.0f;

        // Detect ground contact at the foot of a wall/cliff when climbing downward
        if (a.anim.forwardDir.z < -0.15f) {
            Vec3 footOut = prevPos + U * 0.22f;
            GroundSample bottomGs = BiomeDetector::SampleGround(footOut.x, footOut.y, prevPos.z + 0.35f, 0.0f);
            if (bottomGs.valid && !bottomGs.underwater && bottomGs.normal.z >= 0.62f
                && std::abs(bottomGs.point.z - prevPos.z) <= 0.28f) {
                exitToHorizontal(bottomGs.point, bottomGs.normal, U);
                ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, a.hasLookTarget, 0.0f, 0.0f, 0.0f, false, dt);
                return;
            }
        }

        GroundSample wallSample = BiomeDetector::SampleLineSegment(nextPos + U * 0.35f, nextPos - U * 0.55f);

        if (wallSample.valid && !wallSample.underwater && std::abs(wallSample.normal.z) < 0.62f) {
            a.anim.position = wallSample.point + wallSample.normal * 0.012f;
            Vec3 blendedN = Vec3::Lerp(a.anim.surfaceNormal, wallSample.normal, 0.4f);
            a.anim.surfaceNormal = (blendedN.LengthSq() > 1e-4f) ? blendedN.Normalized() : wallSample.normal.Normalized();
            Vec3 projFwd = ProjectOntoPlane(a.anim.forwardDir, a.anim.surfaceNormal);
            a.anim.forwardDir = (projFwd.LengthSq() > 1e-4f) ? projFwd.Normalized() : wallUp;
        }
        else if (a.anim.forwardDir.z >= -0.10f) {
            // Reached the top edge of the wall: step onto the roof/ledge if walkable, otherwise turn downward
            Vec3 overTopPos = nextPos - U * 0.22f;
            GroundSample topGs = BiomeDetector::SampleGround(overTopPos.x, overTopPos.y, nextPos.z + 0.55f, 0.0f);
            if (topGs.valid && !topGs.underwater && topGs.normal.z >= 0.62f
                && std::abs(topGs.point.z - prevPos.z) <= 0.85f) {
                exitToHorizontal(topGs.point, topGs.normal, U * -1.0f);
            }
            else {
                a.anim.position = prevPos;
                Vec3 turnDown = ProjectOntoPlane(wallUp * -1.0f + wallRight * ((NextRand01() - 0.5f) * 0.8f), U);
                a.desiredForward = (turnDown.LengthSq() > 1e-4f) ? turnDown.Normalized() : (wallUp * -1.0f);
                a.anim.forwardDir = a.desiredForward;
                a.stateTimer = 2.0f + NextRand01() * 2.0f;
            }
        }
        else {
            // Reached the bottom edge of the wall/cliff: transition onto horizontal ground
            Vec3 outBottomPos = prevPos + U * 0.22f;
            GroundSample floorGs = BiomeDetector::SampleGround(outBottomPos.x, outBottomPos.y, prevPos.z + 0.55f, 0.0f);
            if (floorGs.valid && !floorGs.underwater && floorGs.normal.z >= 0.62f
                && std::abs(floorGs.point.z - prevPos.z) <= 0.85f) {
                exitToHorizontal(floorGs.point, floorGs.normal, U);
            }
            else {
                a.anim.position = prevPos;
                a.desiredForward = wallUp;
                a.anim.forwardDir = wallUp;
                a.stateTimer = 2.0f;
            }
        }
    }
    else {
        a.anim.position = nextPos;
    }

    ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, a.hasLookTarget, 0.0f, 0.0f, 0.0f, false, dt);
}

void AnimalManager::UpdateBirdAnimal(size_t selfIdx, AnimalEntity& a, const SpeciesDescriptor& desc, float dt) {
    Vec3 sepDir{ 0.0f, 0.0f, 0.0f };
    float sepOverlap = 0.0f;
    float sepForwardBlock = 0.0f;
    ComputeAnimalSeparation(selfIdx, a, a.aiState == AnimalAIState::BirdFlight, sepDir, sepOverlap, sepForwardBlock);

    if (a.aiState == AnimalAIState::BirdFlight) {
        if (a.takeoffDelay > 0.0f) {
            a.takeoffDelay -= dt;
            ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, false, 0.0f, 0.0f, 0.0f, false, dt);
            return;
        }

        a.flightTimer += dt;
        a.anim.isAirborne = true;
        a.anim.surfaceNormal = { 0.0f, 0.0f, 1.0f };
        a.anim.speed = LerpFloat(a.anim.speed, desc.moveSpeedRun * 1.12f, ClampFloat(dt * 5.5f, 0.0f, 1.0f));

        // Staggered terrain/water probing: high-rate near ground (< 3.5m), low-rate at cruise altitude
        const float heightEst = a.cachedGroundValid ? (a.anim.position.z - a.cachedGroundZ) : 10.0f;
        const float probeInterval = (heightEst < 3.5f) ? 0.045f : 0.16f;
        a.flightProbeAccumDt += dt;
        if (!a.cachedGroundValid || a.flightProbeAccumDt >= probeInterval) {
            a.flightProbeAccumDt = 0.0f;
            GroundSample downGs = BiomeDetector::SampleGround(a.anim.position.x, a.anim.position.y, a.anim.position.z + 1.5f, 0.0f);
            float waterZ = 0.0f;
            const float probeRefZ = downGs.valid ? downGs.point.z : -5.0f;
            const bool inWaterNow = BiomeDetector::IsPointInWater(a.anim.position.x, a.anim.position.y, probeRefZ, &waterZ)
                || (downGs.valid && downGs.underwater);

            // Speed-adaptive single look-ahead water check (~1.15s flight horizon, clamped to [7.5m, 15.0m])
            const float lookAheadDist = ClampFloat(a.anim.speed * 1.15f, 7.5f, 15.0f);
            const Vec3 aheadPt = a.anim.position + a.anim.forwardDir * lookAheadDist;
            const bool waterAhead = BiomeDetector::IsPointInWater(aheadPt.x, aheadPt.y, probeRefZ, nullptr);

            a.cachedGroundValid = downGs.valid;
            a.cachedGroundZ = downGs.valid ? downGs.point.z : std::max(0.0f, waterZ);
            a.cachedGroundNormalZ = downGs.valid ? downGs.normal.z : 1.0f;
            a.cachedOverWaterNow = inWaterNow;
            a.cachedWaterAheadNear = waterAhead;
            a.cachedOverWater = inWaterNow || waterAhead;
        }

        const bool headingTowardWater = a.cachedOverWater;
        const float distFromThreatSq = (a.anim.position - a.threatSourcePos).Length2DSq();
        const bool readyToLand = (a.flightTimer >= 2.2f)
            && (distFromThreatSq >= a.cachedStandoffDistSq)
            && !headingTowardWater
            && a.cachedGroundValid
            && a.cachedGroundNormalZ >= 0.65f;

        const float currentAlt = a.anim.position.z - a.cachedGroundZ;
        float targetPitch = 0.34f;
        if (readyToLand) {
            // Smooth landing flare as the bird nears sand/ground so it never nose-dives below terrain
            float flareT = ClampFloat(1.0f - (currentAlt / 2.6f), 0.0f, 1.0f);
            targetPitch = LerpFloat(-0.26f, -0.06f, flareT);
        }
        else if (headingTowardWater) {
            targetPitch = 0.08f;
        }
        else if (a.flightTimer > 1.25f) {
            targetPitch = 0.04f;
        }
        if (sepOverlap > 0.05f) {
            targetPitch += sepDir.z * sepOverlap * 0.22f;
        }
        a.anim.flightPitch = LerpFloat(a.anim.flightPitch, targetPitch, ClampFloat(dt * 3.8f, 0.0f, 1.0f));

        float turnAngle = (readyToLand ? 0.18f : 0.36f) * dt;
        float targetBank = readyToLand ? 0.10f : 0.22f;

        // Steer back toward dry inland origin whenever approaching or flying over water
        if (headingTowardWater) {
            Vec3 toInland = a.takeoffOriginPos - a.anim.position;
            toInland.z = 0.0f;
            if (toInland.Length2DSq() > 4.0f) {
                Vec3 inlandDir = toInland.Normalized();
                float crossZ = a.anim.forwardDir.x * inlandDir.y - a.anim.forwardDir.y * inlandDir.x;
                float turnSign = (crossZ >= 0.0f) ? 1.0f : -1.0f;
                float steerRate = (a.cachedOverWaterNow || a.cachedWaterAheadNear) ? 1.45f : 0.90f;
                turnAngle = turnSign * steerRate * dt;
                targetBank = turnSign * 0.30f;
            }
            else {
                turnAngle = 1.25f * dt;
                targetBank = 0.28f;
            }
        } else if (sepOverlap > 0.05f) {
            // Subtle flock separation steering so airborne birds maintain spacing
            float crossSep = a.anim.forwardDir.x * sepDir.y - a.anim.forwardDir.y * sepDir.x;
            float sepSign = (crossSep >= 0.0f) ? 1.0f : -1.0f;
            turnAngle += sepSign * (1.35f * sepOverlap) * dt;
            targetBank += sepSign * (0.20f * sepOverlap);
        }

        a.anim.forwardDir = RotateAroundAxisZ(a.anim.forwardDir, turnAngle).Normalized();
        a.anim.yaw = std::atan2(-a.anim.forwardDir.x, a.anim.forwardDir.y);
        a.anim.flightBank = LerpFloat(a.anim.flightBank, targetBank, ClampFloat(dt * 4.0f, 0.0f, 1.0f));

        a.anim.position.x += a.anim.forwardDir.x * a.anim.speed * dt;
        a.anim.position.y += a.anim.forwardDir.y * a.anim.speed * dt;
        const float fp = a.anim.flightPitch;
        const float sinPitch = fp * (1.0f - fp * fp * (1.0f / 6.0f));
        a.anim.position.z += a.anim.speed * sinPitch * dt;

        // Smoothly ramp minimum terrain clearance during takeoff (0.05m -> 2.0m over ~1.1s)
        // so birds lift off naturally from ground level without teleporting upward on frame 1
        if (!readyToLand && a.cachedGroundValid) {
            const float minClearance = ClampFloat(a.flightTimer * 1.85f, 0.05f, 2.0f);
            const float minCruiseZ = a.cachedGroundZ + minClearance;
            if (a.anim.position.z < minCruiseZ) {
                a.anim.position.z = minCruiseZ;
            }
        }

        if (readyToLand && (a.anim.position.z - a.cachedGroundZ) <= 0.45f) {
            GroundSample gs = BiomeDetector::SampleGround(a.anim.position.x, a.anim.position.y, a.anim.position.z + 1.0f, 0.0f);
            Vec3 rolloutPt = a.anim.position + a.anim.forwardDir * 3.5f;
            bool rolloutDry = !BiomeDetector::IsPointInWater(rolloutPt.x, rolloutPt.y, gs.valid ? gs.point.z : a.cachedGroundZ, nullptr);

            if (gs.valid && !gs.underwater
                && !BiomeDetector::IsPointInWater(gs.point.x, gs.point.y, gs.point.z, nullptr)
                && rolloutDry
                && gs.normal.z >= 0.65f) {
                if (a.anim.position.z <= gs.point.z + 0.14f) {
                    a.anim.position = gs.point;
                    a.anim.surfaceNormal = gs.normal;
                    a.lastSafeGroundPos = gs.point;
                    a.takeoffOriginPos = gs.point;
                    a.anim.isAirborne = false;
                    a.anim.flightPitch = 0.0f;
                    a.anim.flightBank = 0.0f;
                    a.anim.speed = 0.0f;
                    a.aiState = AnimalAIState::BirdForage;
                    a.idleSub = IdleSubBehavior::LookAround;
                    a.stateTimer = 1.5f + NextRand01() * 2.0f;
                    a.fleeCalmCooldown = 2.5f;
                    a.landingGraceTimer = 0.55f;
                    if (a.proxyPed && IsProxyPedValid(a.proxyPed)) {
                        StabilizeProxyPedPhysics(a.proxyPed, true);
                        a.proxyPed->SetPosn(CVector(gs.point.x, gs.point.y, gs.point.z + kProxyPedPelvisOffsetZ));
                    }
                }
            }
            else if (gs.valid && a.anim.position.z < gs.point.z + 0.5f) {
                // Abort landing and climb smoothly if shoreline surf or steep slope is directly beneath
                a.anim.position.z = gs.point.z + 0.5f;
                a.anim.flightPitch = 0.18f;
            }
        }

        ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, false, 0.0f, 0.0f, 0.0f, false, dt);
        return;
    }

    a.anim.isAirborne = false;
    Vec3 U = a.anim.surfaceNormal.Normalized();

    // AI separation on ground: hop/walk apart if another bird or animal overlaps personal space
    if (sepOverlap > 0.15f) {
        Vec3 planeSep = ProjectOntoPlane(sepDir, U);
        if (a.anim.speed <= 0.02f && sepOverlap > 0.25f) {
            a.idleSub = IdleSubBehavior::LookAround;
            a.desiredForward = planeSep;
            a.anim.speed = desc.moveSpeedWalk;
            a.stateTimer = 0.75f + NextRand01() * 0.45f;
        } else if (a.anim.speed > 0.02f) {
            a.desiredForward = ProjectOntoPlane(Vec3::Lerp(a.desiredForward, planeSep, ClampFloat(sepOverlap * 0.85f, 0.0f, 0.90f)), U);
        }
    }

    a.stateTimer -= dt;
    if (a.stateTimer <= 0.0f) {
        if (a.idleSub == IdleSubBehavior::LowerNeck) {
            a.idleSub = IdleSubBehavior::LookAround;
            float ang = NextRand01() * kTwoPi;
            a.desiredForward = ProjectOntoPlane({ std::cos(ang), std::sin(ang), 0.0f }, a.anim.surfaceNormal);
            a.anim.speed = desc.moveSpeedWalk;
            a.stateTimer = 0.9f + NextRand01() * 1.5f;
        } else {
            a.idleSub = IdleSubBehavior::LowerNeck;
            a.anim.speed = 0.0f;
            a.stateTimer = 1.6f + NextRand01() * 2.8f;
        }
    }

    a.anim.forwardDir = Vec3::Lerp(a.anim.forwardDir, ProjectOntoPlane(a.desiredForward, U), ClampFloat(dt * 6.0f, 0.0f, 1.0f));
    a.anim.forwardDir = ProjectOntoPlane(a.anim.forwardDir, U);
    a.anim.yaw = std::atan2(-a.anim.forwardDir.x, a.anim.forwardDir.y);

    float effectiveBirdSpeed = a.anim.speed * (1.0f - ClampFloat(sepForwardBlock * 0.65f, 0.0f, 0.65f));
    if (effectiveBirdSpeed > 0.02f) {
        float nx = a.anim.position.x + a.anim.forwardDir.x * effectiveBirdSpeed * dt;
        float ny = a.anim.position.y + a.anim.forwardDir.y * effectiveBirdSpeed * dt;
        a.groundAccumDt += dt;
        float groundInterval = (a.lod == LogicLOD::Near) ? 0.035f : 0.09f;
        if (a.groundAccumDt >= groundInterval) {
            a.groundAccumDt = 0.0f;
            // Start probe from just above bird's back (topMargin = 0.0f) so birds can walk under bridges/roofs
            GroundSample gs = BiomeDetector::SampleGround(nx, ny, a.anim.position.z + a.cachedStepProbeTopZ, 0.0f);
            if (gs.valid && !gs.underwater
                && !BiomeDetector::IsPointInWater(gs.point.x, gs.point.y, gs.point.z, nullptr)
                && std::abs(gs.point.z - a.anim.position.z) < 0.45f) {
                a.anim.position = gs.point;
                a.anim.surfaceNormal = gs.normal;
                a.lastSafeGroundPos = gs.point;
                a.takeoffOriginPos = gs.point;
            } else {
                a.desiredForward = a.anim.forwardDir * -1.0f;
            }
        } else {
            a.anim.position.x = nx;
            a.anim.position.y = ny;
        }
    }

    float desiredPeck = (a.idleSub == IdleSubBehavior::LowerNeck) ? 1.0f : 0.0f;
    ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, a.hasLookTarget, desiredPeck, 0.0f, 0.0f, false, dt);
}

void AnimalManager::UpdateSingleAnimal(size_t selfIdx, AnimalEntity& a, float dt, const ModConfig& cfg) {
    const SpeciesDescriptor& desc = ProceduralMeshBuilder::GetDescriptor(a.species);

    const float stimulusInterval = (a.lod == LogicLOD::Near) ? 0.045f : ((a.lod == LogicLOD::Mid) ? 0.10f : 0.22f);
    const float obstacleInterval = (a.lod == LogicLOD::Near) ? 0.045f : 0.11f;
    const float groundInterval   = (a.lod == LogicLOD::Near) ? 0.025f : ((a.lod == LogicLOD::Mid) ? 0.075f : 0.16f);
    const float proxyInterval    = (a.lod == LogicLOD::Near) ? 0.025f : ((a.lod == LogicLOD::Mid) ? 0.075f : 0.16f);

    a.proxySyncAccumDt += dt;
    bool allowProxySync = (a.proxySyncAccumDt >= proxyInterval);
    if (allowProxySync) {
        a.proxySyncAccumDt = 0.0f;
    }

    SyncProxyPedAndDamage(a, desc, dt, allowProxySync, cfg);

    if (a.isDead) {
        a.anim.isAirborne = false;
        a.corpseTimer -= dt;

        if (a.corpseKnockActive) {
            a.corpseGroundPos.x += a.corpseKnockVel.x * dt;
            a.corpseGroundPos.y += a.corpseKnockVel.y * dt;
            a.corpseGroundPos.z += a.corpseKnockVel.z * dt;
            a.corpseKnockVel.z -= 14.5f * dt;

            const float dampX = 3.5f * dt;
            const float damping = 1.0f / (1.0f + dampX + 0.5f * dampX * dampX);
            a.corpseKnockVel.x *= damping;
            a.corpseKnockVel.y *= damping;

            bool settledOnSurface = false;
            GroundSample gs = BiomeDetector::SampleGround(
                a.corpseGroundPos.x, a.corpseGroundPos.y, a.corpseGroundPos.z + 1.0f, 0.0f);
            float waterZ = 0.0f;
            bool inWater = (gs.valid && gs.underwater)
                || BiomeDetector::IsPointInWater(a.corpseGroundPos.x, a.corpseGroundPos.y, a.corpseGroundPos.z, &waterZ);

            if (inWater && a.corpseGroundPos.z <= waterZ) {
                a.corpseGroundPos.z = waterZ;
                a.corpseGroundNormal = { 0.0f, 0.0f, 1.0f };
                a.corpseKnockVel = { 0.0f, 0.0f, 0.0f };
                settledOnSurface = true;
            }
            else if (gs.valid && !gs.underwater && a.corpseGroundPos.z <= gs.point.z) {
                a.corpseGroundPos.z = gs.point.z;
                a.corpseGroundNormal = gs.normal;
                a.corpseKnockVel.z = 0.0f;
                a.corpseKnockVel.x *= 0.35f;
                a.corpseKnockVel.y *= 0.35f;
                settledOnSurface = true;
            }

            float horizSq = a.corpseKnockVel.x * a.corpseKnockVel.x + a.corpseKnockVel.y * a.corpseKnockVel.y;
            if (settledOnSurface && horizSq < 0.002f) {
                a.corpseKnockActive = false;
            }
        }

        a.anim.surfaceNormal = a.corpseGroundNormal;
        a.anim.position = a.corpseGroundPos + a.corpseGroundNormal * a.cachedCorpseSideLift;

        ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, false, 0.0f, 0.0f, 0.0f, true, dt);
        return;
    }

    if (a.alertTimer > 0.0f) a.alertTimer = std::max(0.0f, a.alertTimer - dt);
    if (a.fleeCalmCooldown > 0.0f) a.fleeCalmCooldown = std::max(0.0f, a.fleeCalmCooldown - dt);
    if (a.wallClimbCooldown > 0.0f) a.wallClimbCooldown = std::max(0.0f, a.wallClimbCooldown - dt);
    if (a.unstuckBoostTimer > 0.0f) a.unstuckBoostTimer = std::max(0.0f, a.unstuckBoostTimer - dt);
    if (a.obstacleAvoidTimer > 0.0f) a.obstacleAvoidTimer = std::max(0.0f, a.obstacleAvoidTimer - dt);
    if (a.turnCommitTimer > 0.0f) {
        a.turnCommitTimer = std::max(0.0f, a.turnCommitTimer - dt);
        if (a.turnCommitTimer <= 0.0f) {
            a.committedTurnSign = 0;
        }
    }

    a.stimulusAccumDt += dt;
    if (a.stimulusAccumDt >= stimulusInterval) {
        a.stimulusAccumDt = 0.0f;
        EvaluateStimuliForAnimal(a, desc);
    }

    if (desc.isAvian) {
        UpdateBirdAnimal(selfIdx, a, desc, dt);
        return;
    }

    if (a.aiState == AnimalAIState::WallClimb) {
        UpdateWallClimbingAnimal(a, desc, dt);
        return;
    }

    // Standoff distance check: stop fleeing once safely clear of the threat
    if (a.aiState == AnimalAIState::Flee) {
        float distFromThreatSq = (a.anim.position - a.threatSourcePos).Length2DSq();
        if (distFromThreatSq >= a.cachedStandoffDistSq) {
            a.aiState = AnimalAIState::Wander;
            a.stateTimer = 3.0f + NextRand01() * 3.5f;
            a.fleeCalmCooldown = 2.2f;
        }
    }

    a.stateTimer -= dt;
    if (a.stateTimer <= 0.0f) {
        if (a.aiState == AnimalAIState::Flee) {
            a.aiState = AnimalAIState::Wander;
            a.stateTimer = 3.0f + NextRand01() * 4.5f;
            a.fleeCalmCooldown = 2.0f;
        } else if (a.aiState == AnimalAIState::EvadeVehicle || a.aiState == AnimalAIState::ApproachFriendly) {
            a.aiState = AnimalAIState::Wander;
            a.stateTimer = 3.0f + NextRand01() * 4.5f;
        } else if (a.aiState == AnimalAIState::Wander) {
            if (NextRand01() < 0.42f) {
                a.aiState = AnimalAIState::Idle;
                a.stateTimer = 4.5f + NextRand01() * 7.5f;
                float roll = NextRand01();
                if (roll < 0.35f) a.idleSub = IdleSubBehavior::LookAround;
                else if (roll < 0.68f) a.idleSub = IdleSubBehavior::LowerNeck;
                else if (roll < 0.86f) a.idleSub = IdleSubBehavior::RestLieDown;
                else a.idleSub = IdleSubBehavior::Sleep;
                a.idleSubTimer = 1.8f + NextRand01() * 2.2f;
            } else {
                float turn = (NextRand01() - 0.5f) * 2.4f;
                a.desiredForward = ProjectOntoPlane(RotateAroundAxisZ(a.anim.forwardDir, turn), a.anim.surfaceNormal);
                a.stateTimer = 3.0f + NextRand01() * 5.0f;
            }
        } else {
            a.aiState = AnimalAIState::Wander;
            float ang = NextRand01() * kTwoPi;
            a.desiredForward = ProjectOntoPlane({ std::cos(ang), std::sin(ang), 0.0f }, a.anim.surfaceNormal);
            a.stateTimer = 3.5f + NextRand01() * 5.0f;
        }
    }

    if (!desc.canClimbWalls && a.lod != LogicLOD::Far) {
        a.obstacleAccumDt += dt;
        if (a.obstacleAccumDt >= obstacleInterval) {
            float stepDt = a.obstacleAccumDt;
            a.obstacleAccumDt = 0.0f;
            SteerAroundObstacles(a, stepDt);
        }
    }

    // AI inter-animal separation (non-collider): steer/step apart so animals never overlap at the same spot
    Vec3 sepDir{ 0.0f, 0.0f, 0.0f };
    float sepOverlap = 0.0f;
    float sepForwardBlock = 0.0f;
    ComputeAnimalSeparation(selfIdx, a, false, sepDir, sepOverlap, sepForwardBlock);

    Vec3 U = a.anim.surfaceNormal.Normalized();
    if (sepOverlap > 0.08f) {
        Vec3 planeSep = ProjectOntoPlane(sepDir, U);
        if (a.aiState == AnimalAIState::Idle && sepOverlap > 0.25f) {
            // Wake up / step aside if idling or resting on top of another animal
            a.aiState = AnimalAIState::Wander;
            a.stateTimer = 1.15f + NextRand01() * 0.75f;
            a.desiredForward = planeSep;
        } else if (a.aiState != AnimalAIState::Idle && a.obstacleAvoidTimer <= 0.0f) {
            float blendWeight = ClampFloat(sepOverlap * 0.85f, 0.12f, 0.92f);
            a.desiredForward = ProjectOntoPlane(Vec3::Lerp(a.desiredForward, planeSep, blendWeight), U);
        }
    }

    float desiredNeckLower = 0.0f;
    float desiredRest = 0.0f;
    float desiredSleep = 0.0f;

    if (a.aiState == AnimalAIState::Idle) {
        a.idleSubTimer -= dt;
        if (a.idleSubTimer <= 0.0f) {
            a.idleSubTimer = 1.6f + NextRand01() * 2.6f;
            a.anim.idleWanderLookYaw = (NextRand01() - 0.5f) * 1.4f;
            a.anim.idleWanderLookPitch = (NextRand01() - 0.5f) * 0.45f;
        }

        if (a.alertTimer <= 0.0f) {
            if (a.idleSub == IdleSubBehavior::LowerNeck) {
                desiredNeckLower = 1.0f;
            } else if (a.idleSub == IdleSubBehavior::RestLieDown) {
                desiredRest = 1.0f;
            } else if (a.idleSub == IdleSubBehavior::Sleep) {
                desiredRest = 1.0f;
                desiredSleep = 1.0f;
            }
        }
    } else {
        a.anim.idleWanderLookYaw = 0.0f;
        a.anim.idleWanderLookPitch = 0.0f;
    }

    float desiredSpeed = 0.0f;
    float turnRate = 2.8f;
    if (a.aiState == AnimalAIState::Wander) {
        desiredSpeed = desc.moveSpeedWalk;
        turnRate = 2.6f;
    } else if (a.aiState == AnimalAIState::ApproachFriendly) {
        desiredSpeed = desc.moveSpeedWalk * 1.15f;
        turnRate = 3.8f;
    } else if (a.aiState == AnimalAIState::EvadeVehicle) {
        desiredSpeed = desc.moveSpeedWalk * 1.45f;
        turnRate = 6.0f;
    } else if (a.aiState == AnimalAIState::Flee) {
        desiredSpeed = desc.moveSpeedRun;
        turnRate = 5.6f;
    }

    if (sepForwardBlock > 0.05f && desiredSpeed > 0.0f) {
        // Yield slightly while turning around a neighbor directly in front
        desiredSpeed *= (1.0f - ClampFloat(sepForwardBlock * 0.65f, 0.0f, 0.65f));
        turnRate *= 1.45f;
    }

    if (a.unstuckBoostTimer > 0.0f || a.obstacleAvoidTimer > 0.0f) {
        turnRate *= 1.85f;
    }

    Vec3 prevF = a.anim.forwardDir;
    a.anim.forwardDir = Vec3::Lerp(a.anim.forwardDir, ProjectOntoPlane(a.desiredForward, U), ClampFloat(dt * turnRate, 0.0f, 1.0f));
    a.anim.forwardDir = ProjectOntoPlane(a.anim.forwardDir, U);

    Vec3 right = Vec3::Cross(prevF, U);
    float signedTurn = Vec3::Dot(a.anim.forwardDir - prevF, right);
    a.anim.angularVel = signedTurn / (dt > 1e-4f ? dt : 0.016f);
    a.anim.yaw = std::atan2(-a.anim.forwardDir.x, a.anim.forwardDir.y);

    if (a.anim.restBlend > 0.25f) {
        desiredSpeed = 0.0f;
    }
    a.anim.speed = LerpFloat(a.anim.speed, desiredSpeed, ClampFloat(dt * 4.5f, 0.0f, 1.0f));

    if (a.anim.speed > 0.01f) {
        float nextX = a.anim.position.x + a.anim.forwardDir.x * a.anim.speed * dt;
        float nextY = a.anim.position.y + a.anim.forwardDir.y * a.anim.speed * dt;

        a.groundAccumDt += dt;
        if (a.groundAccumDt >= groundInterval) {
            float stepDt = a.groundAccumDt;
            a.groundAccumDt = 0.0f;

            // Submerged failsafe: if knocked into water by a vehicle or explosion, steer back to last dry ground or despawn
            if (BiomeDetector::IsPointInWater(a.anim.position.x, a.anim.position.y, a.anim.position.z, nullptr)) {
                a.submergedTimer += stepDt;
                if (a.submergedTimer >= 2.5f) {
                    // Handled gracefully via fade-out in Update()
                    return;
                }
                Vec3 toSafe = a.lastSafeGroundPos - a.anim.position;
                toSafe.z = 0.0f;
                if (toSafe.Length2DSq() > 0.25f) {
                    a.desiredForward = ProjectOntoPlane(toSafe.Normalized(), U);
                    a.obstacleAvoidTimer = 0.45f;
                }
            } else {
                a.submergedTimer = 0.0f;
            }

            if (desc.canClimbWalls && a.lod != LogicLOD::Far && a.wallClimbCooldown <= 0.0f) {
                Vec3 chestStart = a.anim.position + U * (a.cachedProbeOriginZ * 1.35f);
                Vec3 chestEnd = chestStart + a.anim.forwardDir * 0.65f;
                GroundSample wallHit = BiomeDetector::SampleLineSegment(chestStart, chestEnd);
                if (wallHit.valid && !wallHit.underwater && std::abs(wallHit.normal.z) < 0.55f) {
                    a.lastSafeGroundPos = a.anim.position;
                    a.aiState = AnimalAIState::WallClimb;
                    a.anim.position = wallHit.point + wallHit.normal * 0.012f;
                    a.anim.surfaceNormal = wallHit.normal.Normalized();
                    Vec3 climbUp = ProjectOntoPlane({ 0.0f, 0.0f, 1.0f }, a.anim.surfaceNormal);
                    a.desiredForward = (climbUp.LengthSq() > 1e-4f) ? climbUp.Normalized() : Vec3{ 0.0f, 0.0f, 1.0f };
                    a.anim.forwardDir = a.desiredForward;
                    a.stateTimer = 2.5f + NextRand01() * 3.5f;
                    ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, a.hasLookTarget, 0.0f, 0.0f, 0.0f, false, dt);
                    return;
                }
            }

            // Ceiling-aware ground probe: starts at animal back height (topMargin = 0.0f) so tunnels,
            // highway underpasses, bridges, and open-roofed buildings never register their roof as a wall
            float stepTopZ = a.anim.position.z + a.cachedStepProbeTopZ;
            GroundSample gs = BiomeDetector::SampleGround(nextX, nextY, stepTopZ, 0.0f);
            float deltaZ = gs.valid ? (gs.point.z - a.anim.position.z) : 0.0f;
            bool stepDry = gs.valid && !gs.underwater && !BiomeDetector::IsPointInWater(gs.point.x, gs.point.y, gs.point.z, nullptr);

            if (stepDry && deltaZ <= a.cachedMaxStepUp && deltaZ >= -a.cachedMaxDropDown && gs.normal.z >= 0.62f) {
                a.anim.position = gs.point;
                a.anim.surfaceNormal = Vec3::Lerp(a.anim.surfaceNormal, gs.normal, 0.35f).Normalized();
                a.anim.forwardDir = ProjectOntoPlane(a.anim.forwardDir, a.anim.surfaceNormal);
                a.lastSafeGroundPos = gs.point;
            }
            else {
                // Geckos do not fear drop-offs: probe inward below the ledge/cliff lip to latch on and climb down
                if (desc.canClimbWalls && a.lod != LogicLOD::Far && a.wallClimbCooldown <= 0.0f) {
                    const bool dropIntoWater = gs.valid
                        && (gs.underwater || BiomeDetector::IsPointInWater(gs.point.x, gs.point.y, gs.point.z, nullptr));
                    if (!dropIntoWater) {
                        const float lipOffsets[2] = { 0.28f, 0.65f };
                        for (int p = 0; p < 2; ++p) {
                            const float probeZ = a.anim.position.z - lipOffsets[p];
                            Vec3 outPt{ nextX + a.anim.forwardDir.x * 0.15f, nextY + a.anim.forwardDir.y * 0.15f, probeZ };
                            Vec3 inPt{ a.anim.position.x - a.anim.forwardDir.x * 0.45f, a.anim.position.y - a.anim.forwardDir.y * 0.45f, probeZ };
                            GroundSample cliffHit = BiomeDetector::SampleLineSegment(outPt, inPt);
                            if (cliffHit.valid && !cliffHit.underwater && std::abs(cliffHit.normal.z) < 0.55f) {
                                a.lastSafeGroundPos = a.anim.position;
                                a.aiState = AnimalAIState::WallClimb;
                                a.anim.position = cliffHit.point + cliffHit.normal * 0.012f;
                                a.anim.surfaceNormal = cliffHit.normal.Normalized();
                                Vec3 climbDown = ProjectOntoPlane({ 0.0f, 0.0f, -1.0f }, a.anim.surfaceNormal);
                                a.desiredForward = (climbDown.LengthSq() > 1e-4f) ? climbDown.Normalized() : Vec3{ 0.0f, 0.0f, -1.0f };
                                a.anim.forwardDir = a.desiredForward;
                                a.stateTimer = 3.0f + NextRand01() * 3.0f;
                                ProceduralAnimator::StepAnimation(a.anim, desc, a.lookTargetPos, a.hasLookTarget, 0.0f, 0.0f, 0.0f, false, dt);
                                return;
                            }
                        }
                    }
                }

                // Probe both left and right open dry ground with sticky turn commitment
                Vec3 leftProbe = ProjectOntoPlane(RotateAroundAxisZ(a.anim.forwardDir, 1.35f), U);
                Vec3 rightProbe = ProjectOntoPlane(RotateAroundAxisZ(a.anim.forwardDir, -1.35f), U);

                auto isSideDryAndWalkable = [&](const Vec3& sideDir) -> bool {
                    GroundSample sideGs = BiomeDetector::SampleGround(
                        a.anim.position.x + sideDir.x * 0.85f,
                        a.anim.position.y + sideDir.y * 0.85f,
                        stepTopZ,
                        0.0f
                    );
                    if (!sideGs.valid || sideGs.underwater || sideGs.normal.z < 0.62f) return false;
                    if (BiomeDetector::IsPointInWater(sideGs.point.x, sideGs.point.y, sideGs.point.z, nullptr)) return false;
                    float dz = sideGs.point.z - a.anim.position.z;
                    return (dz <= a.cachedMaxStepUp) && (dz >= -a.cachedMaxDropDown);
                };

                bool leftOk = isSideDryAndWalkable(leftProbe);
                bool rightOk = isSideDryAndWalkable(rightProbe);

                Vec3 escapeDir = leftProbe;
                if (leftOk && rightOk) {
                    int8_t turnSign = (a.committedTurnSign != 0 && a.turnCommitTimer > 0.0f) ? a.committedTurnSign : 1;
                    a.committedTurnSign = turnSign;
                    a.turnCommitTimer = 0.55f;
                    escapeDir = (turnSign > 0) ? leftProbe : rightProbe;
                } else if (leftOk) {
                    a.committedTurnSign = 1;
                    a.turnCommitTimer = 0.55f;
                    escapeDir = leftProbe;
                } else if (rightOk) {
                    a.committedTurnSign = -1;
                    a.turnCommitTimer = 0.55f;
                    escapeDir = rightProbe;
                } else {
                    Vec3 toSafe = a.lastSafeGroundPos - a.anim.position;
                    toSafe.z = 0.0f;
                    escapeDir = (toSafe.Length2DSq() > 0.25f)
                        ? ProjectOntoPlane(toSafe.Normalized(), U)
                        : ProjectOntoPlane(a.anim.forwardDir * -1.0f, U);
                }

                a.desiredForward = escapeDir;
                a.obstacleAvoidTimer = 0.48f;
                a.unstuckBoostTimer = 0.55f;
                a.anim.speed *= 0.45f;
            }
        } else {
            a.anim.position.x = nextX;
            a.anim.position.y = nextY;
        }
    }

    if (a.lod == LogicLOD::Near && !desc.isSerpentine) {
        a.ikAccumDt += dt;
        if (a.ikAccumDt >= 0.045f) {
            a.ikAccumDt = 0.0f;
            SampleAnimalFeetIK(a);
        }
    }
    else {
        float ikDecay = ClampFloat(dt * 6.0f, 0.0f, 1.0f);
        for (int i = 0; i < 4; ++i) {
            a.anim.footGroundOffsetZ[i] = LerpFloat(a.anim.footGroundOffsetZ[i], 0.0f, ikDecay);
        }
    }

    ProceduralAnimator::StepAnimation(
        a.anim, desc, a.lookTargetPos, a.hasLookTarget,
        desiredNeckLower, desiredRest, desiredSleep, false, dt
    );
}

void AnimalManager::TryBiomeAutoSpawn(
    const Vec3& playerPos,
    const Vec3& playerTravelDir,
    float playerSpeed2D,
    bool isPlayerInVehicle,
    const ModConfig& cfg) {

    if (*reinterpret_cast<int*>(0xB72914) != 0 || playerPos.z > 900.0f) {
        return;
    }

    const float refZ = hasCachedPlayerRefZ_ ? cachedPlayerRefZ_ : playerPos.z;
    const bool useForwardSector = isPlayerInVehicle || (playerSpeed2D > 4.5f);
    const float travelAngle = std::atan2(-playerTravelDir.x, playerTravelDir.y);
    const bool playerInWater = BiomeDetector::IsPointInWater(playerPos.x, playerPos.y, playerPos.z - 0.85f, nullptr);

    // Enforce configured [50m, 135m] annular ring around player (with 150m despawn buffer)
    const float ringMin = std::max(cfg.spawnRadiusMin, 50.0f);
    const float ringMax = std::max(cfg.spawnRadiusMax, ringMin + 25.0f);
    const float ringMinSq = ringMin * ringMin;
    const float ringMaxSq = ringMax * ringMax;

    const int maxAttempts = useForwardSector ? 10 : 8;
    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        float angle = useForwardSector
            ? (travelAngle + (NextRand01() - 0.5f) * 2.72f)
            : (NextRand01() * kTwoPi);

        // Uniform area distribution across the annulus
        float radius = std::sqrt(LerpFloat(ringMinSq, ringMaxSq, NextRand01()));
        float candX = playerPos.x - std::sin(angle) * radius;
        float candY = playerPos.y + std::cos(angle) * radius;

        // Start vertical probe at refZ + 10.5m (topMargin = 0.0f) so high building roofs are skipped
        // while ground, bridges, and underpasses within +/- 10m of player elevation remain reachable
        GroundSample gs = BiomeDetector::SampleGround(candX, candY, refZ + kMaxSpawnElevationDelta + 0.5f, 0.0f);
        if (!gs.valid) continue;

        float distSq = (gs.point - playerPos).Length2DSq();
        if (distSq < ringMinSq || distSq > ringMaxSq) continue;

        // Enforce +/- 10m vertical spawn band relative to cached player reference elevation
        if (std::abs(gs.point.z - refZ) > kMaxSpawnElevationDelta) {
            continue;
        }

        BiomeType localBiome = BiomeDetector::ClassifyLocation(gs.point, gs.surfaceId);
        const int localBiomeMax = cfg.GetEffectiveMaxAnimals(localBiome);
        if (localBiomeMax <= 0 || static_cast<int>(activeCount_) >= localBiomeMax) {
            continue;
        }

        uint32_t seed = NextRand();
        SpeciesId chosen = BiomeDetector::PickSpeciesForBiome(localBiome, seed, cfg);
        if (chosen == SpeciesId::Count) {
            continue;
        }
        const SpeciesDescriptor& desc = ProceduralMeshBuilder::GetDescriptor(chosen);

        float waterZ = gs.point.z;
        bool candidateInWater = gs.underwater;
        if (candidateInWater) {
            BiomeDetector::IsPointInWater(gs.point.x, gs.point.y, gs.point.z, &waterZ);
        }

        if (desc.isAvian) {
            int flockSize = 3 + static_cast<int>(seed % 3u);
            if (candidateInWater) {
                // Allow high-flying coastal flocks near the shoreline only when player is on dry land,
                // steering their flight route and landing target back inland
                if (playerInWater || distSq > 115.0f * 115.0f) {
                    continue;
                }
                float surfaceZ = std::max(gs.point.z, waterZ);
                Vec3 skyPos{ gs.point.x, gs.point.y, surfaceZ + 12.0f + NextRand01() * 7.0f };
                if (BiomeDetector::IsPointInInteriorOrCovered(skyPos)) {
                    continue;
                }
                if (SpawnBirdFlockAt(chosen, skyPos, flockSize, cfg, true, playerPos, localBiome) > 0) {
                    return;
                }
            }
            else {
                if (!BiomeDetector::IsValidNaturalSpawnPoint(gs, localBiome, true)) {
                    continue;
                }
                if (SpawnBirdFlockAt(chosen, gs.point, flockSize, cfg, false, Vec3{ 0.0f, 0.0f, 0.0f }, localBiome) > 0) {
                    return;
                }
            }
            continue;
        }

        // Land animals: strictly reject water, shoreline edges, covered interiors, and steep cliffs
        if (candidateInWater || !BiomeDetector::IsValidNaturalSpawnPoint(gs, localBiome, false)) {
            continue;
        }

        // Verify vertical headroom above spawn point so animals don't spawn inside tight crawlspaces
        GroundSample headroom = BiomeDetector::SampleLineSegment(
            { gs.point.x, gs.point.y, gs.point.z + 0.15f },
            { gs.point.x, gs.point.y, gs.point.z + 1.05f }
        );
        if (headroom.valid) continue;

        bool obstructed = false;
        for (size_t i = 0; i < vehStimuli_.Size(); ++i) {
            if ((vehStimuli_[i].pos - gs.point).Length2DSq() < 5.0f * 5.0f) {
                obstructed = true;
                break;
            }
        }
        if (obstructed) continue;

        float scale = 0.88f + NextRand01() * 0.24f;
        float yaw = NextRand01() * kTwoPi;
        if (SpawnAnimalAt(chosen, gs.point, yaw, seed, scale, cfg, 0, false, localBiome)) {
            return;
        }
    }
}

void AnimalManager::MaybeCompactPool(float dt) {
    if (deadSlotCount_ == 0) {
        poolCompactCooldown_ = 0.0f;
        return;
    }

    poolCompactCooldown_ += dt;
    bool thresholdHit = (deadSlotCount_ * 3 >= pool_.size()) && (pool_.size() > 32);
    bool intervalHit = (poolCompactCooldown_ >= 3.0f);
    if (!thresholdHit && !intervalHit) return;

    poolCompactCooldown_ = 0.0f;
    size_t writeIdx = 0;
    for (size_t readIdx = 0; readIdx < pool_.size(); ++readIdx) {
        if (pool_[readIdx].active) {
            if (writeIdx != readIdx) {
                pool_[writeIdx] = pool_[readIdx];
                pool_[readIdx].proxyPed = nullptr;
                pool_[readIdx].active = false;
            }
            writeIdx++;
        }
    }
    pool_.resize(writeIdx);
    deadSlotCount_ = 0;
}

} // namespace tf
