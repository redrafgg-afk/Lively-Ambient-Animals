# 🐾 Lively Ambient Animals — Dynamic Wildlife & Urban Animals

[![Platform](https://img.shields.io/badge/Platform-GTA_San_Andreas_PC_(v1.0_US)-blue?style=for-the-badge)](#3-requirements--installation)
[![Version](https://img.shields.io/badge/Version-1.0.0-2ea44f?style=for-the-badge)](#6-changelog)
[![Architecture](https://img.shields.io/badge/Built_With-Plugin--SDK_%2F_RenderWare_D3D9-orange?style=for-the-badge)](#2-open-source--architecture-overview)

> **A high-performance, biome-aware procedural wildlife and urban fauna ASI plugin for Grand Theft Auto: San Andreas—populating cities, forests, and deserts with 16 animated animal species featuring procedural 3D meshes, real-time IK, dynamic AI behaviors, flocking birds, wall-climbing reptiles, and full entity/weapon/vehicle interaction.**

---

## 📑 Table of Contents

1. [Introduction & Key Features](#1-introduction--key-features)
   - [Why This Mod Exists](#why-this-mod-exists)
   - [16 Procedurally Generated Animal Species](#16-procedurally-generated-animal-species)
   - [AI, Physics & World Interaction](#ai-physics--world-interaction)
   - [Performance Engineering](#performance-engineering)
2. [Open Source & Architecture Overview](#2-open-source--architecture-overview)
3. [Requirements & Installation](#3-requirements--installation)
   - [Prerequisites](#prerequisites)
   - [Installation Steps](#installation-steps)
4. [Configuration Guide (`TerrestrialFauna.ini`)](#4-configuration-guide-terrestrialfaunaini)
5. [Troubleshooting & FAQ](#5-troubleshooting--faq)
6. [📋 Changelog](#-changelog)

---

## 1. Introduction & Key Features

### Why This Mod Exists
Grand Theft Auto: San Andreas spans bustling urban cities, dense pine forests, rural farmlands, and arid desert badlands—yet its streets, woods, and canyons are mostly devoid of living wildlife. **Lively Ambient Animals** brings every biome to life with **16 distinct species** generated entirely in memory at runtime, requiring zero external `.dff` or `.txd` model replacements.

### 16 Procedurally Generated Animal Species
Every animal is built from a procedural skeletal mesh paired with a procedural texture atlas and individualized locomotion, mass, and native biome habitats:

| Biome Habitat | Species | Behavior & Locomotion |
| :--- | :--- | :--- |
| **City / Urban** | **Domestic Stray Cat** | Curious companion-style behavior; approaches calm/crouching players, wanders, rests, sleeps, and flees from loud threats. |
| **City / Urban** | **Street Dog** | Friendly/curious urban stray with dynamic idle, look-around, walk, and flee states. |
| **City / Urban** | **Alley Rat** | Fast, skittish urban rodent that darts around alleys and sidewalks. |
| **City / Urban** | **Wall Gecko** *(surface climber)* | Climbs vertical building walls, ledges, and cliffs effortlessly, transitioning smoothly between horizontal ground and wall planes. |
| **City / Urban** | **Urban Pigeon** *(flocking bird)* | Forages on ground in flocks, pecks, and takes flight together when startled, banking away from threats and steering clear of water. |
| **Rural / Forest** | **White-Tailed Deer** | Agile woodland herbivore with realistic body mass, ground IK, and long-range flee reactions. |
| **Rural / Forest** | **Wild Boar** | Heavy forest mammal that wanders wooded terrain and reacts to nearby vehicles and gunfire. |
| **Rural / Forest** | **Red Fox** | Alert countryside predator with smooth turning, obstacle avoidance, and idle rest cycles. |
| **Rural / Forest** | **Woodland Sparrow** *(flocking bird)* | Small forest passerine that forages in groups and lifts off in coordinated flocks. |
| **Rural / Forest** | **Forest Viper** *(venomous snake)* | Serpentine locomotion across forest floors without quadruped IK distortion. |
| **Desert / Badlands** | **Desert Coyote** | Tough badlands canine patrolling desert highways, dunes, and rocky terrain. |
| **Desert / Badlands** | **Desert Jackrabbit / Hare** | Lightweight, rapid-fleeing desert mammal. |
| **Desert / Badlands** | **Desert Iguana** | Arid-adapted reptile navigating rocky desert ground. |
| **Desert / Badlands** | **Rock Agama** *(surface climber)* | Desert lizard capable of climbing vertical rock faces, canyon walls, and cliffs. |
| **Desert / Badlands** | **Carrion Crow** *(flocking bird)* | High-flying desert scavenger flock that circles overhead and steers back inland over water. |
| **Desert / Badlands** | **Desert Rattlesnake** *(horned viper)* | Serpentine desert viper slithering naturally over sand and badlands slopes. |

### AI, Physics & World Interaction
- **Full Combat & Collision Integration (Hidden Proxy Ped System):** Living animals use an invisible, muted, non-shadow-casting proxy `CPed` (`m_nCreatedBy == 2`) with stabilized physics, enabling native bullet hit detection, blood splatter FX, explosions, and vehicle roadkill—with mass-scaled knockback and death physics.
- **Persistent Acoustic & Visual Stimuli:** Animals react to unsuppressed gunshots (`145m`), silenced 9mm (`32m`), explosions (`185m` acoustic / `22m` blast & shockwave), vehicle sirens (`62m`), car horns (`28m`), helicopter rotor downwash (`26–32m`), nearby aircraft, aiming players, and sprinting pedestrians.
- **Stealth & Friendly Curiosity:** Crouching slowly lets players approach without startling animals immediately; urban cats and dogs may even walk up curiously when calm.
- **Natural Grounding & Water Safety:** Ceiling-aware raycasts allow animals to walk cleanly under bridges and tunnels, while spawn filters reject deep water, steep cliffs, interiors, and high rooftops (`> 10m` above player elevation).
- **Dynamic Lighting & Proportional Shadows:** Tracks real-world and vehicle lights alongside soft, proportional ground shadows that scale and fade with bird altitude and distance.

### Performance Engineering
- **Spatial Hash Grid (`16×16` cells):** Fast inter-animal separation and steering without $O(n^2)$ pool scans.
- **Distance-Based Logic LOD (`Near` / `Mid` / `Far`):** Staggers stimulus checks, obstacle raycasts, ground probes, foot IK, and proxy sync across distance tiers to prevent frame-time raycast bursts.
- **Annular Forward-Sector Spawning & Rear-Wake Recycling:** Spawns animals evenly in a `[50m, 135m]` ring around the player (biased ahead while driving) and smoothly fades out and recycles slots left far behind.
- **Automatic Pool Compaction:** Pre-allocated pools with periodic compaction keep memory footprint small and stable.

---

## 2. Open Source & Architecture Overview

**Lively Ambient Animals** is organized into modular subsystems covering procedural assets, animation, lighting/rendering, configuration, and world simulation:

```text
source/
├── Main.cpp                              # ASI entry point & GTA:SA game loop hooks
├── Animation/
│   ├── AnimTypes.h                       # Shared animation state structs
│   └── ProceduralAnimator.h / .cpp       # Quadruped, avian, serpentine & wall-climb animation
├── Core/
│   ├── Config.h / .cpp                   # INI configuration loader & runtime caps
│   └── Types.h                           # Core math, vector & entity descriptor types
├── Procedural/
│   ├── ProceduralAtlas.h / .cpp          # Runtime procedural texture atlas generator
│   └── ProceduralMeshBuilder.h / .cpp    # Procedural 3D mesh builders for all 16 species
├── Render/
│   ├── AnimalLightTracker.h / .cpp       # World & vehicle light source tracking
│   └── AnimalRenderer.h / .cpp           # RenderWare D3D9 rendering pipeline
└── World/
    ├── AnimalManager.h / .cpp            # AI state machine, flocking, proxy ped sync & spawning
    └── BiomeDetector.h / .cpp            # Biome classification, ground & water raycasting
```

---

## 3. Requirements & Installation

### Prerequisites
- **Grand Theft Auto: San Andreas PC (`v1.0 US` / Hoodlum)**
- **ASI Loader** (such as [Silent's ASI Loader](https://www.gtagarage.com/mods/show.php?id=21709) or the loader bundled with ModLoader)

### Installation Steps
1. Download the latest release archive (`Lively Ambient Animals.zip`).
2. Extract **`Lively Ambient Animals.asi`** (and optionally its `.ini` config file) directly into your **GTA San Andreas root directory** (where `gta_sa.exe` is located), or into a subfolder inside `modloader/`.
3. Launch the game. Default configuration settings will be generated automatically if no `.ini` file is present.

---

## 4. Configuration Guide (`Lively Ambient Animals.ini`)

You can customize spawning, distance thresholds, shadows, and interaction behavior in the plugin's `.ini` file using any text editor:
- **Spawn & Despawn Distances:** Control the annular spawn ring (`50m`–`135m` minimum defaults) and outer despawn distance (`150m`+ with smooth horizon fade).
- **Logic LOD Distances:** Adjust `Mid` and `Low` distance thresholds to balance visual fidelity against CPU raycast cost.
- **Biome Caps & Species Toggles:** Set per-biome active animal limits or disable individual species as desired.
- **Interaction & Shadows:** Toggle native world write/proxy-ped interactions (`EnableInteraction`), corpse persistence duration (`corpsePersistSeconds`), and proportional ground shadows (`enableShadows`).

---

## 5. Troubleshooting & FAQ

- **Does this mod require any `.dff` or `.txd` model replacements?**
  No. All 16 animal species—their meshes and textures—are generated procedurally in memory at startup.
- **Can I shoot or hit the animals with vehicles?**
  Yes. Living animals use an invisible, muted proxy `CPed` with collision enabled, allowing bullets, explosions, and vehicles to damage or kill them with realistic knockback and blood effects.
- **Do animals spawn inside interiors or on top of skyscrapers?**
  No. The spawner checks interior/covered states, water levels, slope steepness, headroom, and enforces a `±10m` vertical elevation band around the player.

---

## 📋 Changelog

### v1.0.0 (Release)
- **16 Procedural Animal Species:** Added Urban, Forest/Rural, and Desert/Badlands ecosystems including mammals, reptiles, wall-climbers, venomous/horned vipers, and coordinated flocking birds.
- **Procedural Mesh, Atlas & Animation Pipeline:** Runtime-generated 3D meshes, textures, ground foot IK, wall-surface alignment, banking flight, and serpentine slithering.
- **Full World & Combat Integration:** Invisible muted proxy `CPed` hitboxes, mass-scaled knockback, blood splatter FX, corpse persistence, and persistent acoustic/visual stimuli (gunshots, explosions, sirens, horns, rotors, stealth, and friendly curiosity).
- **Multi-Tier Performance Optimization:** `16×16` spatial grid separation, staggered delta-time LOD raycasting, annular forward-sector spawning, rear-wake recycling, and automatic pool compaction.
