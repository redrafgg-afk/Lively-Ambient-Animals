#include "Config.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>

namespace tf {

    namespace {
        float ReadIniFloat(const char* section, const char* key, float defVal, const char* path) {
            char buf[64]{};
            char defBuf[64]{};
            std::snprintf(defBuf, sizeof(defBuf), "%.3f", defVal);
            GetPrivateProfileStringA(section, key, defBuf, buf, sizeof(buf), path);
            return static_cast<float>(std::atof(buf));
        }
    } // namespace

    bool ModConfig::IsSampRuntimeDetected() {
        static int cachedState = -1;
        if (cachedState < 0) {
            bool hasSamp = (GetModuleHandleA("samp.dll") != nullptr)
                || (GetModuleHandleA("samp.asi") != nullptr);
            cachedState = hasSamp ? 1 : 0;
        }
        return cachedState == 1;
    }

    ModConfig::ModConfig() {
        for (size_t b = 0; b < kBiomeCount; ++b) {
            biomeMaxAnimals[b] = -1;
            for (size_t s = 0; s < kSpeciesCount; ++s) {
                biomeSpeciesWeights[b][s] = 0;
            }
        }

        // City / Urban default weights
        const size_t city = static_cast<size_t>(BiomeType::City);
        biomeSpeciesWeights[city][static_cast<size_t>(SpeciesId::CityCat)] = 28;
        biomeSpeciesWeights[city][static_cast<size_t>(SpeciesId::CityDog)] = 26;
        biomeSpeciesWeights[city][static_cast<size_t>(SpeciesId::CityRat)] = 18;
        biomeSpeciesWeights[city][static_cast<size_t>(SpeciesId::CityGecko)] = 14;
        biomeSpeciesWeights[city][static_cast<size_t>(SpeciesId::CityPigeon)] = 14;

        // Rural / Forest default weights
        const size_t rural = static_cast<size_t>(BiomeType::Rural);
        biomeSpeciesWeights[rural][static_cast<size_t>(SpeciesId::RuralDeer)] = 30;
        biomeSpeciesWeights[rural][static_cast<size_t>(SpeciesId::RuralBoar)] = 24;
        biomeSpeciesWeights[rural][static_cast<size_t>(SpeciesId::RuralFox)] = 20;
        biomeSpeciesWeights[rural][static_cast<size_t>(SpeciesId::RuralSparrow)] = 14;
        biomeSpeciesWeights[rural][static_cast<size_t>(SpeciesId::RuralViper)] = 12;

        // Desert / Badlands default weights
        const size_t desert = static_cast<size_t>(BiomeType::Desert);
        biomeSpeciesWeights[desert][static_cast<size_t>(SpeciesId::DesertCoyote)] = 26;
        biomeSpeciesWeights[desert][static_cast<size_t>(SpeciesId::DesertHare)] = 20;
        biomeSpeciesWeights[desert][static_cast<size_t>(SpeciesId::DesertIguana)] = 15;
        biomeSpeciesWeights[desert][static_cast<size_t>(SpeciesId::DesertAgama)] = 13;
        biomeSpeciesWeights[desert][static_cast<size_t>(SpeciesId::DesertCrow)] = 12;
        biomeSpeciesWeights[desert][static_cast<size_t>(SpeciesId::DesertRattlesnake)] = 14;
    }

    int ModConfig::GetEffectiveMaxAnimals(BiomeType biome) const {
        size_t idx = static_cast<size_t>(biome);
        if (idx < kBiomeCount && biomeMaxAnimals[idx] >= 0) {
            return biomeMaxAnimals[idx];
        }
        return maxActiveAnimals;
    }

    int ModConfig::GetMaxConfiguredAnimalCap() const {
        int highest = maxActiveAnimals;
        for (size_t b = 0; b < kBiomeCount; ++b) {
            if (biomeMaxAnimals[b] > highest) {
                highest = biomeMaxAnimals[b];
            }
        }
        return highest;
    }

    const char* ModConfig::GetBiomeSectionName(BiomeType biome) {
        switch (biome) {
        case BiomeType::City:   return "Biome.City";
        case BiomeType::Rural:  return "Biome.Rural";
        case BiomeType::Desert: return "Biome.Desert";
        default:                return "Biome.City";
        }
    }

    const char* ModConfig::GetSpeciesIniKey(SpeciesId species) {
        switch (species) {
        case SpeciesId::CityCat:           return "CityCat";
        case SpeciesId::CityDog:           return "CityDog";
        case SpeciesId::CityRat:           return "CityRat";
        case SpeciesId::CityGecko:         return "CityGecko";
        case SpeciesId::CityPigeon:        return "CityPigeon";
        case SpeciesId::RuralDeer:         return "RuralDeer";
        case SpeciesId::RuralBoar:         return "RuralBoar";
        case SpeciesId::RuralFox:          return "RuralFox";
        case SpeciesId::RuralSparrow:      return "RuralSparrow";
        case SpeciesId::DesertCoyote:      return "DesertCoyote";
        case SpeciesId::DesertHare:        return "DesertHare";
        case SpeciesId::DesertIguana:      return "DesertIguana";
        case SpeciesId::DesertAgama:       return "DesertAgama";
        case SpeciesId::DesertCrow:        return "DesertCrow";
        case SpeciesId::RuralViper:        return "RuralViper";
        case SpeciesId::DesertRattlesnake: return "DesertRattlesnake";
        default:                           return "UnknownSpecies";
        }
    }

    const char* ModConfig::GetSpeciesIniDescription(SpeciesId species) {
        switch (species) {
        case SpeciesId::CityCat:           return "Domestic Stray Cat (Native: City / Urban)";
        case SpeciesId::CityDog:           return "Street Dog (Native: City / Urban)";
        case SpeciesId::CityRat:           return "Alley Rat (Native: City / Urban)";
        case SpeciesId::CityGecko:         return "Wall Gecko - surface climber (Native: City / Urban)";
        case SpeciesId::CityPigeon:        return "Urban Pigeon - flocking bird (Native: City / Urban)";
        case SpeciesId::RuralDeer:         return "White-Tailed Deer (Native: Rural / Forest)";
        case SpeciesId::RuralBoar:         return "Wild Boar (Native: Rural / Forest)";
        case SpeciesId::RuralFox:          return "Red Fox (Native: Rural / Forest)";
        case SpeciesId::RuralSparrow:      return "Woodland Sparrow - flocking bird (Native: Rural / Forest)";
        case SpeciesId::DesertCoyote:      return "Desert Coyote (Native: Desert / Badlands)";
        case SpeciesId::DesertHare:        return "Desert Jackrabbit / Hare (Native: Desert / Badlands)";
        case SpeciesId::DesertIguana:      return "Desert Iguana (Native: Desert / Badlands)";
        case SpeciesId::DesertAgama:       return "Rock Agama - surface climber (Native: Desert / Badlands)";
        case SpeciesId::DesertCrow:        return "Carrion Crow - flocking bird (Native: Desert / Badlands)";
        case SpeciesId::RuralViper:        return "Forest Viper - venomous snake (Native: Rural / Forest)";
        case SpeciesId::DesertRattlesnake: return "Desert Rattlesnake - horned viper (Native: Desert / Badlands)";
        default:                           return "Wildlife Species";
        }
    }

    bool ModConfig::IsNativeWorldWriteAllowed() const {
        if (!enableNativeFauna || !enableInteraction) {
            return false;
        }
        if (autoCutOffInSamp && IsSampRuntimeDetected()) {
            return false;
        }
        return true;
    }

    ModConfig ModConfig::LoadFromIni(const char* path) {
        ModConfig cfg;
        const char* resolvedPath = (path && path[0] != '\0') ? path : "LivelyAmbientAnimals.ini";
        strcpy_s(cfg.iniPath, sizeof(cfg.iniPath), resolvedPath);

        DWORD attr = GetFileAttributesA(resolvedPath);
        if (attr == INVALID_FILE_ATTRIBUTES) {
            cfg.SaveToIni(resolvedPath);
            return cfg;
        }

        cfg.enableNativeFauna = GetPrivateProfileIntA("General", "EnableNativeFauna", 1, path) != 0;
        cfg.enableInteraction = GetPrivateProfileIntA("General", "EnableInteraction", 1, path) != 0;
        cfg.autoCutOffInSamp = GetPrivateProfileIntA("General", "AutoCutOffInSamp", 1, path) != 0;
        cfg.biomeAutoSpawn = GetPrivateProfileIntA("General", "BiomeAutoSpawn", 1, path) != 0;
        cfg.maxActiveAnimals = std::clamp<int>(GetPrivateProfileIntA("General", "MaxActiveAnimals", 19, path), 1, 64);
        cfg.minFreePedPoolSlots = std::clamp<int>(GetPrivateProfileIntA("General", "MinFreePedPoolSlots", 48, path), 24, 96);
        cfg.spawnRadiusMin = std::clamp(ReadIniFloat("General", "SpawnRadiusMin", 90.0f, path), 25.0f, 160.0f);
        cfg.spawnRadiusMax = std::clamp(ReadIniFloat("General", "SpawnRadiusMax", 175.0f, path), cfg.spawnRadiusMin + 15.0f, 260.0f);
        cfg.despawnDistance = std::clamp(ReadIniFloat("General", "DespawnDistance", 200.0f, path), cfg.spawnRadiusMax + 10.0f, 320.0f);
        cfg.corpsePersistSeconds = std::clamp(ReadIniFloat("General", "CorpsePersistSeconds", 35.0f, path), 5.0f, 180.0f);

        cfg.maxRenderDistance = std::clamp(ReadIniFloat("Rendering", "MaxRenderDistance", 200.0f, path), 60.0f, 320.0f);
        cfg.lodMidDistance = std::clamp(ReadIniFloat("Rendering", "LodMidDistance", 48.0f, path), 15.0f, 90.0f);
        cfg.lodLowDistance = std::clamp(ReadIniFloat("Rendering", "LodLowDistance", 98.0f, path), cfg.lodMidDistance + 15.0f, 220.0f);
        cfg.enableShadows = GetPrivateProfileIntA("Rendering", "EnableShadows", 0, path) != 0;

        for (size_t b = 0; b < kBiomeCount; ++b) {
            BiomeType biome = static_cast<BiomeType>(b);
            const char* sec = GetBiomeSectionName(biome);

            int rawMax = GetPrivateProfileIntA(sec, "MaxAnimals", cfg.biomeMaxAnimals[b], path);
            cfg.biomeMaxAnimals[b] = (rawMax < 0) ? -1 : std::clamp<int>(rawMax, 0, 64);

            for (size_t s = 0; s < kSpeciesCount; ++s) {
                SpeciesId sp = static_cast<SpeciesId>(s);
                const char* key = GetSpeciesIniKey(sp);
                int rawWeight = GetPrivateProfileIntA(sec, key, cfg.biomeSpeciesWeights[b][s], path);
                cfg.biomeSpeciesWeights[b][s] = std::clamp<int>(rawWeight, 0, 100);
            }
        }

        return cfg;
    }

    void ModConfig::Save() const {
        if (iniPath[0] != '\0') {
            SaveToIni(iniPath);
        }
    }

    void ModConfig::SaveToIni(const char* path) const {
        if (!path || path[0] == '\0') return;

        FILE* fp = nullptr;
        if (fopen_s(&fp, path, "wb") != 0 || !fp) {
            return;
        }

        std::fprintf(fp,
            "; ============================================================================\r\n"
            "; Lively Ambient Animals - Procedural Wildlife Configuration (GTA San Andreas v1.0 US)\r\n"
            "; ============================================================================\r\n\r\n"
            "[General]\r\n"
            "; Master switch for native singleplayer wildlife integration (1 = Enabled, 0 = Disabled)\r\n"
            "EnableNativeFauna=%d\r\n\r\n"
            "; Manual native engine write toggle (1 = Enabled, 0 = Read-Only / SA-MP-Safe Mode)\r\n"
            "; Mirrors AutoCutOffInSamp manually: when set to 0, all AI sensory receptors and reactions\r\n"
            "; stay active, while native CPed proxy spawns, damage/wanted writes, and world writes are blocked.\r\n"
            "EnableInteraction=%d\r\n\r\n"
            "; Automatically disable all native CPed/engine writes when SA-MP is detected (1 = Enabled, 0 = Disabled)\r\n"
            "AutoCutOffInSamp=%d\r\n\r\n"
            "; Automatically populate surrounding biomes with ambient wildlife (1 = Enabled, 0 = Disabled)\r\n"
            "BiomeAutoSpawn=%d\r\n\r\n"
            "; Global maximum number of simultaneous active animals in the world (Range: 1 - 64, Default: 19)\r\n"
            "MaxActiveAnimals=%d\r\n\r\n"
            "; Minimum free CPedPool slots reserved for story missions, traffic, and pedestrians (Range: 24 - 96)\r\n"
            "MinFreePedPoolSlots=%d\r\n\r\n"
            "; Minimum horizontal distance in meters from the player where wildlife can spawn (Range: 25.00 - 160.00)\r\n"
            "SpawnRadiusMin=%.2f\r\n\r\n"
            "; Maximum horizontal distance in meters from the player where wildlife can spawn (Range: SpawnRadiusMin+15 - 260.00)\r\n"
            "SpawnRadiusMax=%.2f\r\n\r\n"
            "; Horizontal distance in meters beyond which active wildlife smoothly fades out and despawns (Range: SpawnRadiusMax+10 - 320.00)\r\n"
            "DespawnDistance=%.2f\r\n\r\n"
            "; Time in seconds dead animal corpses remain on the ground before fading away (Range: 5.00 - 180.00)\r\n"
            "CorpsePersistSeconds=%.2f\r\n\r\n"
            "[Rendering]\r\n"
            "; Maximum camera distance in meters at which wildlife meshes are rendered (Range: 60.00 - 320.00)\r\n"
            "MaxRenderDistance=%.2f\r\n\r\n"
            "; Distance in meters where animation/AI updates switch from full-rate Near LOD to throttled Mid LOD (Range: 15.00 - 90.00)\r\n"
            "LodMidDistance=%.2f\r\n\r\n"
            "; Distance in meters where animation/AI updates switch from Mid LOD to low-frequency Far LOD (Range: LodMidDistance+15 - 220.00)\r\n"
            "LodLowDistance=%.2f\r\n\r\n"
            "; Enable projected ground shadows beneath wildlife (1 = Enabled, 0 = Disabled for extra GPU/draw-call savings)\r\n"
            "EnableShadows=%d\r\n\r\n",
            enableNativeFauna ? 1 : 0,
            enableInteraction ? 1 : 0,
            autoCutOffInSamp ? 1 : 0,
            biomeAutoSpawn ? 1 : 0,
            maxActiveAnimals,
            minFreePedPoolSlots,
            spawnRadiusMin,
            spawnRadiusMax,
            despawnDistance,
            corpsePersistSeconds,
            maxRenderDistance,
            lodMidDistance,
            lodLowDistance,
            enableShadows ? 1 : 0
        );

        const char* biomeDescriptions[kBiomeCount] = {
            "City / Urban Biome (Los Santos, San Fierro, Las Venturas)",
            "Rural / Forest Biome (Red County, Flint County, Whetstone, Mount Chiliad)",
            "Desert / Badlands Biome (Bone County, Tierra Robada)"
        };

        for (size_t b = 0; b < kBiomeCount; ++b) {
            BiomeType biome = static_cast<BiomeType>(b);
            std::fprintf(fp,
                "; ----------------------------------------------------------------------------\r\n"
                "; %s\r\n"
                "; ----------------------------------------------------------------------------\r\n"
                "[%s]\r\n"
                "; Override maximum active animals while in this biome:\r\n"
                ";   -1 = Use global [General] MaxActiveAnimals (Default)\r\n"
                ";    0 = Disable wildlife spawning in this biome\r\n"
                "; 1-64 = Custom maximum animal cap for this biome\r\n"
                "MaxAnimals=%d\r\n\r\n"
                "; Relative spawn weights for all species in this biome (Range: 0 - 100):\r\n"
                ";    0 = Species will never spawn in this biome\r\n"
                "; >  0 = Higher value increases relative spawn probability\r\n",
                biomeDescriptions[b],
                GetBiomeSectionName(biome),
                biomeMaxAnimals[b]
            );

            for (size_t s = 0; s < kSpeciesCount; ++s) {
                SpeciesId sp = static_cast<SpeciesId>(s);
                std::fprintf(fp,
                    "; %s\r\n"
                    "%s=%d\r\n",
                    GetSpeciesIniDescription(sp),
                    GetSpeciesIniKey(sp),
                    biomeSpeciesWeights[b][s]
                );
            }
            std::fprintf(fp, "\r\n");
        }

        std::fclose(fp);
    }

} // namespace tf
