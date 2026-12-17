#include "ProceduralMeshBuilder.h"
#include <cmath>

namespace tf {

namespace {

constexpr std::array<SpeciesDescriptor, static_cast<size_t>(SpeciesId::Count)> kSpeciesTable = {{
    // ==================== CITY BIOME (5) ====================
    { SpeciesId::CityCat, BiomeType::City, "Stray Cat",
      0.46f, 0.26f, 0.075f, 0.085f, 0.070f, 0.080f, 0.09f, 0.11f, 0.062f, 0.035f,
      0.045f, 0.040f, 0.30f, 0.018f, 0.12f, 0.12f, 0.020f, 1.15f, 4.4f, 3.2f,
      false, false, false, true, false, false, false },

    { SpeciesId::CityDog, BiomeType::City, "Street Dog",
      0.72f, 0.46f, 0.125f, 0.145f, 0.110f, 0.130f, 0.16f, 0.18f, 0.085f, 0.085f,
      0.065f, 0.055f, 0.28f, 0.025f, 0.21f, 0.21f, 0.030f, 1.65f, 6.4f, 2.8f,
      false, false, false, true, false, false, false },

    { SpeciesId::CityRat, BiomeType::City, "Alley Rat",
      0.24f, 0.09f, 0.042f, 0.040f, 0.045f, 0.042f, 0.03f, 0.065f, 0.030f, 0.032f,
      0.022f, 0.020f, 0.22f, 0.008f, 0.04f, 0.04f, 0.010f, 0.95f, 3.2f, 5.2f,
      false, false, false, false, false, false, false },

    { SpeciesId::CityGecko, BiomeType::City, "Wall Gecko",
      0.28f, 0.045f, 0.036f, 0.022f, 0.032f, 0.020f, 0.04f, 0.055f, 0.026f, 0.028f,
      0.005f, 0.015f, 0.24f, 0.012f, 0.032f, 0.030f, 0.009f, 0.75f, 2.4f, 4.4f,
      true, true, false, false, false, false, false },

    { SpeciesId::CityPigeon, BiomeType::City, "City Pigeon",
      0.24f, 0.14f, 0.062f, 0.068f, 0.048f, 0.052f, 0.05f, 0.055f, 0.032f, 0.032f,
      0.26f, 0.045f, 0.13f, 0.038f, 0.055f, 0.055f, 0.008f, 0.65f, 7.8f, 5.8f,
      false, false, true, false, false, false, false },

    // ==================== RURAL BIOME (4) ====================
    { SpeciesId::RuralDeer, BiomeType::Rural, "Forest Deer",
      1.15f, 0.88f, 0.175f, 0.220f, 0.165f, 0.205f, 0.32f, 0.24f, 0.095f, 0.105f,
      0.110f, 0.075f, 0.16f, 0.035f, 0.41f, 0.42f, 0.034f, 1.90f, 8.6f, 2.5f,
      false, false, false, false, true, false, false },

    { SpeciesId::RuralBoar, BiomeType::Rural, "Wild Boar",
      0.95f, 0.54f, 0.210f, 0.235f, 0.185f, 0.205f, 0.12f, 0.26f, 0.130f, 0.135f,
      0.075f, 0.075f, 0.18f, 0.018f, 0.23f, 0.21f, 0.042f, 1.50f, 6.8f, 3.1f,
      false, false, false, false, false, true, false },

    { SpeciesId::RuralFox, BiomeType::Rural, "Red Fox",
      0.66f, 0.37f, 0.105f, 0.115f, 0.098f, 0.110f, 0.14f, 0.16f, 0.072f, 0.085f,
      0.068f, 0.045f, 0.38f, 0.048f, 0.17f, 0.17f, 0.024f, 1.60f, 6.6f, 3.0f,
      false, false, false, false, false, false, false },

    { SpeciesId::RuralSparrow, BiomeType::Rural, "Meadow Sparrow",
      0.17f, 0.10f, 0.044f, 0.046f, 0.034f, 0.036f, 0.03f, 0.042f, 0.025f, 0.022f,
      0.18f, 0.032f, 0.10f, 0.024f, 0.038f, 0.038f, 0.006f, 0.55f, 7.2f, 6.8f,
      false, false, true, false, false, false, false },

    // ==================== DESERT BIOME (5) ====================
    { SpeciesId::DesertCoyote, BiomeType::Desert, "Desert Coyote",
      0.82f, 0.50f, 0.125f, 0.145f, 0.110f, 0.130f, 0.19f, 0.20f, 0.085f, 0.105f,
      0.088f, 0.052f, 0.34f, 0.036f, 0.23f, 0.23f, 0.028f, 1.80f, 7.2f, 2.9f,
      false, false, false, false, false, false, false },

    { SpeciesId::DesertHare, BiomeType::Desert, "Jackrabbit",
      0.42f, 0.24f, 0.078f, 0.088f, 0.088f, 0.098f, 0.06f, 0.10f, 0.055f, 0.035f,
      0.145f, 0.032f, 0.07f, 0.032f, 0.10f, 0.13f, 0.022f, 1.40f, 6.4f, 3.8f,
      false, false, false, false, false, false, false },

    { SpeciesId::DesertIguana, BiomeType::Desert, "Desert Iguana",
      0.56f, 0.11f, 0.082f, 0.048f, 0.072f, 0.042f, 0.08f, 0.11f, 0.045f, 0.055f,
      0.012f, 0.028f, 0.52f, 0.026f, 0.065f, 0.060f, 0.018f, 0.80f, 3.1f, 3.6f,
      true, false, false, false, false, false, false },

    { SpeciesId::DesertAgama, BiomeType::Desert, "Rock Agama",
      0.34f, 0.055f, 0.046f, 0.026f, 0.040f, 0.024f, 0.05f, 0.065f, 0.032f, 0.034f,
      0.006f, 0.018f, 0.30f, 0.014f, 0.040f, 0.038f, 0.011f, 0.85f, 2.8f, 4.2f,
      true, true, false, false, false, false, false },

    { SpeciesId::DesertCrow, BiomeType::Desert, "Desert Crow",
      0.34f, 0.19f, 0.078f, 0.082f, 0.058f, 0.062f, 0.07f, 0.075f, 0.038f, 0.048f,
      0.38f, 0.055f, 0.19f, 0.048f, 0.075f, 0.075f, 0.010f, 0.75f, 9.2f, 4.8f,
      false, false, true, false, false, false, false },

    // ==================== SERPENTINE REPTILES (2) ====================
    { SpeciesId::RuralViper, BiomeType::Rural, "Forest Viper",
      1.35f, 0.028f, 0.036f, 0.028f, 0.032f, 0.025f, 0.16f, 0.075f, 0.042f, 0.035f,
      0.0f, 0.0f, 0.38f, 0.016f, 0.0f, 0.0f, 0.0f, 1.25f, 3.4f, 2.4f,
      true, false, false, false, false, false, true },

    { SpeciesId::DesertRattlesnake, BiomeType::Desert, "Desert Rattlesnake",
      1.50f, 0.031f, 0.040f, 0.031f, 0.036f, 0.028f, 0.18f, 0.080f, 0.046f, 0.038f,
      0.0f, 0.0f, 0.42f, 0.018f, 0.0f, 0.0f, 0.0f, 1.35f, 3.8f, 2.6f,
      true, false, false, false, false, false, true }
}};

struct LoftRing {
    Vec3 center;
    float rx;
    float rz;
    float u;
    uint8_t bone0;
    uint8_t bone1;
    float weight0;
    uint8_t partGroup;
};

void AppendLoftedTube(
    std::vector<RiggedVertex>& verts,
    std::vector<uint16_t>& indices,
    const std::vector<LoftRing>& rings,
    int radialSegs,
    bool capEnds = true) {
    if (rings.size() < 2) return;
    uint16_t baseVertex = static_cast<uint16_t>(verts.size());

    for (size_t r = 0; r < rings.size(); ++r) {
        const LoftRing& ring = rings[r];
        for (int s = 0; s <= radialSegs; ++s) {
            float frac = static_cast<float>(s) / static_cast<float>(radialSegs);
            float theta = frac * kTwoPi;
            float sinT = std::sin(theta);
            float cosT = std::cos(theta);

            Vec3 localOffset{ sinT * ring.rx, 0.0f, cosT * ring.rz };
            Vec3 pos = ring.center + localOffset;

            Vec3 radialNorm{
                sinT / (ring.rx > 1e-4f ? ring.rx : 1.0f),
                0.0f,
                cosT / (ring.rz > 1e-4f ? ring.rz : 1.0f)
            };
            radialNorm = radialNorm.Normalized();

            float vCoord = 0.5f * (1.0f - cosT);

            RiggedVertex rv{};
            rv.bindPos = pos;
            rv.bindNormal = radialNorm;
            rv.u = ring.u;
            rv.v = vCoord;
            rv.bone0 = ring.bone0;
            rv.bone1 = ring.bone1;
            rv.weight0 = ring.weight0;
            rv.partGroup = ring.partGroup;
            verts.push_back(rv);
        }
    }

    int stride = radialSegs + 1;
    for (size_t r = 0; r + 1 < rings.size(); ++r) {
        for (int s = 0; s < radialSegs; ++s) {
            uint16_t i0 = static_cast<uint16_t>(baseVertex + r * stride + s);
            uint16_t i1 = static_cast<uint16_t>(baseVertex + r * stride + (s + 1));
            uint16_t i2 = static_cast<uint16_t>(baseVertex + (r + 1) * stride + s);
            uint16_t i3 = static_cast<uint16_t>(baseVertex + (r + 1) * stride + (s + 1));

            indices.push_back(i0); indices.push_back(i2); indices.push_back(i1);
            indices.push_back(i1); indices.push_back(i2); indices.push_back(i3);
        }
    }

    if (capEnds) {
        const LoftRing& front = rings.back();
        uint16_t frontCenterIdx = static_cast<uint16_t>(verts.size());
        RiggedVertex fc{};
        fc.bindPos = front.center;
        fc.bindNormal = { 0.0f, 1.0f, 0.0f };
        fc.u = front.u;
        fc.v = 0.5f;
        fc.bone0 = front.bone0;
        fc.bone1 = front.bone1;
        fc.weight0 = front.weight0;
        fc.partGroup = front.partGroup;
        verts.push_back(fc);

        size_t lastRingStart = baseVertex + (rings.size() - 1) * stride;
        for (int s = 0; s < radialSegs; ++s) {
            indices.push_back(static_cast<uint16_t>(lastRingStart + s));
            indices.push_back(frontCenterIdx);
            indices.push_back(static_cast<uint16_t>(lastRingStart + s + 1));
        }

        const LoftRing& back = rings.front();
        uint16_t backCenterIdx = static_cast<uint16_t>(verts.size());
        RiggedVertex bc = fc;
        bc.bindPos = back.center;
        bc.bindNormal = { 0.0f, -1.0f, 0.0f };
        bc.u = back.u;
        bc.bone0 = back.bone0;
        bc.bone1 = back.bone1;
        bc.weight0 = back.weight0;
        bc.partGroup = back.partGroup;
        verts.push_back(bc);

        for (int s = 0; s < radialSegs; ++s) {
            indices.push_back(static_cast<uint16_t>(baseVertex + s + 1));
            indices.push_back(backCenterIdx);
            indices.push_back(static_cast<uint16_t>(baseVertex + s));
        }
    }
}

void AppendLimbChain(
    std::vector<RiggedVertex>& verts,
    std::vector<uint16_t>& indices,
    const Vec3& hipPos,
    const Vec3& kneePos,
    const Vec3& pawPos,
    float radius,
    uint8_t hipBone,
    uint8_t kneeBone) {
    constexpr int segs = 7;
    uint16_t baseIdx = static_cast<uint16_t>(verts.size());

    Vec3 pts[4] = {
        hipPos,
        Vec3::Lerp(hipPos, kneePos, 0.65f),
        kneePos,
        pawPos
    };
    float radii[4] = { radius * 1.25f, radius * 0.95f, radius * 0.78f, radius * 0.85f };
    uint8_t b0[4] = { hipBone, hipBone, kneeBone, kneeBone };
    uint8_t b1[4] = { BONE_ROOT, kneeBone, hipBone, kneeBone };
    float w0[4] = { 0.85f, 0.80f, 0.85f, 1.0f };

    for (int r = 0; r < 4; ++r) {
        for (int s = 0; s <= segs; ++s) {
            float theta = (static_cast<float>(s) / static_cast<float>(segs)) * kTwoPi;
            float cx = std::cos(theta);
            float sy = std::sin(theta);

            float pawForward = (r == 3 && sy > 0.0f) ? radius * 0.85f : 0.0f;
            Vec3 pos{
                pts[r].x + cx * radii[r],
                pts[r].y + sy * radii[r] + pawForward,
                pts[r].z
            };
            Vec3 norm = Vec3{ cx, sy, -0.15f }.Normalized();

            RiggedVertex rv{};
            rv.bindPos = pos;
            rv.bindNormal = norm;
            rv.u = 0.25f + static_cast<float>(r) * 0.15f;
            rv.v = 0.75f;
            rv.bone0 = b0[r];
            rv.bone1 = b1[r];
            rv.weight0 = w0[r];
            rv.partGroup = (r == 3) ? 1 : 0;
            verts.push_back(rv);
        }
    }

    int stride = segs + 1;
    for (int r = 0; r < 3; ++r) {
        for (int s = 0; s < segs; ++s) {
            uint16_t i0 = static_cast<uint16_t>(baseIdx + r * stride + s);
            uint16_t i1 = static_cast<uint16_t>(baseIdx + r * stride + s + 1);
            uint16_t i2 = static_cast<uint16_t>(baseIdx + (r + 1) * stride + s);
            uint16_t i3 = static_cast<uint16_t>(baseIdx + (r + 1) * stride + s + 1);

            indices.push_back(i0); indices.push_back(i1); indices.push_back(i2);
            indices.push_back(i1); indices.push_back(i3); indices.push_back(i2);
        }
    }
}

void AppendTriangularFeature(
    std::vector<RiggedVertex>& verts,
    std::vector<uint16_t>& indices,
    const Vec3& baseL,
    const Vec3& baseR,
    const Vec3& baseBack,
    const Vec3& tip,
    uint8_t bone,
    uint8_t partGroup,
    float vCoord) {
    uint16_t b = static_cast<uint16_t>(verts.size());
    Vec3 center = (baseL + baseR + baseBack) * (1.0f / 3.0f);
    Vec3 upNorm = (tip - center).Normalized();

    auto makeV = [&](const Vec3& p, const Vec3& n) {
        RiggedVertex rv{};
        rv.bindPos = p;
        rv.bindNormal = n;
        rv.u = 0.85f;
        rv.v = vCoord;
        rv.bone0 = bone;
        rv.bone1 = bone;
        rv.weight0 = 1.0f;
        rv.partGroup = partGroup;
        verts.push_back(rv);
    };

    makeV(baseL, (baseL - center).Normalized());
    makeV(baseR, (baseR - center).Normalized());
    makeV(baseBack, (baseBack - center).Normalized());
    makeV(tip, upNorm);

    indices.push_back(b + 0); indices.push_back(b + 1); indices.push_back(b + 3);
    indices.push_back(b + 1); indices.push_back(b + 2); indices.push_back(b + 3);
    indices.push_back(b + 2); indices.push_back(b + 0); indices.push_back(b + 3);
}

void AppendWingPanel(
    std::vector<RiggedVertex>& verts,
    std::vector<uint16_t>& indices,
    const Vec3& rootFront,
    const Vec3& rootBack,
    const Vec3& midFront,
    const Vec3& midBack,
    const Vec3& tipFront,
    const Vec3& tipBack,
    uint8_t innerBone,
    uint8_t outerBone) {
    uint16_t b = static_cast<uint16_t>(verts.size());
    auto addV = [&](const Vec3& p, float u, float v, uint8_t b0, uint8_t b1, float w0) {
        RiggedVertex rv{};
        rv.bindPos = p;
        rv.bindNormal = { 0.0f, 0.0f, 1.0f };
        rv.u = u;
        rv.v = v;
        rv.bone0 = b0;
        rv.bone1 = b1;
        rv.weight0 = w0;
        rv.partGroup = 0;
        verts.push_back(rv);
    };

    addV(rootFront, 0.25f, 0.15f, innerBone, BONE_CHEST, 0.85f);
    addV(rootBack,  0.25f, 0.65f, innerBone, BONE_CHEST, 0.85f);
    addV(midFront,  0.55f, 0.15f, outerBone, innerBone,  0.70f);
    addV(midBack,   0.55f, 0.65f, outerBone, innerBone,  0.70f);
    addV(tipFront,  0.90f, 0.20f, outerBone, outerBone,  1.0f);
    addV(tipBack,   0.90f, 0.55f, outerBone, outerBone,  1.0f);

    // Top surface
    indices.push_back(b + 0); indices.push_back(b + 2); indices.push_back(b + 1);
    indices.push_back(b + 1); indices.push_back(b + 2); indices.push_back(b + 3);
    indices.push_back(b + 2); indices.push_back(b + 4); indices.push_back(b + 3);
    indices.push_back(b + 3); indices.push_back(b + 4); indices.push_back(b + 5);

    // Bottom surface (double-sided for wing under-view)
    indices.push_back(b + 0); indices.push_back(b + 1); indices.push_back(b + 2);
    indices.push_back(b + 1); indices.push_back(b + 3); indices.push_back(b + 2);
    indices.push_back(b + 2); indices.push_back(b + 3); indices.push_back(b + 4);
    indices.push_back(b + 3); indices.push_back(b + 5); indices.push_back(b + 4);
}

} // namespace

const SpeciesDescriptor& ProceduralMeshBuilder::GetDescriptor(SpeciesId id) {
    size_t idx = static_cast<size_t>(id);
    if (idx >= kSpeciesTable.size()) idx = 0;
    return kSpeciesTable[idx];
}

void ProceduralMeshBuilder::BuildAllTemplates(
    std::array<SpeciesMeshTemplate, static_cast<size_t>(SpeciesId::Count)>& outTemplates) {
    for (size_t i = 0; i < kSpeciesTable.size(); ++i) {
        if (kSpeciesTable[i].isAvian) {
            outTemplates[i] = BuildAvianSpecies(kSpeciesTable[i]);
        }
        else if (kSpeciesTable[i].isSerpentine) {
            outTemplates[i] = BuildSerpentineSpecies(kSpeciesTable[i]);
        }
        else {
            outTemplates[i] = BuildSingleSpecies(kSpeciesTable[i]);
        }
    }
}

SpeciesMeshTemplate ProceduralMeshBuilder::BuildSerpentineSpecies(const SpeciesDescriptor& d) {
    SpeciesMeshTemplate tpl{};
    tpl.vertices.reserve(320);
    tpl.indices.reserve(1200);

    const float halfBody = d.bodyLength * 0.5f;
    const float baseZ = d.shoulderHeight;

    // 7-Bone axial chain ordered strictly from tail tip (-Y) to head (+Y)
    const float yTailTip = -halfBody - d.tailLength * 0.65f;
    const float yTailBase = -halfBody * 0.72f;
    const float yRoot = -halfBody * 0.22f;
    const float ySpineMid = halfBody * 0.16f;
    const float yChest = halfBody * 0.52f;
    const float yNeck = halfBody * 0.78f + d.neckLength * 0.45f;
    const float yHead = halfBody * 0.78f + d.neckLength * 0.90f;

    const float tailTipZ = (d.tailRadius * 0.35f > 0.005f) ? (d.tailRadius * 0.35f) : 0.005f;
    const float tailBaseZ = (d.hipRadiusZ * 0.72f > 0.012f) ? (d.hipRadiusZ * 0.72f) : 0.012f;

    tpl.bindBonePositions[BONE_TAIL_TIP] = { 0.0f, yTailTip,  tailTipZ };
    tpl.bindBonePositions[BONE_TAIL_BASE] = { 0.0f, yTailBase, tailBaseZ };
    tpl.bindBonePositions[BONE_ROOT] = { 0.0f, yRoot,     baseZ };
    tpl.bindBonePositions[BONE_SPINE_MID] = { 0.0f, ySpineMid, baseZ };
    tpl.bindBonePositions[BONE_CHEST] = { 0.0f, yChest,    baseZ * 0.96f };
    tpl.bindBonePositions[BONE_NECK] = { 0.0f, yNeck,     baseZ * 0.88f };
    tpl.bindBonePositions[BONE_HEAD] = { 0.0f, yHead,     baseZ * 0.95f };
    tpl.bindBonePositions[BONE_JAW_EAR] = tpl.bindBonePositions[BONE_HEAD];

    // Unused limb bones anchored safely at root (zero vertices bound)
    for (int b = BONE_FL_HIP; b <= BONE_BR_KNEE; ++b) {
        tpl.bindBonePositions[b] = tpl.bindBonePositions[BONE_ROOT];
    }

    auto makeRing = [](float y, float rx, float rz, float u, uint8_t b0, uint8_t b1, float w0, uint8_t group = 0) -> LoftRing {
        float centerZ = (rz > 0.004f) ? rz : 0.004f;
        return { { 0.0f, y, centerZ }, rx, rz, u, b0, b1, w0, group };
        };

    const float rxMid = d.chestRadiusX;
    const float rzMid = d.chestRadiusZ;
    const float rxHip = d.hipRadiusX;
    const float rzHip = d.hipRadiusZ;
    const float rxNeck = d.headRadius * 0.56f;
    const float rzNeck = d.headRadius * 0.44f;
    const float rxHead = d.headRadius;
    const float rzHead = d.headRadius * 0.52f;

    // Continuous 21-ring lofted serpentine body from tail tip (-Y) to snout (+Y)
    std::vector<LoftRing> snakeRings = {
        makeRing(yTailTip - d.tailLength * 0.25f, d.tailRadius * 0.14f, d.tailRadius * 0.14f, 0.02f, BONE_TAIL_TIP,  BONE_TAIL_TIP,  1.00f),
        makeRing(yTailTip,                        d.tailRadius * 0.34f, d.tailRadius * 0.32f, 0.06f, BONE_TAIL_TIP,  BONE_TAIL_BASE, 0.85f),
        makeRing(LerpFloat(yTailTip, yTailBase, 0.50f), d.tailRadius * 0.65f, d.tailRadius * 0.58f, 0.11f, BONE_TAIL_TIP, BONE_TAIL_BASE, 0.50f),
        makeRing(yTailBase,                       rxHip * 0.72f,        rzHip * 0.68f,        0.17f, BONE_TAIL_BASE, BONE_ROOT,      0.85f),
        makeRing(LerpFloat(yTailBase, yRoot, 0.50f), rxHip * 0.88f,     rzHip * 0.86f,        0.24f, BONE_TAIL_BASE, BONE_ROOT,      0.45f),
        makeRing(yRoot,                           rxHip,                rzHip,                0.32f, BONE_ROOT,      BONE_SPINE_MID, 0.88f),
        makeRing(LerpFloat(yRoot, ySpineMid, 0.35f), LerpFloat(rxHip, rxMid, 0.35f), LerpFloat(rzHip, rzMid, 0.35f), 0.39f, BONE_ROOT, BONE_SPINE_MID, 0.65f),
        makeRing(LerpFloat(yRoot, ySpineMid, 0.70f), LerpFloat(rxHip, rxMid, 0.70f), LerpFloat(rzHip, rzMid, 0.70f), 0.46f, BONE_SPINE_MID, BONE_ROOT, 0.70f),
        makeRing(ySpineMid,                       rxMid,                rzMid,                0.53f, BONE_SPINE_MID, BONE_CHEST,     0.88f),
        makeRing(LerpFloat(ySpineMid, yChest, 0.35f), rxMid * 0.98f,    rzMid * 0.98f,        0.60f, BONE_SPINE_MID, BONE_CHEST,     0.65f),
        makeRing(LerpFloat(ySpineMid, yChest, 0.70f), rxMid * 0.94f,    rzMid * 0.94f,        0.67f, BONE_CHEST,     BONE_SPINE_MID, 0.70f),
        makeRing(yChest,                          rxMid * 0.88f,        rzMid * 0.88f,        0.74f, BONE_CHEST,     BONE_NECK,      0.85f),
        makeRing(LerpFloat(yChest, yNeck, 0.50f), rxMid * 0.72f,        rzMid * 0.72f,        0.80f, BONE_CHEST,     BONE_NECK,      0.45f),
        makeRing(yNeck,                           rxNeck,               rzNeck,               0.85f, BONE_NECK,      BONE_HEAD,      0.85f),
        // Broad diamond/triangular viper head widening behind the jaw then tapering to snout
        makeRing(LerpFloat(yNeck, yHead, 0.55f),  rxHead * 0.92f,       rzHead * 0.90f,       0.89f, BONE_HEAD,      BONE_NECK,      0.80f),
        makeRing(yHead,                           rxHead,               rzHead,               0.92f, BONE_HEAD,      BONE_HEAD,      1.00f),
        makeRing(yHead + d.headLength * 0.45f,    rxHead * 0.72f,       rzHead * 0.78f,       0.95f, BONE_HEAD,      BONE_HEAD,      1.00f),
        makeRing(yHead + d.headLength * 0.45f + d.snoutLength, rxHead * 0.32f, rzHead * 0.42f, 0.99f, BONE_HEAD, BONE_HEAD, 1.00f)
    };
    AppendLoftedTube(tpl.vertices, tpl.indices, snakeRings, 10, true);

    // Segmented horn rattle for Desert Rattlesnake
    if (d.id == SpeciesId::DesertRattlesnake) {
        const float rattleStart = yTailTip - d.tailLength * 0.22f;
        const float rattleZ = (d.tailRadius * 0.36f > 0.006f) ? (d.tailRadius * 0.36f) : 0.006f;
        std::vector<LoftRing> rattleRings = {
            { { 0.0f, rattleStart,          rattleZ }, d.tailRadius * 0.32f, d.tailRadius * 0.32f, 0.82f, BONE_TAIL_TIP, BONE_TAIL_TIP, 1.0f, 1 },
            { { 0.0f, rattleStart - 0.014f, rattleZ }, d.tailRadius * 0.46f, d.tailRadius * 0.42f, 0.85f, BONE_TAIL_TIP, BONE_TAIL_TIP, 1.0f, 1 },
            { { 0.0f, rattleStart - 0.026f, rattleZ }, d.tailRadius * 0.28f, d.tailRadius * 0.28f, 0.88f, BONE_TAIL_TIP, BONE_TAIL_TIP, 1.0f, 1 },
            { { 0.0f, rattleStart - 0.038f, rattleZ }, d.tailRadius * 0.42f, d.tailRadius * 0.38f, 0.91f, BONE_TAIL_TIP, BONE_TAIL_TIP, 1.0f, 1 },
            { { 0.0f, rattleStart - 0.052f, rattleZ }, d.tailRadius * 0.16f, d.tailRadius * 0.16f, 0.94f, BONE_TAIL_TIP, BONE_TAIL_TIP, 1.0f, 1 }
        };
        AppendLoftedTube(tpl.vertices, tpl.indices, rattleRings, 7, true);
    }

    // Reptilian eyes & forked tongue on BONE_HEAD
    const float headCenterZ = (rzHead > 0.008f) ? rzHead : 0.008f;
    for (int side = -1; side <= 1; side += 2) {
        float sx = static_cast<float>(side);
        float eyeR = rxHead * 0.16f;
        Vec3 eyeC{ sx * rxHead * 0.68f, yHead + d.headLength * 0.22f, headCenterZ + rzHead * 0.42f };
        AppendTriangularFeature(
            tpl.vertices, tpl.indices,
            eyeC + Vec3{ 0.0f, -eyeR, 0.0f },
            eyeC + Vec3{ 0.0f,  eyeR, 0.0f },
            eyeC + Vec3{ 0.0f,  0.0f, -eyeR },
            eyeC + Vec3{ sx * eyeR * 0.85f, 0.0f, eyeR * 0.35f },
            BONE_HEAD, 1, 0.95f
        );

        // Forked tongue tip
        float snoutTipY = yHead + d.headLength * 0.45f + d.snoutLength;
        Vec3 tongueBase{ 0.0f, snoutTipY - 0.004f, headCenterZ - rzHead * 0.15f };
        Vec3 tongueFork{ sx * 0.007f, snoutTipY + 0.026f, headCenterZ - rzHead * 0.18f };
        AppendTriangularFeature(
            tpl.vertices, tpl.indices,
            tongueBase + Vec3{ -0.002f, 0.0f, 0.0f },
            tongueBase + Vec3{ 0.002f, 0.0f, 0.0f },
            tongueBase + Vec3{ 0.0f, 0.0f, -0.002f },
            tongueFork,
            BONE_HEAD, 1, 0.96f
        );
    }

    return tpl;
}

SpeciesMeshTemplate ProceduralMeshBuilder::BuildAvianSpecies(const SpeciesDescriptor& d) {
    SpeciesMeshTemplate tpl{};
    tpl.vertices.reserve(320);
    tpl.indices.reserve(900);

    float halfBody = d.bodyLength * 0.5f;
    float spineZ = d.shoulderHeight;

    tpl.bindBonePositions[BONE_ROOT]      = { 0.0f, -halfBody * 0.25f, spineZ };
    tpl.bindBonePositions[BONE_SPINE_MID] = { 0.0f,  0.0f,            spineZ + d.chestRadiusZ * 0.1f };
    tpl.bindBonePositions[BONE_CHEST]     = { 0.0f,  halfBody * 0.35f, spineZ + d.chestRadiusZ * 0.15f };
    tpl.bindBonePositions[BONE_NECK]      = { 0.0f,  halfBody * 0.48f, spineZ + d.chestRadiusZ * 0.55f + d.neckLength * 0.5f };
    tpl.bindBonePositions[BONE_HEAD]      = { 0.0f,  halfBody * 0.54f + d.neckLength * 0.35f, spineZ + d.chestRadiusZ * 0.65f + d.neckLength };
    tpl.bindBonePositions[BONE_TAIL_BASE] = { 0.0f, -halfBody * 0.55f, spineZ };
    tpl.bindBonePositions[BONE_TAIL_TIP]  = { 0.0f, -halfBody * 0.55f - d.tailLength, spineZ + 0.01f };

    // Wings mapped to FL (Left) and FR (Right) hip/knee joints
    float wingSpan = d.earLength; // Reused descriptor field for half-wingspan
    float wingZ = spineZ + d.chestRadiusZ * 0.35f;
    tpl.bindBonePositions[BONE_FL_HIP]  = { -d.chestRadiusX * 0.85f, halfBody * 0.20f, wingZ };
    tpl.bindBonePositions[BONE_FL_KNEE] = { -d.chestRadiusX * 0.85f - wingSpan * 0.50f, halfBody * 0.12f, wingZ + 0.01f };
    tpl.bindBonePositions[BONE_FR_HIP]  = {  d.chestRadiusX * 0.85f, halfBody * 0.20f, wingZ };
    tpl.bindBonePositions[BONE_FR_KNEE] = {  d.chestRadiusX * 0.85f + wingSpan * 0.50f, halfBody * 0.12f, wingZ + 0.01f };

    // Bird Legs mapped to BL (Left) and BR (Right)
    float legX = d.hipRadiusX * 0.55f;
    tpl.bindBonePositions[BONE_BL_HIP]  = { -legX, -halfBody * 0.05f, spineZ - d.chestRadiusZ * 0.45f };
    tpl.bindBonePositions[BONE_BL_KNEE] = { -legX, -halfBody * 0.08f, d.legLowerLen };
    tpl.bindBonePositions[BONE_BR_HIP]  = {  legX, -halfBody * 0.05f, spineZ - d.chestRadiusZ * 0.45f };
    tpl.bindBonePositions[BONE_BR_KNEE] = {  legX, -halfBody * 0.08f, d.legLowerLen };
    tpl.bindBonePositions[BONE_JAW_EAR] = tpl.bindBonePositions[BONE_HEAD];

    // 1. Streamlined Avian Body + Head + Pointed Beak
    Vec3 headPos = tpl.bindBonePositions[BONE_HEAD];
    Vec3 neckPos = tpl.bindBonePositions[BONE_NECK];
    std::vector<LoftRing> bodyRings = {
        { { 0.0f, -halfBody * 0.62f, spineZ }, d.hipRadiusX * 0.35f, d.hipRadiusZ * 0.30f, 0.06f, BONE_ROOT, BONE_TAIL_BASE, 0.7f, 0 },
        { { 0.0f, -halfBody * 0.25f, spineZ }, d.hipRadiusX, d.hipRadiusZ, 0.25f, BONE_ROOT, BONE_SPINE_MID, 0.85f, 0 },
        { { 0.0f,  halfBody * 0.22f, spineZ + d.chestRadiusZ * 0.08f }, d.chestRadiusX, d.chestRadiusZ, 0.52f, BONE_CHEST, BONE_SPINE_MID, 0.85f, 0 },
        { neckPos, d.headRadius * 0.82f, d.headRadius * 0.85f, 0.74f, BONE_NECK, BONE_CHEST, 0.75f, 0 },
        { headPos, d.headRadius, d.headRadius * 0.95f, 0.88f, BONE_HEAD, BONE_NECK, 0.90f, 0 },
        { { 0.0f, headPos.y + d.headLength * 0.65f, headPos.z - d.headRadius * 0.08f }, d.headRadius * 0.38f, d.headRadius * 0.32f, 0.94f, BONE_HEAD, BONE_HEAD, 1.0f, 1 },
        { { 0.0f, headPos.y + d.headLength * 0.65f + d.snoutLength, headPos.z - d.headRadius * 0.14f }, 0.003f, 0.003f, 0.99f, BONE_HEAD, BONE_HEAD, 1.0f, 1 }
    };
    AppendLoftedTube(tpl.vertices, tpl.indices, bodyRings, 10, true);

    // 2. Fanned Tail Feathers
    Vec3 tBase = tpl.bindBonePositions[BONE_TAIL_BASE];
    Vec3 tTip  = tpl.bindBonePositions[BONE_TAIL_TIP];
    std::vector<LoftRing> tailFan = {
        { tBase, d.tailRadius * 0.45f, 0.008f, 0.02f, BONE_TAIL_BASE, BONE_ROOT, 0.85f, 0 },
        { Vec3::Lerp(tBase, tTip, 0.55f), d.tailRadius * 0.95f, 0.006f, 0.05f, BONE_TAIL_TIP, BONE_TAIL_BASE, 0.75f, 0 },
        { tTip, d.tailRadius * 1.35f, 0.004f, 0.09f, BONE_TAIL_TIP, BONE_TAIL_TIP, 1.0f, 0 }
    };
    AppendLoftedTube(tpl.vertices, tpl.indices, tailFan, 6, true);

    // 3. Left & Right Airfoil Wings
    float chordRoot = d.bodyLength * 0.46f;
    float chordMid  = d.bodyLength * 0.38f;
    float chordTip  = d.bodyLength * 0.18f;

    Vec3 lwRoot = tpl.bindBonePositions[BONE_FL_HIP];
    Vec3 lwMid  = tpl.bindBonePositions[BONE_FL_KNEE];
    Vec3 lwTip  = { lwRoot.x - wingSpan, lwRoot.y - d.bodyLength * 0.14f, wingZ + 0.015f };
    AppendWingPanel(
        tpl.vertices, tpl.indices,
        lwRoot + Vec3{ 0.0f, chordRoot * 0.45f, 0.0f },
        lwRoot + Vec3{ 0.0f, -chordRoot * 0.55f, 0.0f },
        lwMid  + Vec3{ 0.0f, chordMid * 0.40f, 0.0f },
        lwMid  + Vec3{ 0.0f, -chordMid * 0.60f, 0.0f },
        lwTip  + Vec3{ 0.0f, chordTip * 0.30f, 0.0f },
        lwTip  + Vec3{ 0.0f, -chordTip * 0.70f, 0.0f },
        BONE_FL_HIP, BONE_FL_KNEE
    );

    Vec3 rwRoot = tpl.bindBonePositions[BONE_FR_HIP];
    Vec3 rwMid  = tpl.bindBonePositions[BONE_FR_KNEE];
    Vec3 rwTip  = { rwRoot.x + wingSpan, rwRoot.y - d.bodyLength * 0.14f, wingZ + 0.015f };
    AppendWingPanel(
        tpl.vertices, tpl.indices,
        rwRoot + Vec3{ 0.0f, chordRoot * 0.45f, 0.0f },
        rwRoot + Vec3{ 0.0f, -chordRoot * 0.55f, 0.0f },
        rwMid  + Vec3{ 0.0f, chordMid * 0.40f, 0.0f },
        rwMid  + Vec3{ 0.0f, -chordMid * 0.60f, 0.0f },
        rwTip  + Vec3{ 0.0f, chordTip * 0.30f, 0.0f },
        rwTip  + Vec3{ 0.0f, -chordTip * 0.70f, 0.0f },
        BONE_FR_HIP, BONE_FR_KNEE
    );

    // 4. Two Slender Bird Legs
    for (int side = 0; side < 2; ++side) {
        BoneIndex hIdx = (side == 0) ? BONE_BL_HIP : BONE_BR_HIP;
        BoneIndex kIdx = (side == 0) ? BONE_BL_KNEE : BONE_BR_KNEE;
        Vec3 h = tpl.bindBonePositions[hIdx];
        Vec3 k = tpl.bindBonePositions[kIdx];
        Vec3 foot{ k.x, k.y + d.legRadius * 1.4f, 0.0f };
        AppendLimbChain(tpl.vertices, tpl.indices, h, k, foot, d.legRadius, hIdx, kIdx);
    }

    // 5. Eyes
    for (int side = -1; side <= 1; side += 2) {
        float sx = static_cast<float>(side);
        float eyeR = d.headRadius * 0.22f;
        Vec3 eyeC{ sx * d.headRadius * 0.75f, headPos.y + d.headLength * 0.30f, headPos.z + d.headRadius * 0.18f };
        AppendTriangularFeature(
            tpl.vertices, tpl.indices,
            eyeC + Vec3{ 0.0f, -eyeR, 0.0f },
            eyeC + Vec3{ 0.0f,  eyeR, 0.0f },
            eyeC + Vec3{ 0.0f,  0.0f, -eyeR },
            eyeC + Vec3{ sx * eyeR * 0.85f, 0.0f, eyeR * 0.25f },
            BONE_HEAD, 1, 0.95f
        );
    }

    return tpl;
}

SpeciesMeshTemplate ProceduralMeshBuilder::BuildSingleSpecies(const SpeciesDescriptor& d) {
    SpeciesMeshTemplate tpl{};
    tpl.vertices.reserve(480);
    tpl.indices.reserve(1400);

    float halfBody = d.bodyLength * 0.5f;
    float spineZ = d.shoulderHeight;

    tpl.bindBonePositions[BONE_ROOT]      = { 0.0f, -halfBody * 0.35f, spineZ };
    tpl.bindBonePositions[BONE_SPINE_MID] = { 0.0f,  0.0f,            spineZ + d.chestRadiusZ * 0.1f };
    tpl.bindBonePositions[BONE_CHEST]     = { 0.0f,  halfBody * 0.42f, spineZ };
    tpl.bindBonePositions[BONE_NECK]      = { 0.0f,  halfBody * 0.52f + d.neckLength * 0.4f, spineZ + d.neckLength * 0.45f };
    tpl.bindBonePositions[BONE_HEAD]      = { 0.0f,  halfBody * 0.52f + d.neckLength * 0.85f, spineZ + d.neckLength * 0.72f };
    tpl.bindBonePositions[BONE_TAIL_BASE] = { 0.0f, -halfBody * 0.55f, spineZ + d.hipRadiusZ * 0.25f };
    tpl.bindBonePositions[BONE_TAIL_TIP]  = { 0.0f, -halfBody * 0.55f - d.tailLength * 0.55f, spineZ + (d.isReptile ? -0.01f : d.tailLength * 0.15f) };

    float legLateral = d.chestRadiusX * (d.isReptile ? 1.22f : 0.78f);
    float legZTop = spineZ - d.chestRadiusZ * 0.25f;
    float kneeZ = d.legLowerLen;

    tpl.bindBonePositions[BONE_FL_HIP]  = { -legLateral,  halfBody * 0.38f, legZTop };
    tpl.bindBonePositions[BONE_FL_KNEE] = { -legLateral * (d.isReptile ? 1.42f : 1.0f), halfBody * 0.36f, kneeZ };
    tpl.bindBonePositions[BONE_FR_HIP]  = {  legLateral,  halfBody * 0.38f, legZTop };
    tpl.bindBonePositions[BONE_FR_KNEE] = {  legLateral * (d.isReptile ? 1.42f : 1.0f), halfBody * 0.36f, kneeZ };

    float rearLateral = d.hipRadiusX * (d.isReptile ? 1.22f : 0.78f);
    tpl.bindBonePositions[BONE_BL_HIP]  = { -rearLateral, -halfBody * 0.42f, legZTop };
    tpl.bindBonePositions[BONE_BL_KNEE] = { -rearLateral * (d.isReptile ? 1.42f : 1.0f), -halfBody * 0.46f, kneeZ };
    tpl.bindBonePositions[BONE_BR_HIP]  = {  rearLateral, -halfBody * 0.42f, legZTop };
    tpl.bindBonePositions[BONE_BR_KNEE] = {  rearLateral * (d.isReptile ? 1.42f : 1.0f), -halfBody * 0.46f, kneeZ };

    tpl.bindBonePositions[BONE_JAW_EAR] = tpl.bindBonePositions[BONE_HEAD];

    Vec3 headPos = tpl.bindBonePositions[BONE_HEAD];
    Vec3 neckPos = tpl.bindBonePositions[BONE_NECK];
    std::vector<LoftRing> bodyRings = {
        { { 0.0f, -halfBody * 0.58f, spineZ }, d.hipRadiusX * 0.45f, d.hipRadiusZ * 0.45f, 0.05f, BONE_ROOT, BONE_TAIL_BASE, 0.7f, 0 },
        { { 0.0f, -halfBody * 0.42f, spineZ + d.hipRadiusZ * 0.05f }, d.hipRadiusX, d.hipRadiusZ, 0.22f, BONE_ROOT, BONE_SPINE_MID, 0.85f, 0 },
        { { 0.0f,  0.0f, spineZ + d.chestRadiusZ * 0.08f }, (d.hipRadiusX + d.chestRadiusX) * 0.48f, (d.hipRadiusZ + d.chestRadiusZ) * 0.48f, 0.45f, BONE_SPINE_MID, BONE_CHEST, 0.65f, 0 },
        { { 0.0f,  halfBody * 0.38f, spineZ }, d.chestRadiusX, d.chestRadiusZ, 0.68f, BONE_CHEST, BONE_SPINE_MID, 0.85f, 0 },
        { neckPos, d.headRadius * 0.88f, d.headRadius * 0.95f, 0.80f, BONE_NECK, BONE_CHEST, 0.75f, 0 },
        { headPos, d.headRadius, d.headRadius * 0.96f, 0.90f, BONE_HEAD, BONE_NECK, 0.90f, 0 },
        { { 0.0f, headPos.y + d.headLength * 0.55f, headPos.z - d.headRadius * 0.15f }, d.headRadius * 0.58f, d.headRadius * 0.52f, 0.95f, BONE_HEAD, BONE_HEAD, 1.0f, 0 },
        { { 0.0f, headPos.y + d.headLength * 0.55f + d.snoutLength, headPos.z - d.headRadius * 0.20f }, d.headRadius * 0.26f, d.headRadius * 0.24f, 0.99f, BONE_HEAD, BONE_HEAD, 1.0f, 1 }
    };
    AppendLoftedTube(tpl.vertices, tpl.indices, bodyRings, 10, true);

    Vec3 tailBase = tpl.bindBonePositions[BONE_TAIL_BASE];
    Vec3 tailMid = tpl.bindBonePositions[BONE_TAIL_TIP];
    Vec3 tailEnd{
        0.0f,
        tailBase.y - d.tailLength,
        tailMid.z + (d.isReptile ? -0.015f : d.tailLength * 0.12f)
    };
    std::vector<LoftRing> tailRings = {
        { tailBase, d.tailRadius * 1.35f, d.tailRadius * 1.35f, 0.02f, BONE_TAIL_BASE, BONE_ROOT, 0.85f, 0 },
        { tailMid, d.tailRadius, d.tailRadius, 0.05f, BONE_TAIL_TIP, BONE_TAIL_BASE, 0.75f, 0 },
        { tailEnd, d.tailRadius * 0.28f, d.tailRadius * 0.28f, 0.08f, BONE_TAIL_TIP, BONE_TAIL_TIP, 1.0f, 0 }
    };
    AppendLoftedTube(tpl.vertices, tpl.indices, tailRings, 6, true);

    auto buildLeg = [&](BoneIndex hipIdx, BoneIndex kneeIdx) {
        Vec3 h = tpl.bindBonePositions[hipIdx];
        Vec3 k = tpl.bindBonePositions[kneeIdx];
        Vec3 paw{ k.x, k.y + d.legRadius * 0.35f, 0.0f };
        AppendLimbChain(tpl.vertices, tpl.indices, h, k, paw, d.legRadius, hipIdx, kneeIdx);
    };
    buildLeg(BONE_FL_HIP, BONE_FL_KNEE);
    buildLeg(BONE_FR_HIP, BONE_FR_KNEE);
    buildLeg(BONE_BL_HIP, BONE_BL_KNEE);
    buildLeg(BONE_BR_HIP, BONE_BR_KNEE);

    if (d.earLength > 0.015f) {
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            Vec3 eBaseL{ sx * (d.earSpread - 0.018f), headPos.y - 0.01f, headPos.z + d.headRadius * 0.65f };
            Vec3 eBaseR{ sx * (d.earSpread + 0.018f), headPos.y - 0.01f, headPos.z + d.headRadius * 0.60f };
            Vec3 eBack { sx * d.earSpread, headPos.y - 0.035f, headPos.z + d.headRadius * 0.55f };
            Vec3 eTip  { sx * (d.earSpread + 0.015f), headPos.y - 0.015f, headPos.z + d.headRadius * 0.65f + d.earLength };
            AppendTriangularFeature(tpl.vertices, tpl.indices, eBaseL, eBaseR, eBack, eTip, BONE_HEAD, 0, 0.15f);
        }
    }

    for (int side = -1; side <= 1; side += 2) {
        float sx = static_cast<float>(side);
        float eyeR = d.headRadius * 0.18f;
        Vec3 eyeCenter{ sx * d.headRadius * 0.72f, headPos.y + d.headLength * 0.35f, headPos.z + d.headRadius * 0.22f };
        AppendTriangularFeature(
            tpl.vertices, tpl.indices,
            eyeCenter + Vec3{ 0.0f, -eyeR, 0.0f },
            eyeCenter + Vec3{ 0.0f,  eyeR, 0.0f },
            eyeCenter + Vec3{ 0.0f,  0.0f, -eyeR },
            eyeCenter + Vec3{ sx * eyeR * 0.9f, 0.0f, eyeR * 0.3f },
            BONE_HEAD, 1, 0.95f
        );
    }

    if (d.hasAntlers) {
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            Vec3 aRoot{ sx * d.headRadius * 0.45f, headPos.y - 0.02f, headPos.z + d.headRadius * 0.85f };
            Vec3 aTop { sx * d.headRadius * 1.45f, headPos.y - 0.05f, headPos.z + d.headRadius * 0.85f + 0.24f };
            AppendTriangularFeature(
                tpl.vertices, tpl.indices,
                aRoot + Vec3{ -0.012f, 0.0f, 0.0f },
                aRoot + Vec3{  0.012f, 0.0f, 0.0f },
                aRoot + Vec3{  0.0f, -0.015f, 0.0f },
                aTop,
                BONE_HEAD, 1, 0.90f
            );
        }
    }
    if (d.hasTusks) {
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            Vec3 tRoot{ sx * d.headRadius * 0.42f, headPos.y + d.headLength * 0.65f, headPos.z - d.headRadius * 0.25f };
            Vec3 tTip { sx * d.headRadius * 0.75f, headPos.y + d.headLength * 0.82f, headPos.z + d.headRadius * 0.05f };
            AppendTriangularFeature(
                tpl.vertices, tpl.indices,
                tRoot + Vec3{ 0.0f, -0.012f, 0.0f },
                tRoot + Vec3{ 0.0f,  0.012f, 0.0f },
                tRoot + Vec3{ 0.0f,  0.0f, -0.012f },
                tTip,
                BONE_HEAD, 1, 0.92f
            );
        }
    }

    return tpl;
}

void ProceduralMeshBuilder::SkinAndAppendToBatch(
    const SpeciesMeshTemplate& tpl,
    const std::array<Mat4, BONE_COUNT>& skinMatrices,
    const UVRect& uvRect,
    uint32_t ambientTint,
    std::vector<AnimalVertex>& outVertices,
    std::vector<uint16_t>& outIndices) {

    if (tpl.vertices.empty() || tpl.indices.empty()) return;
    if (outVertices.size() + tpl.vertices.size() >= 65000) return;

    uint16_t baseVert = static_cast<uint16_t>(outVertices.size());
    float ambA = static_cast<float>((ambientTint >> 24) & 0xFFu) / 255.0f;
    float ambR = static_cast<float>((ambientTint >> 16) & 0xFFu) / 255.0f;
    float ambG = static_cast<float>((ambientTint >> 8) & 0xFFu) / 255.0f;
    float ambB = static_cast<float>(ambientTint & 0xFFu) / 255.0f;

    float uSpan = uvRect.u1 - uvRect.u0;
    float vSpan = uvRect.v1 - uvRect.v0;

    for (const RiggedVertex& rv : tpl.vertices) {
        const Mat4& m0 = skinMatrices[rv.bone0];
        const Mat4& m1 = skinMatrices[rv.bone1];

        Vec3 p0 = m0.TransformPoint(rv.bindPos);
        Vec3 p1 = m1.TransformPoint(rv.bindPos);
        Vec3 pos = Vec3::Lerp(p1, p0, rv.weight0);

        Vec3 n0 = m0.TransformNormal(rv.bindNormal);
        Vec3 n1 = m1.TransformNormal(rv.bindNormal);
        Vec3 norm = Vec3::Lerp(n1, n0, rv.weight0).Normalized();

        float hemi = 0.72f + 0.28f * ClampFloat(norm.z, -1.0f, 1.0f);
        float partMul = (rv.partGroup == 1) ? 0.22f : 1.0f;

        uint32_t cr = static_cast<uint32_t>(ClampFloat(ambR * hemi * partMul, 0.0f, 1.0f) * 255.0f);
        uint32_t cg = static_cast<uint32_t>(ClampFloat(ambG * hemi * partMul, 0.0f, 1.0f) * 255.0f);
        uint32_t cb = static_cast<uint32_t>(ClampFloat(ambB * hemi * partMul, 0.0f, 1.0f) * 255.0f);
        uint32_t ca = static_cast<uint32_t>(ClampFloat(ambA, 0.0f, 1.0f) * 255.0f);
        uint32_t vertColor = (ca << 24) | (cr << 16) | (cg << 8) | cb;

        AnimalVertex av{};
        av.x = pos.x;
        av.y = pos.y;
        av.z = pos.z;
        av.nx = norm.x;
        av.ny = norm.y;
        av.nz = norm.z;
        av.color = vertColor;
        av.u = uvRect.u0 + rv.u * uSpan;
        av.v = uvRect.v0 + rv.v * vSpan;
        outVertices.push_back(av);
    }

    for (uint16_t idx : tpl.indices) {
        outIndices.push_back(static_cast<uint16_t>(baseVert + idx));
    }
}

} // namespace tf
