#pragma once

#include "../Core/Types.h"
#include "ProceduralAtlas.h"
#include <vector>
#include <array>
#include <cstdint>

namespace tf {

struct AnimalVertex {
    float x, y, z;
    float nx, ny, nz;
    uint32_t color;
    float u, v;
};

struct RiggedVertex {
    Vec3 bindPos{};
    Vec3 bindNormal{};
    float u = 0.0f;
    float v = 0.0f;
    uint8_t bone0 = 0;
    uint8_t bone1 = 0;
    float weight0 = 1.0f;
    uint8_t partGroup = 0; // 0 = body/fur/feathers, 1 = dark eye/nose/beak/hoof accent
};

struct SpeciesDescriptor {
    SpeciesId id;
    BiomeType nativeBiome;
    const char* displayName;
    float bodyLength;
    float shoulderHeight;
    float chestRadiusX;
    float chestRadiusZ;
    float hipRadiusX;
    float hipRadiusZ;
    float neckLength;
    float headLength;
    float headRadius;
    float snoutLength;
    float earLength;
    float earSpread;
    float tailLength;
    float tailRadius;
    float legUpperLen;
    float legLowerLen;
    float legRadius;
    float moveSpeedWalk;
    float moveSpeedRun;
    float gaitFrequency;
    bool isReptile;
    bool canClimbWalls;
    bool isAvian;
    bool isFriendly;
    bool hasAntlers;
    bool hasTusks;
    bool isSerpentine;
};

struct SpeciesMeshTemplate {
    std::vector<RiggedVertex> vertices;
    std::vector<uint16_t> indices;
    std::array<Vec3, BONE_COUNT> bindBonePositions{};
};

class ProceduralMeshBuilder {
public:
    static const SpeciesDescriptor& GetDescriptor(SpeciesId id);
    static void BuildAllTemplates(std::array<SpeciesMeshTemplate, static_cast<size_t>(SpeciesId::Count)>& outTemplates);

    static void SkinAndAppendToBatch(
        const SpeciesMeshTemplate& tpl,
        const std::array<Mat4, BONE_COUNT>& skinMatrices,
        const UVRect& uvRect,
        uint32_t ambientTint,
        std::vector<AnimalVertex>& outVertices,
        std::vector<uint16_t>& outIndices
    );

private:
    static SpeciesMeshTemplate BuildSingleSpecies(const SpeciesDescriptor& desc);
    static SpeciesMeshTemplate BuildAvianSpecies(const SpeciesDescriptor& desc);
    static SpeciesMeshTemplate BuildSerpentineSpecies(const SpeciesDescriptor& desc);
};

} // namespace tf
