#include "ProceduralAnimator.h"
#include <cmath>

namespace tf {

    void ProceduralAnimator::StepAnimation(
        AnimalAnimState& state,
        const SpeciesDescriptor& desc,
        const Vec3& lookTargetPos,
        bool hasLookTarget,
        float desiredNeckLower,
        float desiredRest,
        float desiredSleep,
        bool isDead,
        float dt) {

        // 1. Update damage flinch and death collapse blends
        if (state.hitFlinchBlend > 0.0f) {
            state.hitFlinchBlend = ClampFloat(state.hitFlinchBlend - dt * 2.4f, 0.0f, 1.0f);
        }

        if (isDead) {
            StepRagdoll(state, desc, dt);
            return;
        }
        else {
            state.deathBlend = 0.0f;
            state.ragdollInitialized = false;
            state.ragdollSettled = false;
            state.ragdollTimer = 0.0f;
        }

        // 2. Smoothly blend posture weights (rest, sleep, neck lowering)
        float postureRate = (desiredRest < state.restBlend) ? 5.5f : 2.2f;
        state.restBlend = LerpFloat(state.restBlend, desiredRest, ClampFloat(dt * postureRate, 0.0f, 1.0f));
        state.sleepBlend = LerpFloat(state.sleepBlend, desiredSleep, ClampFloat(dt * (postureRate * 0.8f), 0.0f, 1.0f));

        float neckRate = (desiredNeckLower < state.neckLowerBlend) ? 6.0f : 3.2f;
        state.neckLowerBlend = LerpFloat(state.neckLowerBlend, desiredNeckLower, ClampFloat(dt * neckRate, 0.0f, 1.0f));

        // 3. Breathing & pecking cycles
        float breathSpeed = LerpFloat(2.6f, 1.25f, state.sleepBlend);
        state.breathPhase = std::fmod(state.breathPhase + dt * breathSpeed, kTwoPi);
        state.peckPhase = std::fmod(state.peckPhase + dt * (desc.isAvian ? 14.0f : 5.5f), kTwoPi);

        // 4. Gait / Wing Flap cycle
        float speedRatio = ClampFloat(state.speed / (desc.moveSpeedRun > 0.1f ? desc.moveSpeedRun : 1.0f), 0.0f, 1.35f);
        if (desc.isAvian && state.isAirborne) {
            state.wingFoldBlend = LerpFloat(state.wingFoldBlend, 0.0f, ClampFloat(dt * 9.0f, 0.0f, 1.0f));
            state.wingFlapPhase = std::fmod(state.wingFlapPhase + dt * 11.5f * kTwoPi, kTwoPi);
        }
        else {
            state.wingFoldBlend = LerpFloat(state.wingFoldBlend, 1.0f, ClampFloat(dt * 7.0f, 0.0f, 1.0f));
            float cycleSpeed = desc.gaitFrequency * (0.45f + speedRatio * 2.1f) * kTwoPi;
            if (state.speed > 0.04f && state.restBlend < 0.25f) {
                state.gaitPhase = std::fmod(state.gaitPhase + dt * cycleSpeed, kTwoPi);
            }
            else {
                state.gaitPhase = LerpAngle(state.gaitPhase, 0.0f, ClampFloat(dt * 6.0f, 0.0f, 1.0f));
            }
        }

        // 5. Tail damped spring physics (tucks downward during damage flinch)
        float targetTail = ClampFloat(-state.angularVel * 0.28f, -0.55f, 0.55f)
            + std::sin(state.breathPhase * (desc.isFriendly ? 3.2f : 1.4f)) * (desc.isFriendly ? 0.26f : 0.12f) * (1.0f - state.sleepBlend * 0.8f);
        targetTail *= (1.0f - state.hitFlinchBlend);
        float springK = 28.0f;
        float damping = 6.5f;
        float accel = (targetTail - state.tailSwingAngle) * springK - state.tailSwingVel * damping;
        state.tailSwingVel += accel * dt;
        state.tailSwingAngle += state.tailSwingVel * dt;

        // 6. Head Look-At
        float desiredHeadYaw = state.idleWanderLookYaw * (1.0f - state.sleepBlend);
        float desiredHeadPitch = state.idleWanderLookPitch * (1.0f - state.sleepBlend);

        if (hasLookTarget && state.sleepBlend < 0.4f) {
            Vec3 toTarget = lookTargetPos - state.position;
            float dist = toTarget.Length();
            if (dist > 0.2f && dist < 14.0f) {
                Vec3 right = Vec3::Cross(state.forwardDir, state.surfaceNormal).Normalized();
                float localFwd = Vec3::Dot(toTarget, state.forwardDir);
                float localRight = Vec3::Dot(toTarget, right);
                float localUp = Vec3::Dot(toTarget, state.surfaceNormal);

                float relYaw = std::atan2(-localRight, localFwd);
                if (std::abs(relYaw) < 1.35f) {
                    desiredHeadYaw = ClampFloat(relYaw * 0.85f, -0.95f, 0.95f);
                    float safeFwd = (localFwd > 0.25f) ? localFwd : 0.25f;
                    desiredHeadPitch = ClampFloat(std::atan2(localUp - desc.shoulderHeight * state.scale, safeFwd) * 0.65f, -0.55f, 0.55f);
                }
            }
        }

        float headBlend = ClampFloat(dt * 5.2f, 0.0f, 1.0f);
        state.headLookYaw = LerpFloat(state.headLookYaw, desiredHeadYaw, headBlend);
        state.headLookPitch = LerpFloat(state.headLookPitch, desiredHeadPitch, headBlend);
    }

    void ProceduralAnimator::StepRagdoll(
        AnimalAnimState& state,
        const SpeciesDescriptor& desc,
        float dt) {

        state.deathBlend = 1.0f;
        state.speed = 0.0f;
        state.isAirborne = false;

        const float sideSign = (state.deathRollSign >= 0.0f) ? 1.0f : -1.0f;
        const float torsoSideRadius = desc.isSerpentine
            ? (desc.chestRadiusZ * 0.95f)
            : (((desc.chestRadiusX > desc.hipRadiusX) ? desc.chestRadiusX : desc.hipRadiusX) * 0.94f);
        const float minRootZ = (torsoSideRadius > 0.012f) ? torsoSideRadius : 0.012f;

        if (!state.ragdollInitialized) {
            state.ragdollInitialized = true;
            state.ragdollSettled = false;
            state.ragdollTimer = 0.0f;

            // Capture live pose at moment of death so transition has zero pop
            state.ragdollRootZ = desc.shoulderHeight * (1.0f - state.restBlend * 0.55f);
            if (state.ragdollRootZ < minRootZ) state.ragdollRootZ = minRootZ;
            state.ragdollRootVelZ = 0.45f;

            state.ragdollRoll = state.sleepBlend * 0.28f;
            state.ragdollRollVel = sideSign * (desc.isAvian ? 8.2f : 6.4f);

            state.ragdollPitch = state.flightPitch;
            state.ragdollPitchVel = -1.4f;

            state.ragdollSpineYaw = 0.0f;
            state.ragdollSpineYawVel = -sideSign * 2.2f;
            state.ragdollChestYaw = 0.0f;
            state.ragdollChestYawVel = -sideSign * 2.8f;

            state.ragdollNeckYaw = state.headLookYaw * 0.45f;
            state.ragdollNeckYawVel = -sideSign * 3.6f;
            state.ragdollNeckPitch = state.headLookPitch * 0.45f - state.neckLowerBlend * 0.65f;
            state.ragdollNeckPitchVel = -1.8f;

            state.ragdollHeadYaw = state.headLookYaw * 0.55f;
            state.ragdollHeadYawVel = -sideSign * 4.4f;
            state.ragdollHeadPitch = state.headLookPitch * 0.55f;
            state.ragdollHeadPitchVel = -2.2f;

            state.ragdollTailBaseYaw = state.tailSwingAngle * 0.6f;
            state.ragdollTailBaseYawVel = -sideSign * 3.8f;
            state.ragdollTailTipYaw = state.tailSwingAngle * 0.9f;
            state.ragdollTailTipYawVel = -sideSign * 5.0f;

            for (int leg = 0; leg < 4; ++leg) {
                const float legSide = (leg % 2 == 0) ? -1.0f : 1.0f;
                const float isFront = (leg < 2) ? 1.0f : -1.0f;
                state.ragdollHipRoll[leg] = 0.0f;
                state.ragdollHipRollVel[leg] = -sideSign * 3.2f + legSide * 1.1f;
                state.ragdollHipPitch[leg] = isFront * 0.15f;
                state.ragdollHipPitchVel[leg] = isFront * 2.4f;
                state.ragdollKneeBend[leg] = desc.isAvian ? 0.55f : 0.35f;
                state.ragdollKneeBendVel[leg] = 2.6f;
            }
        }

        if (state.ragdollSettled) {
            return;
        }

        float clampedDt = ClampFloat(dt, 0.001f, 0.05f);
        state.ragdollTimer += clampedDt;

        const int substeps = (state.ragdollTimer > 0.45f) ? 2 : 4;
        const float h = clampedDt / static_cast<float>(substeps);
        const float targetRoll = desc.isSerpentine ? (sideSign * 0.32f) : (sideSign * 1.54f);

        for (int step = 0; step < substeps; ++step) {
            // 1. Torso vertical drop & ground contact bounce/rest
            state.ragdollRootVelZ -= 13.5f * h;
            state.ragdollRootZ += state.ragdollRootVelZ * h;
            if (state.ragdollRootZ <= minRootZ) {
                state.ragdollRootZ = minRootZ;
                if (state.ragdollRootVelZ < -0.25f) {
                    state.ragdollRootVelZ = -state.ragdollRootVelZ * 0.16f;
                }
                else {
                    state.ragdollRootVelZ = 0.0f;
                }
            }

            // 2. Torso roll onto side (clamped so body never flips endlessly)
            float rollErr = targetRoll - state.ragdollRoll;
            float rollSpring = (state.ragdollRootZ <= minRootZ + 0.02f) ? 42.0f : 18.0f;
            state.ragdollRollVel += (rollErr * rollSpring - state.ragdollRollVel * 8.5f) * h;
            state.ragdollRoll += state.ragdollRollVel * h;
            if (std::abs(state.ragdollRoll) > 1.62f) {
                state.ragdollRoll = sideSign * 1.62f;
                state.ragdollRollVel *= -0.15f;
            }

            // 3. Torso pitch settles flat parallel to ground
            state.ragdollPitchVel += (-state.ragdollPitch * 28.0f - state.ragdollPitchVel * 8.0f) * h;
            state.ragdollPitch += state.ragdollPitchVel * h;

            // 4. Spine & chest lateral droop toward ground plane (opposite sign of sideSign for +Y forward axis)
            float rollFrac = ClampFloat(std::abs(state.ragdollRoll) / 1.54f, 0.0f, 1.0f);
            float spineTarget = -sideSign * 0.15f * rollFrac;
            float chestTarget = -sideSign * 0.17f * rollFrac;
            state.ragdollSpineYawVel += ((spineTarget - state.ragdollSpineYaw) * 24.0f - state.ragdollSpineYawVel * 7.5f) * h;
            state.ragdollSpineYaw = ClampFloat(state.ragdollSpineYaw + state.ragdollSpineYawVel * h, -0.35f, 0.35f);

            state.ragdollChestYawVel += ((chestTarget - state.ragdollChestYaw) * 24.0f - state.ragdollChestYawVel * 7.5f) * h;
            state.ragdollChestYaw = ClampFloat(state.ragdollChestYaw + state.ragdollChestYawVel * h, -0.38f, 0.38f);

            // 5. Neck & head gravity droop toward ground (-sideSign lowers +Y chain onto ground)
            float neckTargetYaw = -sideSign * 0.34f * rollFrac;
            float headTargetYaw = -sideSign * 0.38f * rollFrac;
            state.ragdollNeckYawVel += ((neckTargetYaw - state.ragdollNeckYaw) * 22.0f - state.ragdollNeckYawVel * 6.8f) * h;
            state.ragdollNeckYaw = ClampFloat(state.ragdollNeckYaw + state.ragdollNeckYawVel * h, -0.65f, 0.65f);

            state.ragdollHeadYawVel += ((headTargetYaw - state.ragdollHeadYaw) * 20.0f - state.ragdollHeadYawVel * 6.5f) * h;
            state.ragdollHeadYaw = ClampFloat(state.ragdollHeadYaw + state.ragdollHeadYawVel * h, -0.75f, 0.75f);

            float neckTargetPitch = -0.22f * (1.0f - rollFrac);
            float headTargetPitch = -0.18f * (1.0f - rollFrac);
            state.ragdollNeckPitchVel += ((neckTargetPitch - state.ragdollNeckPitch) * 22.0f - state.ragdollNeckPitchVel * 7.0f) * h;
            state.ragdollNeckPitch = ClampFloat(state.ragdollNeckPitch + state.ragdollNeckPitchVel * h, -0.65f, 0.45f);

            state.ragdollHeadPitchVel += ((headTargetPitch - state.ragdollHeadPitch) * 20.0f - state.ragdollHeadPitchVel * 6.8f) * h;
            state.ragdollHeadPitch = ClampFloat(state.ragdollHeadPitch + state.ragdollHeadPitchVel * h, -0.65f, 0.45f);

            // 6. Tail gravity drape
            float tailTarget1 = sideSign * 0.35f * rollFrac;
            float tailTarget2 = sideSign * 0.42f * rollFrac;
            state.ragdollTailBaseYawVel += ((tailTarget1 - state.ragdollTailBaseYaw) * 18.0f - state.ragdollTailBaseYawVel * 6.0f) * h;
            state.ragdollTailBaseYaw = ClampFloat(state.ragdollTailBaseYaw + state.ragdollTailBaseYawVel * h, -0.85f, 0.85f);

            state.ragdollTailTipYawVel += ((tailTarget2 - state.ragdollTailTipYaw) * 16.0f - state.ragdollTailTipYawVel * 5.8f) * h;
            state.ragdollTailTipYaw = ClampFloat(state.ragdollTailTipYaw + state.ragdollTailTipYawVel * h, -0.95f, 0.95f);

            // 7. Limbs / wings gravity droop & ground-contact angular limits (serpentine has no limbs/wings)
            if (desc.isSerpentine) {
                continue;
            }

            if (desc.isAvian) {
                state.wingFoldBlend = LerpFloat(state.wingFoldBlend, 0.48f, ClampFloat(h * 5.0f, 0.0f, 1.0f));
                for (int leg = 2; leg < 4; ++leg) {
                    state.ragdollHipPitchVel[leg] += ((0.45f - state.ragdollHipPitch[leg]) * 20.0f - state.ragdollHipPitchVel[leg] * 6.5f) * h;
                    state.ragdollHipPitch[leg] = ClampFloat(state.ragdollHipPitch[leg] + state.ragdollHipPitchVel[leg] * h, -0.4f, 0.9f);
                    state.ragdollKneeBendVel[leg] += ((0.65f - state.ragdollKneeBend[leg]) * 22.0f - state.ragdollKneeBendVel[leg] * 6.5f) * h;
                    state.ragdollKneeBend[leg] = ClampFloat(state.ragdollKneeBend[leg] + state.ragdollKneeBendVel[leg] * h, 0.1f, 1.35f);
                }
            }
            else {
                for (int leg = 0; leg < 4; ++leg) {
                    const float legSide = (leg % 2 == 0) ? -1.0f : 1.0f;
                    const float isFront = (leg < 2) ? 1.0f : -1.0f;
                    const bool isDownSide = (legSide * sideSign > 0.0f);

                    // Up-side legs droop downward toward ground; down-side legs splay flat along ground plane
                    float targetHipRoll = isDownSide
                        ? (-sideSign * 0.14f * rollFrac)
                        : (-sideSign * 0.68f * rollFrac);
                    float targetHipPitch = isFront * (isDownSide ? 0.38f : 0.52f);
                    float targetKneeBend = isDownSide ? 0.42f : 0.72f;

                    state.ragdollHipRollVel[leg] += ((targetHipRoll - state.ragdollHipRoll[leg]) * 24.0f - state.ragdollHipRollVel[leg] * 6.8f) * h;
                    state.ragdollHipRoll[leg] = ClampFloat(state.ragdollHipRoll[leg] + state.ragdollHipRollVel[leg] * h, -1.15f, 1.15f);

                    state.ragdollHipPitchVel[leg] += ((targetHipPitch - state.ragdollHipPitch[leg]) * 22.0f - state.ragdollHipPitchVel[leg] * 6.5f) * h;
                    state.ragdollHipPitch[leg] = ClampFloat(state.ragdollHipPitch[leg] + state.ragdollHipPitchVel[leg] * h, -0.85f, 1.15f);

                    state.ragdollKneeBendVel[leg] += ((targetKneeBend - state.ragdollKneeBend[leg]) * 24.0f - state.ragdollKneeBendVel[leg] * 6.8f) * h;
                    state.ragdollKneeBend[leg] = ClampFloat(state.ragdollKneeBend[leg] + state.ragdollKneeBendVel[leg] * h, 0.12f, 1.45f);
                }
            }
        }

        // Sleep optimization once corpse has settled on ground
        if (state.ragdollTimer > 1.15f &&
            state.ragdollRootZ <= minRootZ + 0.005f &&
            std::abs(state.ragdollRollVel) < 0.08f &&
            std::abs(state.ragdollHeadYawVel) < 0.08f) {
            state.ragdollSettled = true;
        }
    }

    void ProceduralAnimator::ComputeRagdollSkinMatrices(
        const AnimalAnimState& state,
        const SpeciesDescriptor& desc,
        const SpeciesMeshTemplate& tpl,
        std::array<Mat4, BONE_COUNT>& outSkinMatrices) {

        std::array<Mat4, BONE_COUNT> worldBones{};
        for (int i = 0; i < BONE_COUNT; ++i) worldBones[i] = Mat4::Identity();

        Vec3 U = state.surfaceNormal.Normalized();
        Vec3 F = ProjectOntoPlane(state.forwardDir, U);
        Vec3 R = Vec3::Cross(F, U).Normalized();

        // Local ground-plane space where ground surface is z = 0
        const float bindRootZ = tpl.bindBonePositions[BONE_ROOT].z;
        const float rootOffsetZ = state.ragdollRootZ - bindRootZ;

        Mat4 groundBasis = Mat4::FromBasis(R, F, U, state.position, state.scale);
        Mat4 localRoot =
            Mat4::Translation(tpl.bindBonePositions[BONE_ROOT] * -1.0f) *
            Mat4::RotationY(state.ragdollRoll) *
            Mat4::RotationX(state.ragdollPitch) *
            Mat4::Translation({ tpl.bindBonePositions[BONE_ROOT].x, tpl.bindBonePositions[BONE_ROOT].y, bindRootZ + rootOffsetZ });

        auto rotateAroundPivot = [](const Vec3& pivot, const Mat4& rot) -> Mat4 {
            return Mat4::Translation(pivot * -1.0f) * rot * Mat4::Translation(pivot);
            };

        // Ground-contact angular resolver: raises joint rotation if a distal point dips below minZ in local ground space
        auto clampDistalPointAboveGround = [&](
            const Vec3& pivotBind,
            const Mat4& parentM,
            const Vec3& distalBind,
            float minZ,
            float& inoutRoll,
            float& inoutPitch) {
                for (int iter = 0; iter < 3; ++iter) {
                    Mat4 m = rotateAroundPivot(pivotBind, Mat4::RotationY(inoutRoll) * Mat4::RotationX(inoutPitch)) * parentM;
                    Vec3 pt = m.TransformPoint(distalBind);
                    if (pt.z >= minZ) break;

                    Vec3 pivWorld = parentM.TransformPoint(pivotBind);
                    float armLen = (pt - pivWorld).Length();
                    if (armLen < 0.01f) armLen = 0.01f;
                    float corrAngle = ClampFloat((minZ - pt.z) / armLen, 0.02f, 0.45f);

                    // Test which roll direction lifts the distal point above ground
                    Mat4 mPlus = rotateAroundPivot(pivotBind, Mat4::RotationY(inoutRoll + corrAngle) * Mat4::RotationX(inoutPitch)) * parentM;
                    Mat4 mMinus = rotateAroundPivot(pivotBind, Mat4::RotationY(inoutRoll - corrAngle) * Mat4::RotationX(inoutPitch)) * parentM;
                    if (mPlus.TransformPoint(distalBind).z >= mMinus.TransformPoint(distalBind).z) {
                        inoutRoll += corrAngle;
                    }
                    else {
                        inoutRoll -= corrAngle;
                    }
                }
            };

        worldBones[BONE_ROOT] = localRoot;

        worldBones[BONE_SPINE_MID] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_SPINE_MID], Mat4::RotationZ(state.ragdollSpineYaw)) *
            worldBones[BONE_ROOT];

        worldBones[BONE_CHEST] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_CHEST], Mat4::RotationZ(state.ragdollChestYaw)) *
            worldBones[BONE_SPINE_MID];

        // Neck & Head with ground contact clamp
        float neckYaw = state.ragdollNeckYaw;
        float neckPitch = state.ragdollNeckPitch;
        const float sideSign = (state.deathRollSign >= 0.0f) ? 1.0f : -1.0f;
        const float headFloorZ = desc.headRadius * 0.88f;

        for (int iter = 0; iter < 3; ++iter) {
            worldBones[BONE_NECK] =
                rotateAroundPivot(tpl.bindBonePositions[BONE_NECK],
                    Mat4::RotationZ(neckYaw) * Mat4::RotationX(neckPitch)) *
                worldBones[BONE_CHEST];
            Vec3 neckPt = worldBones[BONE_NECK].TransformPoint(tpl.bindBonePositions[BONE_HEAD]);
            if (neckPt.z >= headFloorZ) break;
            neckYaw += sideSign * 0.14f;
        }

        float headYaw = state.ragdollHeadYaw;
        float headPitch = state.ragdollHeadPitch;
        Vec3 snoutBind = tpl.bindBonePositions[BONE_HEAD] + Vec3{ 0.0f, desc.headLength * 0.55f + desc.snoutLength, -desc.headRadius * 0.15f };

        for (int iter = 0; iter < 3; ++iter) {
            worldBones[BONE_HEAD] =
                rotateAroundPivot(tpl.bindBonePositions[BONE_HEAD],
                    Mat4::RotationZ(headYaw) * Mat4::RotationX(headPitch)) *
                worldBones[BONE_NECK];
            Vec3 headPt = worldBones[BONE_HEAD].TransformPoint(tpl.bindBonePositions[BONE_HEAD]);
            Vec3 snoutPt = worldBones[BONE_HEAD].TransformPoint(snoutBind);
            if (headPt.z >= headFloorZ && snoutPt.z >= desc.headRadius * 0.45f) break;
            headYaw += sideSign * 0.15f;
        }
        worldBones[BONE_JAW_EAR] = worldBones[BONE_HEAD];

        // Tail with ground contact clamp
        float tailBaseYaw = state.ragdollTailBaseYaw;
        float tailTipYaw = state.ragdollTailTipYaw;
        const float tailFloorZ = desc.tailRadius * 0.65f;
        for (int iter = 0; iter < 3; ++iter) {
            worldBones[BONE_TAIL_BASE] =
                rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_BASE], Mat4::RotationZ(tailBaseYaw)) *
                worldBones[BONE_ROOT];
            Vec3 tailMidPt = worldBones[BONE_TAIL_BASE].TransformPoint(tpl.bindBonePositions[BONE_TAIL_TIP]);
            if (tailMidPt.z >= tailFloorZ) break;
            tailBaseYaw -= sideSign * 0.16f;
        }

        Vec3 tailEndBind = tpl.bindBonePositions[BONE_TAIL_BASE] + Vec3{ 0.0f, -desc.tailLength, 0.0f };
        for (int iter = 0; iter < 3; ++iter) {
            worldBones[BONE_TAIL_TIP] =
                rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_TIP], Mat4::RotationZ(tailTipYaw)) *
                worldBones[BONE_TAIL_BASE];
            Vec3 tailEndPt = worldBones[BONE_TAIL_TIP].TransformPoint(tailEndBind);
            if (tailEndPt.z >= tailFloorZ * 0.7f) break;
            tailTipYaw -= sideSign * 0.18f;
        }

        if (desc.isSerpentine) {
            for (int i = 0; i < BONE_COUNT; ++i) {
                outSkinMatrices[i] = worldBones[i] * groundBasis;
            }
            return;
        }

        if (desc.isAvian) {
            float foldRoll = state.wingFoldBlend * 0.95f;
            float foldYaw = state.wingFoldBlend * 0.55f;
            // Upper wing droops downward toward ground; lower wing rests flat on ground
            float lRoll = foldRoll + ((sideSign > 0.0f) ? 0.42f : -0.15f);
            float lPitch = 0.0f;
            float rRoll = -foldRoll + ((sideSign < 0.0f) ? -0.42f : 0.15f);
            float rPitch = 0.0f;

            Vec3 lTipBind = tpl.bindBonePositions[BONE_FL_HIP] + Vec3{ -desc.earLength, -desc.bodyLength * 0.14f, 0.0f };
            Vec3 rTipBind = tpl.bindBonePositions[BONE_FR_HIP] + Vec3{ desc.earLength, -desc.bodyLength * 0.14f, 0.0f };
            Mat4 lWingParent = rotateAroundPivot(tpl.bindBonePositions[BONE_FL_HIP], Mat4::RotationZ(foldYaw)) * worldBones[BONE_CHEST];
            Mat4 rWingParent = rotateAroundPivot(tpl.bindBonePositions[BONE_FR_HIP], Mat4::RotationZ(-foldYaw)) * worldBones[BONE_CHEST];

            clampDistalPointAboveGround(tpl.bindBonePositions[BONE_FL_HIP], lWingParent, lTipBind, 0.015f, lRoll, lPitch);
            clampDistalPointAboveGround(tpl.bindBonePositions[BONE_FR_HIP], rWingParent, rTipBind, 0.015f, rRoll, rPitch);

            worldBones[BONE_FL_HIP] = rotateAroundPivot(tpl.bindBonePositions[BONE_FL_HIP], Mat4::RotationY(lRoll) * Mat4::RotationX(lPitch)) * lWingParent;
            worldBones[BONE_FL_KNEE] = rotateAroundPivot(tpl.bindBonePositions[BONE_FL_KNEE], Mat4::RotationY(sideSign * 0.28f)) * worldBones[BONE_FL_HIP];
            worldBones[BONE_FR_HIP] = rotateAroundPivot(tpl.bindBonePositions[BONE_FR_HIP], Mat4::RotationY(rRoll) * Mat4::RotationX(rPitch)) * rWingParent;
            worldBones[BONE_FR_KNEE] = rotateAroundPivot(tpl.bindBonePositions[BONE_FR_KNEE], Mat4::RotationY(sideSign * 0.28f)) * worldBones[BONE_FR_HIP];

            for (int leg = 2; leg < 4; ++leg) {
                BoneIndex hIdx = (leg == 2) ? BONE_BL_HIP : BONE_BR_HIP;
                BoneIndex kIdx = (leg == 2) ? BONE_BL_KNEE : BONE_BR_KNEE;
                float hipRoll = 0.0f;
                float hipPitch = state.ragdollHipPitch[leg];
                Vec3 footBind{ tpl.bindBonePositions[kIdx].x, tpl.bindBonePositions[kIdx].y, 0.0f };
                clampDistalPointAboveGround(tpl.bindBonePositions[hIdx], worldBones[BONE_ROOT], footBind, 0.01f, hipRoll, hipPitch);
                worldBones[hIdx] = rotateAroundPivot(tpl.bindBonePositions[hIdx], Mat4::RotationY(hipRoll) * Mat4::RotationX(hipPitch)) * worldBones[BONE_ROOT];
                worldBones[kIdx] = rotateAroundPivot(tpl.bindBonePositions[kIdx], Mat4::RotationX(-state.ragdollKneeBend[leg])) * worldBones[hIdx];
            }
        }
        else {
            const BoneIndex hipBones[4] = { BONE_FL_HIP, BONE_FR_HIP, BONE_BL_HIP, BONE_BR_HIP };
            const BoneIndex kneeBones[4] = { BONE_FL_KNEE, BONE_FR_KNEE, BONE_BL_KNEE, BONE_BR_KNEE };
            const float limbFloorZ = (desc.legRadius > 0.01f) ? desc.legRadius : 0.01f;

            for (int leg = 0; leg < 4; ++leg) {
                BoneIndex hIdx = hipBones[leg];
                BoneIndex kIdx = kneeBones[leg];
                Mat4 hipParent = (leg < 2) ? worldBones[BONE_CHEST] : worldBones[BONE_ROOT];

                float hipRoll = state.ragdollHipRoll[leg];
                float hipPitch = state.ragdollHipPitch[leg];
                float kneeBend = state.ragdollKneeBend[leg];

                // Clamp knee joint above ground plane
                clampDistalPointAboveGround(
                    tpl.bindBonePositions[hIdx], hipParent,
                    tpl.bindBonePositions[kIdx], limbFloorZ,
                    hipRoll, hipPitch
                );

                worldBones[hIdx] = rotateAroundPivot(
                    tpl.bindBonePositions[hIdx],
                    Mat4::RotationY(hipRoll) * Mat4::RotationX(hipPitch)
                ) * hipParent;

                // Clamp paw tip above ground plane
                Vec3 pawBind{ tpl.bindBonePositions[kIdx].x, tpl.bindBonePositions[kIdx].y, 0.0f };
                float kneeRoll = 0.0f;
                float kneePitch = -kneeBend;
                clampDistalPointAboveGround(
                    tpl.bindBonePositions[kIdx], worldBones[hIdx],
                    pawBind, limbFloorZ * 0.85f,
                    kneeRoll, kneePitch
                );

                worldBones[kIdx] = rotateAroundPivot(
                    tpl.bindBonePositions[kIdx],
                    Mat4::RotationY(kneeRoll) * Mat4::RotationX(kneePitch)
                ) * worldBones[hIdx];
            }
        }

        // Convert all bones from local ground-plane space into world space
        for (int i = 0; i < BONE_COUNT; ++i) {
            outSkinMatrices[i] = worldBones[i] * groundBasis;
        }
    }

    void ProceduralAnimator::ComputeAvianSkinMatrices(
        const AnimalAnimState& state,
        const SpeciesDescriptor& desc,
        const SpeciesMeshTemplate& tpl,
        std::array<Mat4, BONE_COUNT>& outSkinMatrices) {

        std::array<Mat4, BONE_COUNT> worldBones{};
        for (int i = 0; i < BONE_COUNT; ++i) worldBones[i] = Mat4::Identity();

        const float normLenSq = state.surfaceNormal.LengthSq();
        Vec3 U = (std::abs(normLenSq - 1.0f) < 1e-3f) ? state.surfaceNormal : state.surfaceNormal.Normalized();
        Vec3 F = ProjectOntoPlane(state.forwardDir, U);
        Vec3 R = Vec3::Cross(F, U).Normalized();

        const bool isGroundMoving = (!state.isAirborne && state.speed > 0.03f);
        // Small songbirds (Sparrow) hop with both feet; larger birds (Pigeon, Crow) strut with alternating steps
        const bool isHopperSpecies = (desc.bodyLength < 0.21f);

        float walkBobZ = 0.0f;
        float walkWaddleRoll = 0.0f;
        float walkBodyPitch = 0.0f;
        float walkHeadBobPitch = 0.0f;
        float walkTailBobPitch = 0.0f;

        if (isGroundMoving) {
            if (isHopperSpecies) {
                float hopArc = std::abs(std::sin(state.gaitPhase));
                walkBobZ = std::pow(hopArc, 0.75f) * 0.048f;
                walkBodyPitch = std::cos(state.gaitPhase) * 0.14f;
                walkTailBobPitch = -std::sin(state.gaitPhase) * 0.22f;
            }
            else {
                // Pigeon/Crow alternating strut with double-step vertical bob and head thrust
                walkBobZ = std::abs(std::sin(state.gaitPhase)) * 0.012f;
                walkWaddleRoll = std::sin(state.gaitPhase) * 0.085f;
                walkBodyPitch = std::cos(state.gaitPhase * 2.0f) * 0.045f;
                walkHeadBobPitch = -std::sin(state.gaitPhase * 2.0f) * 0.26f;
                walkTailBobPitch = std::sin(state.gaitPhase * 2.0f) * 0.12f;
            }
        }

        auto rotateAroundPivot = [](const Vec3& pivot, const Mat4& rot) -> Mat4 {
            return Mat4::Translation(pivot * -1.0f) * rot * Mat4::Translation(pivot);
            };

        float breathZ = std::sin(state.breathPhase) * 0.004f;
        Mat4 pitchBank = rotateAroundPivot(
            tpl.bindBonePositions[BONE_ROOT],
            Mat4::RotationY(state.flightBank + walkWaddleRoll) *
            Mat4::RotationX(state.flightPitch + walkBodyPitch + state.hitFlinchBlend * 0.35f)
        );
        Mat4 basis = Mat4::FromBasis(R, F, U, state.position + U * ((walkBobZ + breathZ) * state.scale), state.scale);
        Mat4 rootTransform = pitchBank * basis;

        worldBones[BONE_ROOT] = rootTransform;
        worldBones[BONE_SPINE_MID] = worldBones[BONE_ROOT];
        worldBones[BONE_CHEST] = worldBones[BONE_ROOT];

        float peckMotion = (state.neckLowerBlend > 0.05f && !state.isAirborne)
            ? (0.5f + 0.5f * std::sin(state.peckPhase)) * 0.35f * state.neckLowerBlend
            : 0.0f;
        float neckDownPitch = -state.neckLowerBlend * 1.15f - peckMotion + walkHeadBobPitch;

        worldBones[BONE_NECK] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_NECK],
                Mat4::RotationZ(state.headLookYaw * 0.45f) * Mat4::RotationX(state.headLookPitch * 0.45f + neckDownPitch * 0.72f)) *
            worldBones[BONE_CHEST];

        worldBones[BONE_HEAD] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_HEAD],
                Mat4::RotationZ(state.headLookYaw * 0.55f) * Mat4::RotationX(state.headLookPitch * 0.55f + neckDownPitch * 0.35f - walkHeadBobPitch * 0.45f)) *
            worldBones[BONE_NECK];

        worldBones[BONE_JAW_EAR] = worldBones[BONE_HEAD];

        float tailPitch = (state.isAirborne ? -0.18f : (state.neckLowerBlend * 0.35f)) + walkTailBobPitch;
        worldBones[BONE_TAIL_BASE] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_BASE], Mat4::RotationX(tailPitch) * Mat4::RotationZ(state.tailSwingAngle * 0.4f)) *
            worldBones[BONE_ROOT];
        worldBones[BONE_TAIL_TIP] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_TIP], Mat4::RotationX(tailPitch * 0.5f)) *
            worldBones[BONE_TAIL_BASE];

        float flapAngle = state.isAirborne ? (std::sin(state.wingFlapPhase) * 0.72f) : (state.hitFlinchBlend * 0.45f);
        float foldRoll = state.wingFoldBlend * 1.28f;
        float foldYaw = state.wingFoldBlend * 0.75f;

        worldBones[BONE_FL_HIP] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_FL_HIP],
                Mat4::RotationZ(foldYaw) * Mat4::RotationY(foldRoll - flapAngle)) *
            worldBones[BONE_CHEST];
        worldBones[BONE_FL_KNEE] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_FL_KNEE],
                Mat4::RotationY(-flapAngle * 0.45f)) *
            worldBones[BONE_FL_HIP];

        worldBones[BONE_FR_HIP] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_FR_HIP],
                Mat4::RotationZ(-foldYaw) * Mat4::RotationY(-foldRoll + flapAngle)) *
            worldBones[BONE_CHEST];
        worldBones[BONE_FR_KNEE] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_FR_KNEE],
                Mat4::RotationY(flapAngle * 0.45f)) *
            worldBones[BONE_FR_HIP];

        // Bird left & right legs with active knee articulation
        for (int side = 0; side < 2; ++side) {
            BoneIndex hIdx = (side == 0) ? BONE_BL_HIP : BONE_BR_HIP;
            BoneIndex kIdx = (side == 0) ? BONE_BL_KNEE : BONE_BR_KNEE;

            float hipPitch = 0.0f;
            float kneeBend = 0.12f;

            if (state.isAirborne) {
                hipPitch = -1.15f;
                kneeBend = 1.25f;
            }
            else if (isGroundMoving) {
                float legPhase = state.gaitPhase + (isHopperSpecies ? 0.0f : (side == 0 ? 0.0f : kPi));
                float sinP = std::sin(legPhase);
                float cosP = std::cos(legPhase);
                if (isHopperSpecies) {
                    hipPitch = sinP * 0.42f;
                    kneeBend = 0.18f + ClampFloat(-sinP, 0.0f, 1.0f) * 0.65f;
                }
                else {
                    hipPitch = sinP * 0.56f;
                    float swingLift = ClampFloat(cosP, 0.0f, 1.0f);
                    kneeBend = 0.14f + swingLift * 0.78f;
                }
            }

            worldBones[hIdx] = rotateAroundPivot(tpl.bindBonePositions[hIdx], Mat4::RotationX(hipPitch)) * worldBones[BONE_ROOT];
            worldBones[kIdx] = rotateAroundPivot(tpl.bindBonePositions[kIdx], Mat4::RotationX(-kneeBend)) * worldBones[hIdx];
        }

        outSkinMatrices = worldBones;
    }

    void ProceduralAnimator::ComputeSerpentineSkinMatrices(
        const AnimalAnimState& state,
        const SpeciesDescriptor& desc,
        const SpeciesMeshTemplate& tpl,
        std::array<Mat4, BONE_COUNT>& outSkinMatrices) {

        std::array<Mat4, BONE_COUNT> worldBones{};
        for (int i = 0; i < BONE_COUNT; ++i) {
            worldBones[i] = Mat4::Identity();
        }

        const float normLenSq = state.surfaceNormal.LengthSq();
        Vec3 U = (std::abs(normLenSq - 1.0f) < 1e-3f) ? state.surfaceNormal : state.surfaceNormal.Normalized();
        Vec3 F = ProjectOntoPlane(state.forwardDir, U);
        Vec3 R = Vec3::Cross(F, U).Normalized();

        const float speedFactor = ClampFloat(state.speed / (desc.moveSpeedRun > 0.1f ? desc.moveSpeedRun : 1.0f), 0.0f, 1.30f);
        const float moveBlend = ClampFloat(state.speed / 0.30f, 0.0f, 1.0f) * (1.0f - state.restBlend);
        const float coilBlend = (1.0f - moveBlend) * (1.0f - state.hitFlinchBlend * 0.45f);
        const bool hasActiveLook = (std::abs(state.headLookYaw) > 0.04f || std::abs(state.idleWanderLookYaw) > 0.04f);
        const bool isAlertOrFleeing = (hasActiveLook && state.speed < 0.12f) || (speedFactor > 0.70f) || (state.hitFlinchBlend > 0.05f);

        auto rotateAroundPivot = [](const Vec3& pivot, const Mat4& rot) -> Mat4 {
            return Mat4::Translation(pivot * -1.0f) * rot * Mat4::Translation(pivot);
            };

        // Traveling sinusoidal lateral wave from neck -> chest -> spine -> root -> tail
        const float wavePhase = state.gaitPhase;
        const float waveAmp = LerpFloat(0.24f, 0.46f, speedFactor) * moveBlend;
        const float lateralRootOffset = std::sin(wavePhase) * 0.030f * desc.bodyLength * moveBlend;
        const float flinchLift = state.hitFlinchBlend * 0.035f;

        Mat4 basis = Mat4::FromBasis(
            R, F, U,
            state.position + R * (lateralRootOffset * state.scale) + U * (flinchLift * state.scale),
            state.scale
        );

        const float rootYaw = std::cos(wavePhase) * waveAmp * 0.58f + coilBlend * 0.34f;
        worldBones[BONE_ROOT] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_ROOT], Mat4::RotationZ(rootYaw)) *
            basis;

        const float spineYaw = std::sin(wavePhase - 0.95f) * waveAmp * 0.92f + coilBlend * 0.56f;
        worldBones[BONE_SPINE_MID] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_SPINE_MID], Mat4::RotationZ(spineYaw)) *
            worldBones[BONE_ROOT];

        const float chestYaw = std::sin(wavePhase - 1.90f) * waveAmp * 1.02f + coilBlend * 0.60f;
        worldBones[BONE_CHEST] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_CHEST], Mat4::RotationZ(chestYaw)) *
            worldBones[BONE_SPINE_MID];

        // Neck & Head: counter-steer against body wave so head stays stabilized toward travel/look target
        const float neckYaw = std::sin(wavePhase - 2.75f) * waveAmp * 0.80f - coilBlend * 0.44f + state.headLookYaw * 0.45f;
        const float neckPitch = coilBlend * 0.16f + state.headLookPitch * 0.45f + state.hitFlinchBlend * 0.25f;
        worldBones[BONE_NECK] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_NECK],
                Mat4::RotationZ(neckYaw) * Mat4::RotationX(neckPitch)) *
            worldBones[BONE_CHEST];

        const float headYaw = -neckYaw * 0.52f + state.headLookYaw * 0.55f;
        const float headPitch = -coilBlend * 0.12f + state.headLookPitch * 0.55f;
        worldBones[BONE_HEAD] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_HEAD],
                Mat4::RotationZ(headYaw) * Mat4::RotationX(headPitch)) *
            worldBones[BONE_NECK];

        worldBones[BONE_JAW_EAR] = worldBones[BONE_HEAD];

        // Tail propagation + high-frequency rattle warning vibration
        const bool isRattler = (desc.id == SpeciesId::DesertRattlesnake);
        const float rattleOsc = (isAlertOrFleeing && isRattler)
            ? (std::sin(state.peckPhase * 5.2f) * 0.24f)
            : (isAlertOrFleeing ? (std::sin(state.peckPhase * 3.8f) * 0.12f) : 0.0f);
        const float rattleLift = (isAlertOrFleeing && isRattler) ? 0.26f : 0.0f;

        const float tailBaseYaw = std::sin(wavePhase + 1.05f) * waveAmp * 1.12f - coilBlend * 0.66f;
        worldBones[BONE_TAIL_BASE] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_BASE],
                Mat4::RotationZ(tailBaseYaw) * Mat4::RotationX(rattleLift)) *
            worldBones[BONE_ROOT];

        const float tailTipYaw = std::sin(wavePhase + 2.15f) * waveAmp * 1.32f - coilBlend * 0.76f + rattleOsc;
        worldBones[BONE_TAIL_TIP] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_TIP],
                Mat4::RotationZ(tailTipYaw) * Mat4::RotationX(rattleLift * 0.5f)) *
            worldBones[BONE_TAIL_BASE];

        for (int b = BONE_FL_HIP; b <= BONE_BR_KNEE; ++b) {
            worldBones[b] = worldBones[BONE_ROOT];
        }

        outSkinMatrices = worldBones;
    }

    void ProceduralAnimator::ComputeSkinMatrices(
        const AnimalAnimState& state,
        const SpeciesDescriptor& desc,
        const SpeciesMeshTemplate& tpl,
        std::array<Mat4, BONE_COUNT>& outSkinMatrices) {

        if (state.deathBlend > 0.5f && state.ragdollInitialized) {
            ComputeRagdollSkinMatrices(state, desc, tpl, outSkinMatrices);
            return;
        }

        if (desc.isAvian) {
            ComputeAvianSkinMatrices(state, desc, tpl, outSkinMatrices);
            return;
        }

        if (desc.isSerpentine) {
            ComputeSerpentineSkinMatrices(state, desc, tpl, outSkinMatrices);
            return;
        }

        std::array<Mat4, BONE_COUNT> worldBones{};
        for (int i = 0; i < BONE_COUNT; ++i) {
            worldBones[i] = Mat4::Identity();
        }

        float speedFactor = ClampFloat(state.speed / (desc.moveSpeedRun > 0.1f ? desc.moveSpeedRun : 1.0f), 0.0f, 1.2f);
        bool isMoving = (!state.isAirborne && state.speed > 0.04f && state.restBlend < 0.3f);

        Vec3 U = state.surfaceNormal.Normalized();
        Vec3 F = ProjectOntoPlane(state.forwardDir, U);
        Vec3 R = Vec3::Cross(F, U).Normalized();

        float standingZ = desc.shoulderHeight;
        float restingZ = desc.chestRadiusZ * 0.85f;
        float targetRootOffsetZ = LerpFloat(0.0f, restingZ - standingZ, state.restBlend);

        float strideBob = isMoving ? (std::abs(std::sin(state.gaitPhase)) * 0.030f * desc.shoulderHeight * (0.4f + speedFactor)) : 0.0f;
        float breathBob = std::sin(state.breathPhase) * 0.008f * desc.shoulderHeight;
        float flinchDrop = -state.hitFlinchBlend * (0.14f * desc.shoulderHeight);
        float totalLocalZ = (targetRootOffsetZ + strideBob + breathBob + flinchDrop) * state.scale;

        float turnBank = isMoving ? ClampFloat(-state.angularVel * speedFactor * 0.06f, -0.18f, 0.18f) : 0.0f;
        float bodyRoll = state.sleepBlend * 0.28f + turnBank;
        float flinchPitch = state.hitFlinchBlend * 0.24f;

        auto rotateAroundPivot = [](const Vec3& pivot, const Mat4& rot) -> Mat4 {
            return Mat4::Translation(pivot * -1.0f) * rot * Mat4::Translation(pivot);
            };

        Mat4 basis = Mat4::FromBasis(R, F, U, state.position + U * totalLocalZ, state.scale);
        Mat4 rootTransform = rotateAroundPivot(
            tpl.bindBonePositions[BONE_ROOT],
            Mat4::RotationY(bodyRoll) * Mat4::RotationX(flinchPitch)
        ) * basis;

        float lateralSwayAmp = desc.isReptile ? 0.25f : 0.045f;
        float spineSway = (isMoving ? std::sin(state.gaitPhase) * lateralSwayAmp * (0.3f + speedFactor) : 0.0f)
            + state.sleepBlend * 0.22f;
        float spinePitch = (isMoving ? std::cos(state.gaitPhase * 2.0f) * 0.05f * speedFactor : std::sin(state.breathPhase) * 0.015f)
            + state.hitFlinchBlend * 0.28f;

        worldBones[BONE_ROOT] = rootTransform;
        worldBones[BONE_SPINE_MID] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_SPINE_MID], Mat4::RotationZ(spineSway) * Mat4::RotationX(spinePitch)) *
            worldBones[BONE_ROOT];

        float chestDip = -state.neckLowerBlend * 0.16f - state.hitFlinchBlend * 0.18f;
        worldBones[BONE_CHEST] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_CHEST], Mat4::RotationZ(-spineSway * 0.8f + state.sleepBlend * 0.18f) * Mat4::RotationX(-spinePitch * 0.7f + chestDip)) *
            worldBones[BONE_SPINE_MID];

        float headBob = isMoving ? -std::sin(state.gaitPhase * 2.0f) * 0.06f * speedFactor : 0.0f;
        float sniffOsc = (state.neckLowerBlend > 0.1f) ? (std::sin(state.peckPhase) * 0.08f * state.neckLowerBlend) : 0.0f;
        float neckPitch = -state.neckLowerBlend * 0.82f - state.sleepBlend * 0.45f
            + sniffOsc
            + state.hitFlinchBlend * 0.42f;
        float headPitch = -state.neckLowerBlend * 0.35f - state.sleepBlend * 0.35f
            - sniffOsc * 0.5f
            - state.hitFlinchBlend * 0.25f;
        float sleepCurlYaw = state.sleepBlend * 0.55f;

        worldBones[BONE_NECK] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_NECK],
                Mat4::RotationZ(state.headLookYaw * 0.45f + sleepCurlYaw * 0.5f) *
                Mat4::RotationX(state.headLookPitch * 0.45f + headBob + neckPitch)) *
            worldBones[BONE_CHEST];

        worldBones[BONE_HEAD] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_HEAD],
                Mat4::RotationZ(state.headLookYaw * 0.55f + sleepCurlYaw * 0.5f) *
                Mat4::RotationX(state.headLookPitch * 0.55f + headPitch)) *
            worldBones[BONE_NECK];

        worldBones[BONE_JAW_EAR] = worldBones[BONE_HEAD];

        float tailCrawl = desc.isReptile ? (-spineSway * 1.45f) : 0.0f;
        float tailCurl = state.sleepBlend * 0.75f;
        float tailTuckPitch = -state.hitFlinchBlend * 0.65f;

        worldBones[BONE_TAIL_BASE] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_BASE],
                Mat4::RotationZ(state.tailSwingAngle * 0.6f + tailCrawl + tailCurl) * Mat4::RotationX(tailTuckPitch)) *
            worldBones[BONE_ROOT];

        worldBones[BONE_TAIL_TIP] =
            rotateAroundPivot(tpl.bindBonePositions[BONE_TAIL_TIP],
                Mat4::RotationZ(state.tailSwingAngle * 0.9f + tailCrawl * 1.2f + tailCurl * 0.85f) * Mat4::RotationX(tailTuckPitch * 0.5f)) *
            worldBones[BONE_TAIL_BASE];

        const float legPhases[4] = {
            0.0f,
            kPi,
            (speedFactor > 0.75f && !desc.isReptile) ? 0.35f : (kPi + 0.15f),
            (speedFactor > 0.75f && !desc.isReptile) ? (kPi + 0.35f) : 0.15f
        };
        const BoneIndex hipBones[4] = { BONE_FL_HIP, BONE_FR_HIP, BONE_BL_HIP, BONE_BR_HIP };
        const BoneIndex kneeBones[4] = { BONE_FL_KNEE, BONE_FR_KNEE, BONE_BL_KNEE, BONE_BR_KNEE };

        float swingAmp = isMoving ? (0.40f + speedFactor * 0.38f) : 0.0f;
        float totalLegLen = (desc.legUpperLen + desc.legLowerLen) * state.scale;

        for (int leg = 0; leg < 4; ++leg) {
            const float sideSign = (leg % 2 == 0) ? -1.0f : 1.0f;
            const bool isHind = (leg >= 2);
            float phase = state.gaitPhase + legPhases[leg];
            float sinP = std::sin(phase);
            float cosP = std::cos(phase);

            // Subtle athletic knee stance flexion even when standing idle
            float idleKneeFlex = desc.isReptile ? 0.08f : (0.14f + std::sin(state.breathPhase) * 0.02f);
            float hipPitch = sinP * swingAmp;
            float kneeBend = idleKneeFlex;

            if (isMoving) {
                if (cosP >= 0.0f) {
                    // Swing phase: active knee lift so paw clears the ground cleanly
                    float swingLift = std::sin(ClampFloat(cosP * 1.5707963f, 0.0f, 1.5707963f));
                    float hindDrive = (isHind && speedFactor > 0.72f) ? 1.22f : 1.0f;
                    kneeBend = idleKneeFlex + swingLift * (0.56f + speedFactor * 0.62f) * hindDrive;
                }
                else {
                    // Stance phase: shock-absorbing weight acceptance compression at mid-stance
                    float stanceYield = (1.0f - sinP * sinP) * (0.16f + speedFactor * 0.18f);
                    kneeBend = idleKneeFlex + stanceYield;
                }
            }

            if (state.hitFlinchBlend > 0.001f) {
                hipPitch += state.hitFlinchBlend * 0.28f;
                kneeBend += state.hitFlinchBlend * 0.52f;
            }

            // Bidirectional terrain IK: flexes knee when stepping up onto curbs/slopes, extends when stepping down
            float groundDiffZ = state.footGroundOffsetZ[leg];
            if (std::abs(groundDiffZ) > 0.008f && totalLegLen > 0.04f && state.restBlend < 0.3f) {
                if (groundDiffZ > 0.0f) {
                    float compressRatio = ClampFloat(groundDiffZ / totalLegLen, 0.0f, 0.52f);
                    float ikFlex = std::acos(1.0f - compressRatio);
                    hipPitch += ikFlex * 0.55f;
                    kneeBend += ikFlex * 1.15f;
                }
                else {
                    float extendRatio = ClampFloat((-groundDiffZ) / totalLegLen, 0.0f, 0.35f);
                    hipPitch -= extendRatio * 0.45f;
                    kneeBend = ClampFloat(kneeBend - extendRatio * 0.85f, 0.02f, 2.2f);
                }
            }

            if (state.isAirborne) {
                float isFront = (leg < 2) ? 1.0f : -1.0f;
                hipPitch = isFront * 0.58f;
                kneeBend = 0.88f;
            }

            if (state.restBlend > 0.001f) {
                float isFront = (leg < 2) ? 1.0f : -1.0f;
                hipPitch = LerpFloat(hipPitch, isFront * 1.18f, state.restBlend);
                kneeBend = LerpFloat(kneeBend, 1.92f, state.restBlend);
            }

            // Reptile sprawled gait: sideSign-corrected horizontal sweep + vertical step lift at elbow/knee
            Mat4 hipRot = desc.isReptile
                ? (Mat4::RotationZ(sideSign * sinP * swingAmp * 0.92f) *
                    Mat4::RotationY(-sideSign * (kneeBend - idleKneeFlex) * 0.55f))
                : Mat4::RotationX(hipPitch);

            Mat4 kneeRot = desc.isReptile
                ? Mat4::RotationY(sideSign * (kneeBend - idleKneeFlex) * 0.65f)
                : Mat4::RotationX(-kneeBend);

            BoneIndex hIdx = hipBones[leg];
            BoneIndex kIdx = kneeBones[leg];
            Mat4 parentBone = (leg < 2) ? worldBones[BONE_CHEST] : worldBones[BONE_ROOT];

            worldBones[hIdx] = rotateAroundPivot(tpl.bindBonePositions[hIdx], hipRot) * parentBone;
            worldBones[kIdx] = rotateAroundPivot(tpl.bindBonePositions[kIdx], kneeRot) * worldBones[hIdx];
        }

        outSkinMatrices = worldBones;
    }

} // namespace tf
