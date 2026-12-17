#pragma once
#include <cstdint>
#include "../Core/Types.h"

namespace tf {

    enum class RenderLOD : uint8_t {
        High = 0,
        Mid,
        Low
    };

    struct AnimalAnimState {
        Vec3 position{ 0.0f, 0.0f, 0.0f };
        Vec3 surfaceNormal{ 0.0f, 0.0f, 1.0f };
        Vec3 forwardDir{ 0.0f, 1.0f, 0.0f };
        float yaw = 0.0f;
        float speed = 0.0f;
        float angularVel = 0.0f;
        float scale = 1.0f;

        // Procedural cycle phases
        float gaitPhase = 0.0f;
        float breathPhase = 0.0f;
        float peckPhase = 0.0f;
        float wingFlapPhase = 0.0f;

        // Smooth posture & avian blends (0..1)
        float restBlend = 0.0f;
        float sleepBlend = 0.0f;
        float neckLowerBlend = 0.0f;
        float wingFoldBlend = 1.0f;

        // Damage & death procedural blends (0..1)
        float hitFlinchBlend = 0.0f;
        float deathBlend = 0.0f;
        float deathRollSign = 1.0f;

        // Avian flight orientation
        bool isAirborne = false;
        float flightPitch = 0.0f;
        float flightBank = 0.0f;

        // Tail damped spring
        float tailSwingAngle = 0.0f;
        float tailSwingVel = 0.0f;

        // Head look-at
        float headLookYaw = 0.0f;
        float headLookPitch = 0.0f;
        float idleWanderLookYaw = 0.0f;
        float idleWanderLookPitch = 0.0f;

        // 4-Foot terrain IK vertical offsets along surfaceNormal
        float footGroundOffsetZ[4]{ 0.0f, 0.0f, 0.0f, 0.0f };

        // Multi-bone articulated ragdoll state
        bool ragdollInitialized = false;
        bool ragdollSettled = false;
        float ragdollTimer = 0.0f;
        float ragdollRootZ = 0.0f;
        float ragdollRootVelZ = 0.0f;
        float ragdollRoll = 0.0f;
        float ragdollRollVel = 0.0f;
        float ragdollPitch = 0.0f;
        float ragdollPitchVel = 0.0f;
        float ragdollSpineYaw = 0.0f;
        float ragdollSpineYawVel = 0.0f;
        float ragdollChestYaw = 0.0f;
        float ragdollChestYawVel = 0.0f;
        float ragdollNeckYaw = 0.0f;
        float ragdollNeckYawVel = 0.0f;
        float ragdollNeckPitch = 0.0f;
        float ragdollNeckPitchVel = 0.0f;
        float ragdollHeadYaw = 0.0f;
        float ragdollHeadYawVel = 0.0f;
        float ragdollHeadPitch = 0.0f;
        float ragdollHeadPitchVel = 0.0f;
        float ragdollTailBaseYaw = 0.0f;
        float ragdollTailBaseYawVel = 0.0f;
        float ragdollTailTipYaw = 0.0f;
        float ragdollTailTipYawVel = 0.0f;
        float ragdollHipRoll[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
        float ragdollHipRollVel[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
        float ragdollHipPitch[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
        float ragdollHipPitchVel[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
        float ragdollKneeBend[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
        float ragdollKneeBendVel[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
    };

} // namespace tf