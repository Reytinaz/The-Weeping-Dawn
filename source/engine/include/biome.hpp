#ifndef BIOME_HPP
#define BIOME_HPP

#include "string"
#include "memory"
#include "vector"
#include "material.hpp"

struct BiomeNoiseParams {
    float baseFreq = 0.02f;
    int octaves = 4;
    float persistence = 0.4f;
    float amplitude = 10.0f;

    float minHeight = 0.0f;
    float maxHeight = 2.0f;

    float roughness = 0.65f;
    float redistribution = 1.0f;
    float erosion = 0.2f;

    enum NoiseType {
        STANDARD,
        RIDGED,
        BILLOW,
        TERRACES
    } noiseType = STANDARD;
};

struct BiomeStructure {
    std::string name;
    std::string modelPath;
    float density = 0.0f;
    float minHeight = 0.0f;
    float maxHeight = 0.0f;
    float minSlope = 0.0f;
    float maxSlope = 0.0f;
    Vector3 scale;
    Vector3 modelScale;
    Vector3 positionOffset;
    float probability = 0.0f;
    float spacing = 0.0f;
};

struct BiomeBlend {
    std::shared_ptr<Biome> biome;
    float weight;
};

class Biome {
public:
    std::string name;
    BiomeNoiseParams noiseParams;
    std::shared_ptr<MaterialSet> materialSet;
    std::vector<BiomeStructure> structures;

    Vector3 debugColor;
    // Per-biome cave system spawn chance [0..1]; negative uses built-in biome defaults.
    float caveSpawnChance = -1.0f;

    Biome(const std::string& name) : name(name), debugColor(1, 1, 1) {}

    void addStructure(const BiomeStructure& structure) {
        structures.push_back(structure);
    }
};

namespace BiomePresets {
    inline std::shared_ptr<Biome> createPlainsBiome() {
        auto biome = std::make_shared<Biome>("plains");
        biome->noiseParams.baseFreq = 0.014f;
        biome->noiseParams.octaves = 3;
        biome->noiseParams.persistence = 0.30f;
        biome->noiseParams.amplitude = 7.0f;
        biome->noiseParams.minHeight = -10.0f;
        biome->noiseParams.maxHeight = 10.0f;
        biome->noiseParams.roughness = 0.55f;
        biome->noiseParams.redistribution = 1.25f;
        biome->noiseParams.erosion = 0.2f;
        biome->noiseParams.noiseType = BiomeNoiseParams::BILLOW;
        biome->debugColor = Vector3(0.2f, 0.8f, 0.2f);
        biome->caveSpawnChance = 0.28f;

        auto materialSet = std::make_shared<MaterialSet>("plains_materials");
        materialSet->createMaterial("ground", -100.0f, -15.0f, "assets/images/terrain/ground.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("grass", -15.0f, 100.0f, "assets/images/terrain/grass.jpg", 0.3f, 0.3f, 10.0f);

        biome->materialSet = materialSet;

        BiomeStructure tree;
        tree.name = "medium_tree";
        tree.modelPath = "assets/models/tree.obj";
        tree.density = 0.5f;
        tree.minHeight = -15.0f;
        tree.maxHeight = 15.0f;
        tree.minSlope = 0.0f;
        tree.maxSlope = 15.0f;
        tree.scale = Vector3(1.5f, 5.2f, 1.5f);
        tree.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        tree.positionOffset = Vector3(0, -0.20f, 0);
        tree.probability = 0.22f;
        tree.spacing = 7.0f;
        biome->addStructure(tree);

        BiomeStructure smallTree;
        smallTree.name = "small_tree";
        smallTree.modelPath = "assets/models/SmallTree.obj";
        smallTree.density = 0.5f;
        smallTree.minHeight = -15.0f;
        smallTree.maxHeight = 15.0f;
        smallTree.minSlope = 0.0f;
        smallTree.maxSlope = 16.0f;
        smallTree.scale = Vector3(1.2f, 3.8f, 1.2f);
        smallTree.modelScale = Vector3(2.6f, 1.0f, 2.6f);
        smallTree.positionOffset = Vector3(0, -0.15f, 0);
        smallTree.probability = 0.16f;
        smallTree.spacing = 8.0f;
        biome->addStructure(smallTree);

        BiomeStructure oldTree;
        oldTree.name = "old_tree";
        oldTree.modelPath = "assets/models/OldTree.obj";
        oldTree.density = 0.45f;
        oldTree.minHeight = -12.0f;
        oldTree.maxHeight = 14.0f;
        oldTree.minSlope = 0.0f;
        oldTree.maxSlope = 11.0f;
        oldTree.scale = Vector3(2.2f, 6.2f, 2.2f);
        oldTree.modelScale = Vector3(2.4f, 1.0f, 2.4f);
        oldTree.positionOffset = Vector3(0, -0.50f, 0);
        oldTree.probability = 0.09f;
        oldTree.spacing = 14.0f;
        biome->addStructure(oldTree);

        BiomeStructure bush;
        bush.name = "bush";
        bush.modelPath = "assets/models/Bush.obj";
        bush.density = 0.55f;
        bush.minHeight = -15.0f;
        bush.maxHeight = 18.0f;
        bush.minSlope = 0.0f;
        bush.maxSlope = 20.0f;
        bush.scale = Vector3(1.4f, 1.3f, 1.4f);
        bush.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        bush.positionOffset = Vector3(0, -0.35f, 0);
        bush.probability = 0.24f;
        bush.spacing = 6.5f;
        biome->addStructure(bush);

        BiomeStructure rock;
        rock.name = "medium_rock";
        rock.modelPath = "assets/models/rock.obj";
        rock.density = 0.5f;
        rock.minHeight = -20.0f;
        rock.maxHeight = 40.0f;
        rock.minSlope = 0.0f;
        rock.maxSlope = 12.0f;
        rock.scale = Vector3(2.2f, 2.0f, 2.2f);
        rock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        rock.positionOffset = Vector3(0, -0.60f, 0);
        rock.probability = 0.14f;
        rock.spacing = 10.0f;
        biome->addStructure(rock);

        BiomeStructure rockSlab;
        rockSlab.name = "moss_slab_rock";
        rockSlab.modelPath = "assets/models/Rock3.obj";
        rockSlab.density = 0.45f;
        rockSlab.minHeight = -20.0f;
        rockSlab.maxHeight = 22.0f;
        rockSlab.minSlope = 0.0f;
        rockSlab.maxSlope = 10.0f;
        rockSlab.scale = Vector3(2.6f, 2.4f, 2.6f);
        rockSlab.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        rockSlab.positionOffset = Vector3(0, -0.95f, 0);
        rockSlab.probability = 0.12f;
        rockSlab.spacing = 12.0f;
        biome->addStructure(rockSlab);

        BiomeStructure rockCluster;
        rockCluster.name = "twin_rock";
        rockCluster.modelPath = "assets/models/Rock4.obj";
        rockCluster.density = 0.45f;
        rockCluster.minHeight = -20.0f;
        rockCluster.maxHeight = 32.0f;
        rockCluster.minSlope = 0.0f;
        rockCluster.maxSlope = 14.0f;
        rockCluster.scale = Vector3(2.4f, 2.2f, 2.4f);
        rockCluster.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        rockCluster.positionOffset = Vector3(0, -0.75f, 0);
        rockCluster.probability = 0.10f;
        rockCluster.spacing = 13.0f;
        biome->addStructure(rockCluster);

        return biome;
    }

    inline std::shared_ptr<Biome> createMountainsBiome() {
        auto biome = std::make_shared<Biome>("mountains");
        biome->noiseParams.baseFreq = 0.0085f;
        biome->noiseParams.octaves = 5;
        biome->noiseParams.persistence = 0.48f;
        biome->noiseParams.amplitude = 92.0f;
        biome->noiseParams.minHeight = -4.0f;
        biome->noiseParams.maxHeight = 115.0f;
        biome->noiseParams.roughness = 0.85f;
        biome->noiseParams.redistribution = 1.6f;
        biome->noiseParams.erosion = 0.35f;
        biome->noiseParams.noiseType = BiomeNoiseParams::RIDGED;
        biome->debugColor = Vector3(0.5f, 0.5f, 0.5f);
        biome->caveSpawnChance = 0.05f;

        auto materialSet = std::make_shared<MaterialSet>("mountains_materials");
        materialSet->createMaterial("ground", -60.0f, 14.0f, "assets/images/terrain/ground.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("rock", 14.0f, 48.0f, "assets/images/terrain/rock.jpg", 0.3f, 0.3f, 14.0f);
        materialSet->createMaterial("snow", 48.0f, 200.0f, "assets/images/terrain/snow.jpg", 0.3f, 0.3f, 10.0f);

        biome->materialSet = materialSet;

        BiomeStructure pineTree;
        pineTree.name = "pine_tree";
        pineTree.modelPath = "assets/models/PineTree.obj";
        pineTree.density = 0.48f;
        pineTree.minHeight = -2.0f;
        pineTree.maxHeight = 28.0f;
        pineTree.minSlope = 0.0f;
        pineTree.maxSlope = 22.0f;
        pineTree.scale = Vector3(1.6f, 6.4f, 1.6f);
        pineTree.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        pineTree.positionOffset = Vector3(0, -0.35f, 0);
        pineTree.probability = 0.22f;
        pineTree.spacing = 7.5f;
        biome->addStructure(pineTree);

        BiomeStructure monolith;
        monolith.name = "tall_rock";
        monolith.modelPath = "assets/models/Rock2.obj";
        monolith.density = 0.42f;
        monolith.minHeight = 6.0f;
        monolith.maxHeight = 56.0f;
        monolith.minSlope = 0.0f;
        monolith.maxSlope = 24.0f;
        monolith.scale = Vector3(2.2f, 2.8f, 2.2f);
        monolith.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        monolith.positionOffset = Vector3(0, -0.55f, 0);
        monolith.probability = 0.14f;
        monolith.spacing = 12.0f;
        biome->addStructure(monolith);

        BiomeStructure riverRocks;
        riverRocks.name = "moss_cluster_rock";
        riverRocks.modelPath = "assets/models/Rock5.obj";
        riverRocks.density = 0.45f;
        riverRocks.minHeight = -4.0f;
        riverRocks.maxHeight = 36.0f;
        riverRocks.minSlope = 0.0f;
        riverRocks.maxSlope = 18.0f;
        riverRocks.scale = Vector3(2.5f, 2.3f, 2.5f);
        riverRocks.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        riverRocks.positionOffset = Vector3(0, -0.85f, 0);
        riverRocks.probability = 0.14f;
        riverRocks.spacing = 11.0f;
        biome->addStructure(riverRocks);

        BiomeStructure mtnRock;
        mtnRock.name = "mountain_rock";
        mtnRock.modelPath = "assets/models/rock.obj";
        mtnRock.density = 0.45f;
        mtnRock.minHeight = 8.0f;
        mtnRock.maxHeight = 60.0f;
        mtnRock.minSlope = 0.0f;
        mtnRock.maxSlope = 26.0f;
        mtnRock.scale = Vector3(2.8f, 2.8f, 2.8f);
        mtnRock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        mtnRock.positionOffset = Vector3(0, -1.00f, 0);
        mtnRock.probability = 0.16f;
        mtnRock.spacing = 10.5f;
        biome->addStructure(mtnRock);

        return biome;
    }
}

#endif