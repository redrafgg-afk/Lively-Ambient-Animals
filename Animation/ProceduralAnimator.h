#pragma once
#include <array>
#include "AnimTypes.h"
#include "../Procedural/ProceduralMeshBuilder.h"

namespace tf {

    class ProceduralAnimator {
    public:
        static void StepAnimation(
            AnimalAnimState& state,
            const SpeciesDescriptor& desc,
            const Vec3& lookTargetPos,
            bool hasLookTarget,
            float desiredNeckLower,
            float desiredRest,
            float desiredSleep,
            bool isDead,
            float dt
        );

        static void ComputeSkinMatrices(
            const AnimalAnimState& state,
            const SpeciesDescriptor& desc,
            const SpeciesMeshTemplate& tpl,
            std::array<Mat4, BONE_COUNT>& outSkinMatrices
        );

    private:
        static void StepRagdoll(
            AnimalAnimState& state,
            const SpeciesDescriptor& desc,
            float dt
        );

        static void ComputeRagdollSkinMatrices(
            const AnimalAnimState& state,
            const SpeciesDescriptor& desc,
            const SpeciesMeshTemplate& tpl,
            std::array<Mat4, BONE_COUNT>& outSkinMatrices
        );

        static void ComputeAvianSkinMatrices(
            const AnimalAnimState& state,
            const SpeciesDescriptor& desc,
            const SpeciesMeshTemplate& tpl,
            std::array<Mat4, BONE_COUNT>& outSkinMatrices
        );

        static void ComputeSerpentineSkinMatrices(
            const AnimalAnimState& state,
            const SpeciesDescriptor& desc,
            const SpeciesMeshTemplate& tpl,
            std::array<Mat4, BONE_COUNT>& outSkinMatrices
        );
    };

} // namespace tf