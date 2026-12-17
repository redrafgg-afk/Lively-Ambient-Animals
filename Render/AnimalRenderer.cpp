#include "AnimalRenderer.h"
#include "AnimalLightTracker.h"
#include "RenderWare.h"
#include "CTimeCycle.h"
#include "CCamera.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#ifdef _MSC_VER
#include <intrin.h>
#pragma intrinsic(_BitScanForward)
#endif

namespace tf {

namespace {

constexpr size_t kMaxVisibleAnimals = 256;

struct VisibleAnimalCand {
    size_t poolIndex;
    float distSq;
};

inline uint32_t CountTrailingZeros32(uint32_t mask) {
#ifdef _MSC_VER
    unsigned long idx = 0;
    _BitScanForward(&idx, mask);
    return static_cast<uint32_t>(idx);
#else
    return static_cast<uint32_t>(__builtin_ctz(mask));
#endif
}

// Smooth C1 window [0..1] with zero value and zero derivative at u = 0 (prevents hard light cutoff edges)
inline float SmoothWindow01(float u) {
    float c = ClampFloat(u, 0.0f, 1.0f);
    return c * c * (3.0f - 2.0f * c);
}

// Evaluates vehicle headlights, taillights, siren strobes & world 2DFX/streetlights at a 3D sample point
inline void AccumulateDynamicLightsAtPoint(
    const Vec3& samplePos,
    uint32_t vehMask,
    uint32_t worldMask,
    float darknessFactor,
    float& ioR,
    float& ioG,
    float& ioB
) {
    // 1. Directional vehicle headlights, taillights, brake lights & emergency siren strobes
    if (vehMask != 0u) {
        uint32_t mask = vehMask;
        while (mask != 0u) {
            uint32_t idx = CountTrailingZeros32(mask);
            mask &= (mask - 1u);

            const TrackedVehicleLight& vl = AnimalLightTracker::aVehicleLights[idx];
            if (vl.outerWeight <= 0.001f) continue;

            // Standard headlights/taillights follow GTA SA engine lamp state directly (dayVisibility = 1.0);
            // emergency strobes remain visible by day and intensify smoothly at night
            float stateWeight = vl.dayVisibility + (1.0f - vl.dayVisibility) * darknessFactor;
            if (stateWeight <= 0.01f) continue;

            float dx = samplePos.x - vl.pos.x;
            float dy = samplePos.y - vl.pos.y;
            float dz = samplePos.z - vl.pos.z;
            float vlDistSq = dx * dx + dy * dy + dz * dz;
            if (vlDistSq >= vl.rangeSq || vlDistSq < 0.04f) continue;

            float u = 1.0f - (vlDistSq * vl.invRangeSq);
            float window = SmoothWindow01(u);

            if (vl.sirenMode != 0) {
                // Smooth inverse-square + C1 window falloff with near-vehicle hotspot core
                float invSqFalloff = 1.0f / (1.0f + 0.065f * vlDistSq);
                float coreBoost = 1.0f + 0.65f * (u * u * u * u);
                float distAtten = window * invSqFalloff * coreBoost;

                float lightBoost = vl.outerWeight * distAtten * stateWeight;
                ioR += vl.r * lightBoost;
                ioG += vl.g * lightBoost;
                ioB += vl.b * lightBoost;
            }
            else if (vl.outerCos <= -0.99f) {
                float distAtten = window / (1.0f + 0.050f * vlDistSq);
                float lightBoost = vl.outerWeight * distAtten * stateWeight;
                ioR += vl.r * lightBoost;
                ioG += vl.g * lightBoost;
                ioB += vl.b * lightBoost;
            }
            else {
                // Smooth windowed inverse-square falloff for headlights & taillights
                float invSqFalloff = 1.0f / (1.0f + (vl.isRear ? 0.075f : 0.042f) * vlDistSq);
                float distAtten = window * invSqFalloff;

                float rawDot = dx * vl.dir.x + dy * vl.dir.y + dz * vl.dir.z;

                // Subtle near-bumper scatter (< 3.2m in front) so animals between twin cones stay softly lit
                if (!vl.isRear && rawDot > 0.0f && vlDistSq < 10.24f) {
                    float nearFrac = 1.0f - (vlDistSq * (1.0f / 10.24f));
                    float spillBoost = vl.outerWeight * 0.24f * (nearFrac * nearFrac) * stateWeight;
                    ioR += vl.r * spillBoost;
                    ioG += vl.g * spillBoost;
                    ioB += vl.b * spillBoost;
                }

                if (vl.outerCos >= 0.0f) {
                    if (rawDot <= 0.0f || (rawDot * rawDot) <= (vl.outerCosSqSigned * vlDistSq)) {
                        continue;
                    }
                }

                float invDist = 1.0f / std::sqrt(vlDistSq);
                float dot = rawDot * invDist;
                if (dot > vl.outerCos) {
                    float outerCone = SmoothWindow01((dot - vl.outerCos) * vl.invOuterSpan);

                    float innerCone = 0.0f;
                    if (dot > vl.innerCos) {
                        float tIn = ClampFloat((dot - vl.innerCos) * vl.invInnerSpan, 0.0f, 1.0f);
                        innerCone = tIn * tIn;
                    }

                    float lightBoost = (outerCone * vl.outerWeight + innerCone * vl.innerWeight) * distAtten * stateWeight;
                    ioR += vl.r * lightBoost;
                    ioG += vl.g * lightBoost;
                    ioB += vl.b * lightBoost;
                }
            }
        }
    }

    // 2. Streetlights, traffic lights, 2DFX point lights & mod-placed light objects
    if (worldMask != 0u) {
        uint32_t mask = worldMask;
        while (mask != 0u) {
            uint32_t idx = CountTrailingZeros32(mask);
            mask &= (mask - 1u);

            const TrackedWorldLight& wl = AnimalLightTracker::aWorldLights[idx];
            float dx = samplePos.x - wl.pos.x;
            float dy = samplePos.y - wl.pos.y;
            float dz = samplePos.z - wl.pos.z;
            float wlDistSq = dx * dx + dy * dy + dz * dz;
            if (wlDistSq >= wl.radiusSq || wlDistSq < 0.04f) continue;

            float u = 1.0f - (wlDistSq * wl.invRadiusSq);
            // C1 smooth window combined with inverse-square radial decay for natural pool falloff
            float distAtten = SmoothWindow01(u) / (1.0f + 0.026f * wlDistSq);
            float verticalCone = 0.88f;

            if (!wl.isOmni) {
                // Streetlamp coronas sit high on poles; smoothly attenuate upward spill above the bulb
                if (dz > 2.2f) {
                    continue;
                }
                float invDist = 1.0f / std::sqrt(wlDistSq);
                float downDot = -dz * invDist;
                verticalCone = 0.28f + 0.72f * ClampFloat((downDot + 0.15f) * (1.0f / 1.15f), 0.0f, 1.0f);
            }

            float worldBoost = wl.intensity * distAtten * verticalCone * 0.82f;
            ioR += wl.r * worldBoost;
            ioG += wl.g * worldBoost;
            ioB += wl.b * worldBoost;
        }
    }
}

inline uint32_t ComputeAnimalLitDiffuse(
    const Vec3& animalPos,
    const Vec3& surfaceNormal,
    float bodyTopOffsetZ,
    bool isAirborne,
    bool isNearLod,
    bool evalLocalLights,
    const Vec3& playerRefPos,
    const Vec3& ambientBase,
    const Vec3& sunDir,
    const Vec3& sunColor,
    float darknessFactor,
    float fadeAlpha
) {
    float ndotl = 0.84f;
    if (!isAirborne) {
        float rawDot = Vec3::Dot(surfaceNormal, sunDir);
        ndotl = 0.54f + 0.46f * (std::max)(rawDot, -rawDot * 0.35f);
    }

    float r = ambientBase.x + sunColor.x * ndotl;
    float g = ambientBase.y + sunColor.y * ndotl;
    float b = ambientBase.z + sunColor.z * ndotl;

    if (evalLocalLights) {
        uint32_t vehMask = 0u;
        uint32_t worldMask = 0u;
        AnimalLightTracker::QueryCellLightMasks(animalPos.x, animalPos.y, vehMask, worldMask);

        if (vehMask != 0u || worldMask != 0u) {
            if (isNearLod && bodyTopOffsetZ > 0.18f) {
                // Two-point vertical sampling (lower torso + upper back/shoulders) for realistic light wrap
                Vec3 lowerPt{ animalPos.x, animalPos.y, animalPos.z + 0.12f };
                Vec3 upperPt{ animalPos.x, animalPos.y, animalPos.z + bodyTopOffsetZ };

                float lowR = 0.0f, lowG = 0.0f, lowB = 0.0f;
                float topR = 0.0f, topG = 0.0f, topB = 0.0f;
                AccumulateDynamicLightsAtPoint(lowerPt, vehMask, worldMask, darknessFactor, lowR, lowG, lowB);
                AccumulateDynamicLightsAtPoint(upperPt, vehMask, worldMask, darknessFactor, topR, topG, topB);

                r += lowR * 0.45f + topR * 0.55f;
                g += lowG * 0.45f + topG * 0.55f;
                b += lowB * 0.45f + topB * 0.55f;
            }
            else {
                Vec3 midPt{ animalPos.x, animalPos.y, animalPos.z + bodyTopOffsetZ * 0.55f };
                AccumulateDynamicLightsAtPoint(midPt, vehMask, worldMask, darknessFactor, r, g, b);
            }
        }
    }

    // Subtle warm bounce near camera/player in dark conditions so wildlife stays legible in unlit wilderness
    if (darknessFactor > 0.05f && isNearLod) {
        constexpr float kNightBounceRadiusSq = 18.0f * 18.0f;
        constexpr float kInvNightBounceRadiusSq = 1.0f / kNightBounceRadiusSq;
        float dx = animalPos.x - playerRefPos.x;
        float dy = animalPos.y - playerRefPos.y;
        float distSq = dx * dx + dy * dy;
        if (distSq < kNightBounceRadiusSq) {
            float atten = SmoothWindow01(1.0f - distSq * kInvNightBounceRadiusSq) * 0.13f * darknessFactor;
            r += 0.95f * atten;
            g += 0.84f * atten;
            b += 0.65f * atten;
        }
    }

    uint32_t outR = static_cast<uint32_t>(ClampFloat(r * 255.0f, 16.0f, 255.0f));
    uint32_t outG = static_cast<uint32_t>(ClampFloat(g * 255.0f, 16.0f, 255.0f));
    uint32_t outB = static_cast<uint32_t>(ClampFloat(b * 255.0f, 16.0f, 255.0f));
    uint32_t outA = static_cast<uint32_t>(ClampFloat(fadeAlpha * 255.0f, 0.0f, 255.0f));
    return (outA << 24) | (outR << 16) | (outG << 8) | outB;
}

void FlushAnimalBatch(
    std::vector<AnimalVertex>& batchVertices,
    std::vector<uint16_t>& batchIndices
) {
    if (batchVertices.empty() || batchIndices.empty()) return;

    uint32_t vertCount = static_cast<uint32_t>(batchVertices.size());
    uint32_t idxCount = static_cast<uint32_t>(batchIndices.size());

    RwIm3DVertex* imVerts = reinterpret_cast<RwIm3DVertex*>(batchVertices.data());
    RwImVertexIndex* imIndices = reinterpret_cast<RwImVertexIndex*>(batchIndices.data());

    if (RwIm3DTransform(imVerts, static_cast<RwUInt32>(vertCount), nullptr, rwIM3D_VERTEXXYZ | rwIM3D_VERTEXUV | rwIM3D_VERTEXRGBA)) {
        RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, imIndices, static_cast<RwInt32>(idxCount));
        RwIm3DEnd();
    }

    batchVertices.clear();
    batchIndices.clear();
}

} // namespace

AnimalRenderer::~AnimalRenderer() {
    Release();
}

void AnimalRenderer::Init() {
    batchVertices_.reserve(kMaxBatchVertices);
    batchIndices_.reserve(kMaxBatchIndices);
    atlas_.StartAsyncGeneration();
}

void AnimalRenderer::Release() {
    atlas_.Release();
    batchVertices_.clear();
    batchIndices_.clear();
}

void AnimalRenderer::Render(const AnimalManager& manager, float maxRenderDist) {
    AnimalLightTracker::EnsureReadyForFrame();

    atlas_.UpdateMainThread();
    RwRaster* atlasRaster = atlas_.GetRaster();
    if (!atlas_.IsReady() || !atlasRaster) return;

    batchVertices_.clear();
    batchIndices_.clear();

    const auto& pool = manager.GetPool();
    if (pool.empty()) return;

    // Extract active RwCamera frustum & basis so culling matches dynamic FOV, widescreen, and steep camera angles
    Vec3 camPos{ 0.0f, 0.0f, 0.0f };
    Vec3 camRight{ 1.0f, 0.0f, 0.0f };
    Vec3 camUp{ 0.0f, 0.0f, 1.0f };
    Vec3 camFwd{ 0.0f, 1.0f, 0.0f };
    float tanHalfFovX = 1.35f;
    float tanHalfFovY = 1.05f;
    float rwFarClip = 300.0f;

    RwCamera* rwCam = RwCameraGetCurrentCamera();
    RwFrame* camFrame = rwCam ? RwCameraGetFrame(rwCam) : nullptr;
    if (rwCam && camFrame) {
        const RwMatrix* ltm = RwFrameGetLTM(camFrame);
        camPos   = Vec3{ ltm->pos.x,   ltm->pos.y,   ltm->pos.z };
        camRight = Vec3{ ltm->right.x, ltm->right.y, ltm->right.z };
        camUp    = Vec3{ ltm->up.x,    ltm->up.y,    ltm->up.z };
        camFwd   = Vec3{ ltm->at.x,    ltm->at.y,    ltm->at.z };

        if (rwCam->viewWindow.x > 0.1f) tanHalfFovX = rwCam->viewWindow.x;
        if (rwCam->viewWindow.y > 0.1f) tanHalfFovY = rwCam->viewWindow.y;
        if (rwCam->farPlane > 40.0f)    rwFarClip   = rwCam->farPlane;
    }
    else {
        CVector camPosRw = TheCamera.GetPosition();
        camPos = Vec3{ camPosRw.x, camPosRw.y, camPosRw.z };
        CVector camRightRw = TheCamera.m_mCameraMatrix.right;
        camRight = Vec3{ camRightRw.x, camRightRw.y, camRightRw.z };
        CVector camUpRw = TheCamera.m_mCameraMatrix.up;
        camUp = Vec3{ camUpRw.x, camUpRw.y, camUpRw.z };
        CVector camFwdRw = TheCamera.m_mCameraMatrix.at;
        camFwd = Vec3{ camFwdRw.x, camFwdRw.y, camFwdRw.z };
    }

    // Generous guard-band multiplier (1.25x) + species bounding radius prevents edge/angle pop-out
    const float frustumSlopeX = tanHalfFovX * 1.25f;
    const float frustumSlopeY = tanHalfFovY * 1.25f;

    // Follow GTA SA CTimeCycle directly for ambient, sun, and scene darkness
    const float rawAmbR = CTimeCycle::m_CurrentColours.m_fAmbientRed;
    const float rawAmbG = CTimeCycle::m_CurrentColours.m_fAmbientGreen;
    const float rawAmbB = CTimeCycle::m_CurrentColours.m_fAmbientBlue;
    const float rawDirR = CTimeCycle::m_CurrentColours.m_fDirectionalRed;
    const float rawDirG = CTimeCycle::m_CurrentColours.m_fDirectionalGreen;
    const float rawDirB = CTimeCycle::m_CurrentColours.m_fDirectionalBlue;

    const float skyLuma = (rawAmbR + rawDirR) * 0.299f
        + (rawAmbG + rawDirG) * 0.587f
        + (rawAmbB + rawDirB) * 0.114f;
    const float darknessFactor = ClampFloat(1.0f - ((skyLuma - 0.22f) / 0.68f), 0.0f, 1.0f);

    const float minAmbientFloor = 0.14f + (1.0f - darknessFactor) * 0.18f;
    const Vec3 ambientBase{
        ClampFloat(rawAmbR * 1.45f, minAmbientFloor, 1.0f),
        ClampFloat(rawAmbG * 1.45f, minAmbientFloor, 1.0f),
        ClampFloat(rawAmbB * 1.45f, minAmbientFloor, 1.0f)
    };
    const Vec3 sunColor{
        ClampFloat(rawDirR * 1.15f, 0.0f, 1.0f),
        ClampFloat(rawDirG * 1.15f, 0.0f, 1.0f),
        ClampFloat(rawDirB * 1.15f, 0.0f, 1.0f)
    };

    Vec3 sunDir{ 0.0f, 0.0f, 1.0f };
    const int sunIdx = CTimeCycle::m_CurrentStoredValue;
    if (sunIdx >= 0 && sunIdx < 16) {
        const CVector& rawSun = CTimeCycle::m_VectorToSun[sunIdx];
        Vec3 s{ rawSun.x, rawSun.y, rawSun.z };
        if (s.LengthSq() > 1e-6f) {
            sunDir = s.Normalized();
        }
    }

    const float effectiveMaxDist = (maxRenderDist > 40.0f)
        ? (std::min)(maxRenderDist, rwFarClip + 25.0f)
        : 200.0f;
    const float maxRenderDistSq = effectiveMaxDist * effectiveMaxDist;
    const float distFadeStart = (std::max)(40.0f, effectiveMaxDist - 18.0f);
    const float distFadeStartSq = distFadeStart * distFadeStart;
    const float invDistFadeSpanSq = 1.0f / (std::max)(1.0f, maxRenderDistSq - distFadeStartSq);

    // 1. Collect frustum-visible animals into a stack buffer (zero heap allocation)
    std::array<VisibleAnimalCand, kMaxVisibleAnimals> visibleCands{};
    size_t visibleCount = 0;

    for (size_t i = 0; i < pool.size(); ++i) {
        const AnimalEntity& a = pool[i];
        if (!a.active || a.fadeAlpha <= 0.004f) continue;

        Vec3 toAnimal = a.anim.position - camPos;
        float distSq = toAnimal.LengthSq();
        if (distSq > maxRenderDistSq) continue;

        const SpeciesDescriptor& desc = ProceduralMeshBuilder::GetDescriptor(a.species);
        const float boundRadius = (std::max)(desc.bodyLength, desc.shoulderHeight) * a.anim.scale * 1.15f + 1.5f;

        const float forwardDepth = Vec3::Dot(toAnimal, camFwd);
        if (forwardDepth + boundRadius < -1.5f) continue;

        if (forwardDepth > 2.5f) {
            const float lateralX = std::abs(Vec3::Dot(toAnimal, camRight));
            if (lateralX > forwardDepth * frustumSlopeX + boundRadius) continue;

            const float lateralY = std::abs(Vec3::Dot(toAnimal, camUp));
            if (lateralY > forwardDepth * frustumSlopeY + boundRadius) continue;
        }

        if (visibleCount < kMaxVisibleAnimals) {
            visibleCands[visibleCount++] = { i, distSq };
        }
    }

    if (visibleCount == 0) return;

    // 2. Sort front-to-back so near animals always render first and maximize GPU early-Z rejection
    if (visibleCount > 1) {
        std::sort(
            visibleCands.begin(),
            visibleCands.begin() + visibleCount,
            [](const VisibleAnimalCand& lhs, const VisibleAnimalCand& rhs) {
                return lhs.distSq < rhs.distSq;
            }
        );
    }

    static_assert(sizeof(RwIm3DVertex) == sizeof(AnimalVertex), "AnimalVertex must match 36-byte RwIm3DVertex layout");
    static_assert(offsetof(RwIm3DVertex, color) == offsetof(AnimalVertex, color), "AnimalVertex color offset mismatch");
    static_assert(offsetof(RwIm3DVertex, u) == offsetof(AnimalVertex, u), "AnimalVertex UV offset mismatch");
    static_assert(sizeof(RwImVertexIndex) == sizeof(uint16_t), "RwImVertexIndex must be 16-bit");

    // Configure RenderWare RwIm3D state once before flushing one or more batches
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, reinterpret_cast<void*>(FALSE));
    RwRenderStateSet(rwRENDERSTATESHADEMODE, reinterpret_cast<void*>(rwSHADEMODEGOURAUD));
    RwRenderStateSet(rwRENDERSTATECULLMODE, reinterpret_cast<void*>(rwCULLMODECULLNONE));
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, atlasRaster);
    RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, reinterpret_cast<void*>(rwFILTERLINEAR));
    RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, reinterpret_cast<void*>(rwTEXTUREADDRESSCLAMP));
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATESRCBLEND, reinterpret_cast<void*>(rwBLENDSRCALPHA));
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDINVSRCALPHA));
    RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTION, reinterpret_cast<void*>(rwALPHATESTFUNCTIONGREATEREQUAL));
    RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, reinterpret_cast<void*>(24));

    constexpr float kNearLightLodDistSq = 30.0f * 30.0f;
    constexpr float kMidLightLodDistSq  = 95.0f * 95.0f;

    const auto& templates = manager.GetTemplates();
    std::array<Mat4, BONE_COUNT> skinMatrices{};

    for (size_t c = 0; c < visibleCount; ++c) {
        const VisibleAnimalCand& cand = visibleCands[c];
        const AnimalEntity& a = pool[cand.poolIndex];

        const SpeciesDescriptor& desc = ProceduralMeshBuilder::GetDescriptor(a.species);
        const SpeciesMeshTemplate& tpl = templates[static_cast<size_t>(a.species)];

        // Multi-batch flush if vertex or 16-bit index capacity would be exceeded (never drops animals)
        if (batchVertices_.size() + tpl.vertices.size() + 8 >= kMaxBatchVertices ||
            batchIndices_.size() + tpl.indices.size() + 12 >= kMaxBatchIndices) {
            FlushAnimalBatch(batchVertices_, batchIndices_);
        }

        float effectiveAlpha = a.fadeAlpha;
        if (cand.distSq > distFadeStartSq) {
            float horizonAlpha = ClampFloat((maxRenderDistSq - cand.distSq) * invDistFadeSpanSq, 0.0f, 1.0f);
            if (horizonAlpha < effectiveAlpha) {
                effectiveAlpha = horizonAlpha;
            }
        }
        if (effectiveAlpha <= 0.004f) continue;

        ProceduralAnimator::ComputeSkinMatrices(a.anim, desc, tpl, skinMatrices);
        UVRect uv = ProceduralAtlas::GetSpeciesUVRect(a.species, a.coatSeed);

        const bool isNearLod = (cand.distSq <= kNearLightLodDistSq);
        const bool evalLocalLights = (cand.distSq <= kMidLightLodDistSq);
        const float bodyTopOffsetZ = desc.shoulderHeight * a.anim.scale * 0.85f;

        const uint32_t animalDiffuse = ComputeAnimalLitDiffuse(
            a.anim.position,
            a.anim.surfaceNormal,
            bodyTopOffsetZ,
            a.anim.isAirborne,
            isNearLod,
            evalLocalLights,
            camPos,
            ambientBase,
            sunDir,
            sunColor,
            darknessFactor,
            effectiveAlpha
        );

        ProceduralMeshBuilder::SkinAndAppendToBatch(
            tpl, skinMatrices, uv, animalDiffuse, batchVertices_, batchIndices_
        );
    }

    FlushAnimalBatch(batchVertices_, batchIndices_);

    // Restore clean RenderWare world defaults for compatibility with SkyGfx, Proper Shaders & Widescreen Fix
    RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTION, reinterpret_cast<void*>(rwALPHATESTFUNCTIONGREATEREQUAL));
    RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, reinterpret_cast<void*>(0));
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
    RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, reinterpret_cast<void*>(rwTEXTUREADDRESSWRAP));
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, reinterpret_cast<void*>(FALSE));
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATECULLMODE, reinterpret_cast<void*>(rwCULLMODECULLBACK));
}

} // namespace tf
