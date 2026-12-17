#pragma once
#include <cstdint>
#include <cstddef>
#include "Types.h"

namespace tf {

    struct ModConfig {
        static constexpr size_t kBiomeCount = static_cast<size_t>(BiomeType::Count);
        static constexpr size_t kSpeciesCount = static_cast<size_t>(SpeciesId::Count);

        // Master toggles, manual write cut-off & SA-MP auto cut-off
        bool enableNativeFauna = true;       // Enables native CPed proxy integration in Singleplayer
        bool enableInteraction = true;       // Manual native engine/CPed write switch (0 = read-only AI mode like SA-MP cut-off)
        bool autoCutOffInSamp = true;        // Automatically disables all engine writes when SA-MP is detected
        bool biomeAutoSpawn = true;
        int maxActiveAnimals = 19;           // Global max simultaneous active animals (3/5 of 32)
        int minFreePedPoolSlots = 48;        // Keep free CPedPool slots reserved for missions & traffic
        float spawnRadiusMin = 90.0f;
        float spawnRadiusMax = 175.0f;
        float despawnDistance = 200.0f;
        float corpsePersistSeconds = 35.0f;  // Duration dead animals remain on ground with blood pool

        // Rendering & LOD tuning
        float maxRenderDistance = 200.0f;
        float lodMidDistance = 48.0f;
        float lodLowDistance = 98.0f;
        bool enableShadows = false;

        // Per-biome max active animal overrides (-1 = use global MaxActiveAnimals, 0 = disable biome)
        int biomeMaxAnimals[kBiomeCount]{ -1, -1, -1 };

        // Per-biome spawn weights for every species (0 = disabled in this biome, 1..100 = relative weight)
        int biomeSpeciesWeights[kBiomeCount][kSpeciesCount]{};

        // Cached INI path for runtime persistence
        char iniPath[260]{};

        ModConfig();

        static ModConfig LoadFromIni(const char* path);
        void SaveToIni(const char* path) const;
        void Save() const;

        // Biome cap & lookup helpers
        int GetEffectiveMaxAnimals(BiomeType biome) const;
        int GetMaxConfiguredAnimalCap() const;
        static const char* GetBiomeSectionName(BiomeType biome);
        static const char* GetSpeciesIniKey(SpeciesId species);
        static const char* GetSpeciesIniDescription(SpeciesId species);

        // Runtime SA-MP detection & strict write-back guard
        static bool IsSampRuntimeDetected();
        bool IsNativeWorldWriteAllowed() const;
    };

} // namespace tf