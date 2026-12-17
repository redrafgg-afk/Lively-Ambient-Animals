#include "plugin.h"
#include "CTimer.h"
#include "CCamera.h"
#include "Core/Config.h"
#include "World/AnimalManager.h"
#include "Render/AnimalRenderer.h"
#include "Render/AnimalLightTracker.h"
#include <algorithm>
#include <cstring>

using namespace plugin;

namespace {

tf::ModConfig g_Config;
tf::AnimalManager g_AnimalManager;
tf::AnimalRenderer g_AnimalRenderer;
bool g_Initialized = false;
uint32_t g_LastUpdateFrame = 0xFFFFFFFFu;

// 0x53E184 = call CVisibilityPlugins::RenderReallyDrawLastObjects (0x733800) inside RenderScene
constexpr uintptr_t kRenderHookAddr = 0x53E184;
constexpr uintptr_t kDefaultTargetAddr = 0x733800;
using RenderDrawLastFn = void(__cdecl*)();
RenderDrawLastFn g_OrigRenderDrawLast = nullptr;

// 0x86C0DC = CCivilianPed::Render vtable slot 13 (+0x34 on vtable 0x86C0A8)
constexpr uintptr_t kCivPedRenderVtableAddr = 0x86C0DC;
using EntityRenderFn = void(__thiscall*)(CEntity*);
EntityRenderFn g_OrigCivPedRender = nullptr;

// 0x5E7840 = call CShadows::StoreShadowForPedObject (0x706B40) inside CPed::Render
constexpr uintptr_t kPedShadowCallAddr = 0x5E7840;
constexpr uintptr_t kDefaultPedShadowAddr = 0x706B40;
using StorePedShadowFn = void(__cdecl*)(CEntity*, float, float, float, float, float, float);
StorePedShadowFn g_OrigStorePedShadow = nullptr;

// 0x85997C = CAEPedAudioEntity::Service vtable slot 1 (+0x04 on vtable 0x859978)
constexpr uintptr_t kPedAudioServiceVtableAddr = 0x85997C;
using PedAudioServiceFn = void(__thiscall*)(void*);
PedAudioServiceFn g_OrigPedAudioService = nullptr;

bool g_HooksInstalled = false;

const char* GetIniPath() {
    static char path[MAX_PATH]{};
    if (path[0] == '\0') {
        HMODULE hMod = nullptr;
        GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&GetIniPath),
            &hMod
        );
        GetModuleFileNameA(hMod, path, MAX_PATH);
        char* lastSlash = std::strrchr(path, '\\');
        char* lastFwdSlash = std::strrchr(path, '/');
        if (lastFwdSlash && (!lastSlash || lastFwdSlash > lastSlash)) {
            lastSlash = lastFwdSlash;
        }
        if (lastSlash) {
            char* fileStart = lastSlash + 1;
            size_t rem = MAX_PATH - static_cast<size_t>(fileStart - path);
            strcpy_s(fileStart, rem, "LivelyAmbientAnimals.ini");
        }
        else {
            strcpy_s(path, MAX_PATH, "LivelyAmbientAnimals.ini");
        }
    }
    return path;
}

void EnsureInitialized() {
    if (g_Initialized) return;
    g_Config = tf::ModConfig::LoadFromIni(GetIniPath());
    g_AnimalManager.Init(g_Config);
    g_AnimalRenderer.Init();
    tf::AnimalLightTracker::Init();
    g_Initialized = true;
}

void __cdecl OnRenderScene3D() {
    static bool s_InRender = false;
    if (s_InRender) {
        return;
    }
    s_InRender = true;

    if (g_OrigRenderDrawLast) {
        g_OrigRenderDrawLast();
    }

    if (g_Initialized && RwCameraGetCurrentCamera() != nullptr) {
        RwRenderStateSet(rwRENDERSTATEZTESTENABLE, reinterpret_cast<void*>(TRUE));
        RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(TRUE));
        const float maxRenderDist = (std::max)(g_Config.despawnDistance + 16.0f, 200.0f);
        g_AnimalRenderer.Render(g_AnimalManager, maxRenderDist);
    }

    s_InRender = false;
}

void __fastcall OnCivilianPedRender(CEntity* self, void* /*edx*/) {
    if (g_Initialized && g_AnimalManager.IsAnimalProxyPed(self)) {
        return;
    }
    if (g_OrigCivPedRender) {
        g_OrigCivPedRender(self);
    }
}

void __cdecl OnStoreShadowForPedObject(
    CEntity* ped,
    float dispX,
    float dispY,
    float frontX,
    float frontY,
    float sideX,
    float sideY
) {
    if (g_Initialized && g_AnimalManager.IsAnimalProxyPed(ped)) {
        return;
    }
    if (g_OrigStorePedShadow) {
        g_OrigStorePedShadow(ped, dispX, dispY, frontX, frontY, sideX, sideY);
    }
}

void __fastcall OnPedAudioService(void* audioEntity, void* /*edx*/) {
    if (audioEntity && g_Initialized) {
        CEntity* ownerBase = *reinterpret_cast<CEntity**>(reinterpret_cast<uintptr_t>(audioEntity) + 0x04);
        CEntity* ownerPed  = *reinterpret_cast<CEntity**>(reinterpret_cast<uintptr_t>(audioEntity) + 0x7C);
        if (g_AnimalManager.IsAnimalProxyPed(ownerBase) || g_AnimalManager.IsAnimalProxyPed(ownerPed)) {
            return;
        }
    }
    if (g_OrigPedAudioService) {
        g_OrigPedAudioService(audioEntity);
    }
}

void InstallHooksOnce() {
    if (g_HooksInstalled) {
        return;
    }

    // 1. 3D scene render hook at end of RenderScene
    uint8_t opcode = patch::GetUChar(kRenderHookAddr, false);
    uintptr_t ourRenderFn = reinterpret_cast<uintptr_t>(&OnRenderScene3D);
    if (opcode == 0xE8) {
        int32_t relOffset = patch::GetInt(kRenderHookAddr + 1, false);
        uintptr_t curTarget = kRenderHookAddr + 5 + static_cast<uintptr_t>(relOffset);
        if (curTarget != ourRenderFn) {
            g_OrigRenderDrawLast = reinterpret_cast<RenderDrawLastFn>(curTarget);
            patch::RedirectCall(kRenderHookAddr, OnRenderScene3D);
        }
    } else if (opcode == 0x90) {
        g_OrigRenderDrawLast = reinterpret_cast<RenderDrawLastFn>(kDefaultTargetAddr);
        patch::RedirectCall(kRenderHookAddr, OnRenderScene3D);
    }

    // 2. Skip CCivilianPed::Render on animal proxy peds (eliminates human mesh & human shadow card)
    uintptr_t curCivRender = patch::GetUInt(kCivPedRenderVtableAddr, false);
    uintptr_t ourCivRender = reinterpret_cast<uintptr_t>(&OnCivilianPedRender);
    if (curCivRender != ourCivRender) {
        g_OrigCivPedRender = reinterpret_cast<EntityRenderFn>(curCivRender);
        patch::SetUInt(kCivPedRenderVtableAddr, ourCivRender);
    }

    // 3. Guard CShadows::StoreShadowForPedObject against proxy peds
    uint8_t shadowOp = patch::GetUChar(kPedShadowCallAddr, false);
    uintptr_t ourShadowFn = reinterpret_cast<uintptr_t>(&OnStoreShadowForPedObject);
    if (shadowOp == 0xE8) {
        int32_t relOffset = patch::GetInt(kPedShadowCallAddr + 1, false);
        uintptr_t curTarget = kPedShadowCallAddr + 5 + static_cast<uintptr_t>(relOffset);
        if (curTarget != ourShadowFn) {
            g_OrigStorePedShadow = reinterpret_cast<StorePedShadowFn>(curTarget);
            patch::RedirectCall(kPedShadowCallAddr, OnStoreShadowForPedObject);
        }
    } else if (shadowOp == 0x90) {
        g_OrigStorePedShadow = reinterpret_cast<StorePedShadowFn>(kDefaultPedShadowAddr);
        patch::RedirectCall(kPedShadowCallAddr, OnStoreShadowForPedObject);
    }

    // 4. Silence human footsteps and ped foley audio on proxy peds
    uintptr_t curAudioFn = patch::GetUInt(kPedAudioServiceVtableAddr, false);
    uintptr_t ourAudioFn = reinterpret_cast<uintptr_t>(&OnPedAudioService);
    if (curAudioFn != ourAudioFn) {
        g_OrigPedAudioService = reinterpret_cast<PedAudioServiceFn>(curAudioFn);
        patch::SetUInt(kPedAudioServiceVtableAddr, ourAudioFn);
    }

    g_HooksInstalled = true;
}

} // namespace

class AnimalProjectPlugin {
public:
    AnimalProjectPlugin() {
        Events::initGameEvent += [] {
            EnsureInitialized();
            InstallHooksOnce();
        };

        Events::processScriptsEvent += [] {
            if (!g_Initialized) {
                EnsureInitialized();
            }
            InstallHooksOnce();

            uint32_t frame = CTimer::m_FrameCounter;
            if (frame == g_LastUpdateFrame) {
                return;
            }
            g_LastUpdateFrame = frame;

            float dt = CTimer::ms_fTimeStep / 50.0f;
            if (dt < 0.0f) dt = 0.0f;
            if (dt > 0.1f) dt = 0.1f;

            g_AnimalManager.Update(dt, g_Config);
            tf::AnimalLightTracker::Update(dt, TheCamera.GetPosition(), true);
        };

        Events::d3dLostEvent += [] {
            if (!g_Initialized) return;
            g_AnimalRenderer.Release();
        };

        Events::d3dResetEvent += [] {
            if (!g_Initialized) return;
            g_AnimalRenderer.Init();
        };

        Events::shutdownRwEvent += [] {
            if (!g_Initialized) return;
            g_AnimalRenderer.Release();
            tf::AnimalLightTracker::Shutdown();
            g_AnimalManager.Shutdown(g_Config);
            g_Initialized = false;
        };
    }
} g_AnimalProjectPlugin;
