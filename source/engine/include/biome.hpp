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
        tree.modelPath = "assets/models/Tree.obj";
        tree.density = 0.5f;
        tree.minHeight = -15.0f;
        tree.maxHeight = 15.0f;
        tree.minSlope = 0.0f;
        tree.maxSlope = 15.0f;
        tree.scale = Vector3(2.4f, 8.6f, 2.4f);
        tree.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        tree.positionOffset = Vector3(0, -0.25f, 0);
        tree.probability = 0.22f;
        tree.spacing = 9.0f;
        biome->addStructure(tree);

        BiomeStructure smallTree;
        smallTree.name = "small_tree";
        smallTree.modelPath = "assets/models/SmallTree.obj";
        smallTree.density = 0.5f;
        smallTree.minHeight = -15.0f;
        smallTree.maxHeight = 15.0f;
        smallTree.minSlope = 0.0f;
        smallTree.maxSlope = 16.0f;
        smallTree.scale = Vector3(1.9f, 6.0f, 1.9f);
        smallTree.modelScale = Vector3(2.6f, 1.0f, 2.6f);
        smallTree.positionOffset = Vector3(0, -0.20f, 0);
        smallTree.probability = 0.16f;
        smallTree.spacing = 9.0f;
        biome->addStructure(smallTree);

        BiomeStructure oldTree;
        oldTree.name = "old_tree";
        oldTree.modelPath = "assets/models/OldTree.obj";
        oldTree.density = 0.45f;
        oldTree.minHeight = -12.0f;
        oldTree.maxHeight = 14.0f;
        oldTree.minSlope = 0.0f;
        oldTree.maxSlope = 11.0f;
        oldTree.scale = Vector3(3.4f, 9.8f, 3.4f);
        oldTree.modelScale = Vector3(2.4f, 1.0f, 2.4f);
        oldTree.positionOffset = Vector3(0, -0.75f, 0);
        oldTree.probability = 0.09f;
        oldTree.spacing = 16.0f;
        biome->addStructure(oldTree);

        BiomeStructure bush;
        bush.name = "bush";
        bush.modelPath = "assets/models/Bush.obj";
        bush.density = 0.55f;
        bush.minHeight = -15.0f;
        bush.maxHeight = 18.0f;
        bush.minSlope = 0.0f;
        bush.maxSlope = 20.0f;
        bush.scale = Vector3(1.5f, 1.4f, 1.5f);
        bush.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        bush.positionOffset = Vector3(0, -0.35f, 0);
        bush.probability = 0.24f;
        bush.spacing = 6.5f;
        biome->addStructure(bush);

        BiomeStructure rock;
        rock.name = "medium_rock";
        rock.modelPath = "assets/models/Rock.obj";
        rock.density = 0.5f;
        rock.minHeight = -20.0f;
        rock.maxHeight = 40.0f;
        rock.minSlope = 0.0f;
        rock.maxSlope = 12.0f;
        rock.scale = Vector3(2.2f, 2.0f, 2.2f);
        rock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        rock.positionOffset = Vector3(0, -0.68f, 0);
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
        rockSlab.positionOffset = Vector3(0, -1.08f, 0);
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
        rockCluster.positionOffset = Vector3(0, -0.84f, 0);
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
        biome->noiseParams.amplitude = 165.0f;
        biome->noiseParams.minHeight = -4.0f;
        biome->noiseParams.maxHeight = 210.0f;
        biome->noiseParams.roughness = 0.85f;
        biome->noiseParams.redistribution = 1.6f;
        biome->noiseParams.erosion = 0.35f;
        biome->noiseParams.noiseType = BiomeNoiseParams::RIDGED;
        biome->debugColor = Vector3(0.5f, 0.5f, 0.5f);
        biome->caveSpawnChance = 0.05f;

        auto materialSet = std::make_shared<MaterialSet>("mountains_materials");
        materialSet->createMaterial("ground", -60.0f, 18.0f, "assets/images/terrain/ground.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("rock", 18.0f, 76.0f, "assets/images/terrain/rock.jpg", 0.3f, 0.3f, 14.0f);
        materialSet->createMaterial("snow", 76.0f, 320.0f, "assets/images/terrain/snow.jpg", 0.3f, 0.3f, 10.0f);

        biome->materialSet = materialSet;

        BiomeStructure pineTree;
        pineTree.name = "pine_tree";
        pineTree.modelPath = "assets/models/PineTree.obj";
        pineTree.density = 0.48f;
        pineTree.minHeight = -2.0f;
        pineTree.maxHeight = 40.0f;
        pineTree.minSlope = 0.0f;
        pineTree.maxSlope = 22.0f;
        pineTree.scale = Vector3(2.7f, 10.8f, 2.7f);
        pineTree.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        pineTree.positionOffset = Vector3(0, -0.35f, 0);
        pineTree.probability = 0.22f;
        pineTree.spacing = 9.0f;
        biome->addStructure(pineTree);

        BiomeStructure monolith;
        monolith.name = "tall_rock";
        monolith.modelPath = "assets/models/Rock2.obj";
        monolith.density = 0.42f;
        monolith.minHeight = 10.0f;
        monolith.maxHeight = 96.0f;
        monolith.minSlope = 0.0f;
        monolith.maxSlope = 24.0f;
        monolith.scale = Vector3(2.2f, 2.8f, 2.2f);
        monolith.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        monolith.positionOffset = Vector3(0, -0.58f, 0);
        monolith.probability = 0.14f;
        monolith.spacing = 12.0f;
        biome->addStructure(monolith);

        BiomeStructure riverRocks;
        riverRocks.name = "moss_cluster_rock";
        riverRocks.modelPath = "assets/models/Rock5.obj";
        riverRocks.density = 0.45f;
        riverRocks.minHeight = -4.0f;
        riverRocks.maxHeight = 58.0f;
        riverRocks.minSlope = 0.0f;
        riverRocks.maxSlope = 18.0f;
        riverRocks.scale = Vector3(2.5f, 2.3f, 2.5f);
        riverRocks.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        riverRocks.positionOffset = Vector3(0, -0.92f, 0);
        riverRocks.probability = 0.14f;
        riverRocks.spacing = 11.0f;
        biome->addStructure(riverRocks);

        BiomeStructure mtnRock;
        mtnRock.name = "mountain_rock";
        mtnRock.modelPath = "assets/models/Rock.obj";
        mtnRock.density = 0.45f;
        mtnRock.minHeight = 12.0f;
        mtnRock.maxHeight = 105.0f;
        mtnRock.minSlope = 0.0f;
        mtnRock.maxSlope = 26.0f;
        mtnRock.scale = Vector3(2.8f, 2.8f, 2.8f);
        mtnRock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        mtnRock.positionOffset = Vector3(0, -1.02f, 0);
        mtnRock.probability = 0.16f;
        mtnRock.spacing = 10.5f;
        biome->addStructure(mtnRock);

        return biome;
    }

    inline std::shared_ptr<Biome> createFieldsBiome() {
        auto biome = std::make_shared<Biome>("fields");
        biome->noiseParams.baseFreq = 0.009f;
        biome->noiseParams.octaves = 3;
        biome->noiseParams.persistence = 0.28f;
        biome->noiseParams.amplitude = 4.8f;
        biome->noiseParams.minHeight = -8.0f;
        biome->noiseParams.maxHeight = 8.0f;
        biome->noiseParams.roughness = 0.45f;
        biome->noiseParams.redistribution = 1.15f;
        biome->noiseParams.erosion = 0.25f;
        biome->noiseParams.noiseType = BiomeNoiseParams::BILLOW;
        biome->debugColor = Vector3(0.58f, 0.82f, 0.28f);
        biome->caveSpawnChance = 0.26f;

        auto materialSet = std::make_shared<MaterialSet>("fields_materials");
        materialSet->createMaterial("ground", -100.0f, -14.0f, "assets/images/terrain/ground.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("grass", -14.0f, 100.0f, "assets/images/terrain/grass.jpg", 0.3f, 0.3f, 10.0f);
        biome->materialSet = materialSet;

        BiomeStructure bush;
        bush.name = "bush";
        bush.modelPath = "assets/models/Bush.obj";
        bush.density = 0.55f;
        bush.minHeight = -12.0f;
        bush.maxHeight = 14.0f;
        bush.minSlope = 0.0f;
        bush.maxSlope = 18.0f;
        bush.scale = Vector3(1.5f, 1.4f, 1.5f);
        bush.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        bush.positionOffset = Vector3(0, -0.35f, 0);
        bush.probability = 0.26f;
        bush.spacing = 6.5f;
        biome->addStructure(bush);

        BiomeStructure smallTree;
        smallTree.name = "small_tree";
        smallTree.modelPath = "assets/models/SmallTree.obj";
        smallTree.density = 0.42f;
        smallTree.minHeight = -10.0f;
        smallTree.maxHeight = 12.0f;
        smallTree.minSlope = 0.0f;
        smallTree.maxSlope = 14.0f;
        smallTree.scale = Vector3(1.9f, 6.0f, 1.9f);
        smallTree.modelScale = Vector3(2.6f, 1.0f, 2.6f);
        smallTree.positionOffset = Vector3(0, -0.20f, 0);
        smallTree.probability = 0.11f;
        smallTree.spacing = 12.0f;
        biome->addStructure(smallTree);

        BiomeStructure tree;
        tree.name = "medium_tree";
        tree.modelPath = "assets/models/Tree.obj";
        tree.density = 0.38f;
        tree.minHeight = -10.0f;
        tree.maxHeight = 12.0f;
        tree.minSlope = 0.0f;
        tree.maxSlope = 14.0f;
        tree.scale = Vector3(2.2f, 7.8f, 2.2f);
        tree.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        tree.positionOffset = Vector3(0, -0.25f, 0);
        tree.probability = 0.08f;
        tree.spacing = 15.0f;
        biome->addStructure(tree);

        BiomeStructure slabRock;
        slabRock.name = "field_rock";
        slabRock.modelPath = "assets/models/Rock3.obj";
        slabRock.density = 0.40f;
        slabRock.minHeight = -16.0f;
        slabRock.maxHeight = 16.0f;
        slabRock.minSlope = 0.0f;
        slabRock.maxSlope = 12.0f;
        slabRock.scale = Vector3(2.5f, 2.4f, 2.5f);
        slabRock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        slabRock.positionOffset = Vector3(0, -1.08f, 0);
        slabRock.probability = 0.09f;
        slabRock.spacing = 14.0f;
        biome->addStructure(slabRock);

        BiomeStructure boulder;
        boulder.name = "field_boulder";
        boulder.modelPath = "assets/models/Rock.obj";
        boulder.density = 0.38f;
        boulder.minHeight = -16.0f;
        boulder.maxHeight = 18.0f;
        boulder.minSlope = 0.0f;
        boulder.maxSlope = 14.0f;
        boulder.scale = Vector3(2.1f, 2.0f, 2.1f);
        boulder.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        boulder.positionOffset = Vector3(0, -0.68f, 0);
        boulder.probability = 0.06f;
        boulder.spacing = 16.0f;
        biome->addStructure(boulder);

        return biome;
    }

    inline std::shared_ptr<Biome> createPineWoodsBiome() {
        auto biome = std::make_shared<Biome>("pine_woods");
        biome->noiseParams.baseFreq = 0.012f;
        biome->noiseParams.octaves = 4;
        biome->noiseParams.persistence = 0.36f;
        biome->noiseParams.amplitude = 13.5f;
        biome->noiseParams.minHeight = -10.0f;
        biome->noiseParams.maxHeight = 20.0f;
        biome->noiseParams.roughness = 0.62f;
        biome->noiseParams.redistribution = 1.35f;
        biome->noiseParams.erosion = 0.25f;
        biome->noiseParams.noiseType = BiomeNoiseParams::STANDARD;
        biome->debugColor = Vector3(0.14f, 0.42f, 0.24f);
        biome->caveSpawnChance = 0.22f;

        auto materialSet = std::make_shared<MaterialSet>("pine_woods_materials");
        materialSet->createMaterial("ground", -100.0f, -2.0f, "assets/images/terrain/ground.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("grass", -2.0f, 14.0f, "assets/images/terrain/grass.jpg", 0.3f, 0.3f, 10.0f);
        materialSet->createMaterial("stone", 14.0f, 100.0f, "assets/images/terrain/stone.jpg", 0.3f, 0.3f, 12.0f);
        biome->materialSet = materialSet;

        BiomeStructure pineTree;
        pineTree.name = "pine_tree";
        pineTree.modelPath = "assets/models/PineTree.obj";
        pineTree.density = 0.72f;
        pineTree.minHeight = -14.0f;
        pineTree.maxHeight = 28.0f;
        pineTree.minSlope = 0.0f;
        pineTree.maxSlope = 22.0f;
        pineTree.scale = Vector3(2.8f, 11.5f, 2.8f);
        pineTree.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        pineTree.positionOffset = Vector3(0, -0.35f, 0);
        pineTree.probability = 0.46f;
        pineTree.spacing = 6.2f;
        biome->addStructure(pineTree);

        BiomeStructure tallPine;
        tallPine.name = "tall_pine_tree";
        tallPine.modelPath = "assets/models/PineTree.obj";
        tallPine.density = 0.62f;
        tallPine.minHeight = -12.0f;
        tallPine.maxHeight = 26.0f;
        tallPine.minSlope = 0.0f;
        tallPine.maxSlope = 20.0f;
        tallPine.scale = Vector3(3.3f, 13.8f, 3.3f);
        tallPine.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        tallPine.positionOffset = Vector3(0, -0.45f, 0);
        tallPine.probability = 0.24f;
        tallPine.spacing = 8.5f;
        biome->addStructure(tallPine);

        BiomeStructure bush;
        bush.name = "bush";
        bush.modelPath = "assets/models/Bush.obj";
        bush.density = 0.58f;
        bush.minHeight = -14.0f;
        bush.maxHeight = 22.0f;
        bush.minSlope = 0.0f;
        bush.maxSlope = 20.0f;
        bush.scale = Vector3(1.5f, 1.4f, 1.5f);
        bush.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        bush.positionOffset = Vector3(0, -0.35f, 0);
        bush.probability = 0.26f;
        bush.spacing = 6.0f;
        biome->addStructure(bush);

        BiomeStructure pineRock;
        pineRock.name = "pine_rock";
        pineRock.modelPath = "assets/models/Rock5.obj";
        pineRock.density = 0.48f;
        pineRock.minHeight = -16.0f;
        pineRock.maxHeight = 28.0f;
        pineRock.minSlope = 0.0f;
        pineRock.maxSlope = 20.0f;
        pineRock.scale = Vector3(2.5f, 2.3f, 2.5f);
        pineRock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        pineRock.positionOffset = Vector3(0, -0.92f, 0);
        pineRock.probability = 0.14f;
        pineRock.spacing = 10.5f;
        biome->addStructure(pineRock);

        BiomeStructure boulder;
        boulder.name = "forest_boulder";
        boulder.modelPath = "assets/models/Rock.obj";
        boulder.density = 0.44f;
        boulder.minHeight = -16.0f;
        boulder.maxHeight = 30.0f;
        boulder.minSlope = 0.0f;
        boulder.maxSlope = 20.0f;
        boulder.scale = Vector3(2.5f, 2.4f, 2.5f);
        boulder.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        boulder.positionOffset = Vector3(0, -0.84f, 0);
        boulder.probability = 0.11f;
        boulder.spacing = 12.0f;
        biome->addStructure(boulder);

        return biome;
    }

    inline std::shared_ptr<Biome> createGreatwoodsBiome() {
        auto biome = std::make_shared<Biome>("greatwoods");
        biome->noiseParams.baseFreq = 0.011f;
        biome->noiseParams.octaves = 4;
        biome->noiseParams.persistence = 0.34f;
        biome->noiseParams.amplitude = 10.5f;
        biome->noiseParams.minHeight = -10.0f;
        biome->noiseParams.maxHeight = 16.0f;
        biome->noiseParams.roughness = 0.58f;
        biome->noiseParams.redistribution = 1.25f;
        biome->noiseParams.erosion = 0.22f;
        biome->noiseParams.noiseType = BiomeNoiseParams::BILLOW;
        biome->debugColor = Vector3(0.10f, 0.34f, 0.14f);
        biome->caveSpawnChance = 0.20f;

        auto materialSet = std::make_shared<MaterialSet>("greatwoods_materials");
        materialSet->createMaterial("ground", -100.0f, -4.0f, "assets/images/terrain/ground.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("grass", -4.0f, 100.0f, "assets/images/terrain/grass.jpg", 0.3f, 0.3f, 10.0f);
        biome->materialSet = materialSet;

        BiomeStructure oldTree;
        oldTree.name = "old_tree";
        oldTree.modelPath = "assets/models/OldTree.obj";
        oldTree.density = 0.65f;
        oldTree.minHeight = -12.0f;
        oldTree.maxHeight = 20.0f;
        oldTree.minSlope = 0.0f;
        oldTree.maxSlope = 15.0f;
        oldTree.scale = Vector3(4.0f, 11.8f, 4.0f);
        oldTree.modelScale = Vector3(2.4f, 1.0f, 2.4f);
        oldTree.positionOffset = Vector3(0, -0.90f, 0);
        oldTree.probability = 0.30f;
        oldTree.spacing = 10.0f;
        biome->addStructure(oldTree);

        BiomeStructure greatTree;
        greatTree.name = "great_tree";
        greatTree.modelPath = "assets/models/Tree.obj";
        greatTree.density = 0.70f;
        greatTree.minHeight = -12.0f;
        greatTree.maxHeight = 22.0f;
        greatTree.minSlope = 0.0f;
        greatTree.maxSlope = 18.0f;
        greatTree.scale = Vector3(2.8f, 10.2f, 2.8f);
        greatTree.modelScale = Vector3(2.8f, 1.0f, 2.8f);
        greatTree.positionOffset = Vector3(0, -0.25f, 0);
        greatTree.probability = 0.38f;
        greatTree.spacing = 7.5f;
        biome->addStructure(greatTree);

        BiomeStructure smallTree;
        smallTree.name = "small_tree";
        smallTree.modelPath = "assets/models/SmallTree.obj";
        smallTree.density = 0.60f;
        smallTree.minHeight = -12.0f;
        smallTree.maxHeight = 22.0f;
        smallTree.minSlope = 0.0f;
        smallTree.maxSlope = 18.0f;
        smallTree.scale = Vector3(2.0f, 6.4f, 2.0f);
        smallTree.modelScale = Vector3(2.6f, 1.0f, 2.6f);
        smallTree.positionOffset = Vector3(0, -0.20f, 0);
        smallTree.probability = 0.24f;
        smallTree.spacing = 7.0f;
        biome->addStructure(smallTree);

        BiomeStructure bush;
        bush.name = "bush";
        bush.modelPath = "assets/models/Bush.obj";
        bush.density = 0.65f;
        bush.minHeight = -14.0f;
        bush.maxHeight = 22.0f;
        bush.minSlope = 0.0f;
        bush.maxSlope = 22.0f;
        bush.scale = Vector3(1.7f, 1.5f, 1.7f);
        bush.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        bush.positionOffset = Vector3(0, -0.35f, 0);
        bush.probability = 0.34f;
        bush.spacing = 5.8f;
        biome->addStructure(bush);

        BiomeStructure rockSlab;
        rockSlab.name = "moss_slab_rock";
        rockSlab.modelPath = "assets/models/Rock3.obj";
        rockSlab.density = 0.48f;
        rockSlab.minHeight = -16.0f;
        rockSlab.maxHeight = 22.0f;
        rockSlab.minSlope = 0.0f;
        rockSlab.maxSlope = 14.0f;
        rockSlab.scale = Vector3(2.6f, 2.4f, 2.6f);
        rockSlab.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        rockSlab.positionOffset = Vector3(0, -1.08f, 0);
        rockSlab.probability = 0.13f;
        rockSlab.spacing = 11.0f;
        biome->addStructure(rockSlab);

        BiomeStructure twinRock;
        twinRock.name = "twin_rock";
        twinRock.modelPath = "assets/models/Rock4.obj";
        twinRock.density = 0.46f;
        twinRock.minHeight = -16.0f;
        twinRock.maxHeight = 26.0f;
        twinRock.minSlope = 0.0f;
        twinRock.maxSlope = 16.0f;
        twinRock.scale = Vector3(2.4f, 2.2f, 2.4f);
        twinRock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        twinRock.positionOffset = Vector3(0, -0.84f, 0);
        twinRock.probability = 0.12f;
        twinRock.spacing = 12.0f;
        biome->addStructure(twinRock);

        return biome;
    }

    inline std::shared_ptr<Biome> createDesertsBiome() {
        auto biome = std::make_shared<Biome>("deserts");
        biome->noiseParams.baseFreq = 0.0095f;
        biome->noiseParams.octaves = 3;
        biome->noiseParams.persistence = 0.32f;
        biome->noiseParams.amplitude = 11.5f;
        biome->noiseParams.minHeight = -10.0f;
        biome->noiseParams.maxHeight = 18.0f;
        biome->noiseParams.roughness = 0.50f;
        biome->noiseParams.redistribution = 1.40f;
        biome->noiseParams.erosion = 0.30f;
        biome->noiseParams.noiseType = BiomeNoiseParams::BILLOW;
        biome->debugColor = Vector3(0.90f, 0.78f, 0.45f);
        biome->caveSpawnChance = 0.16f;

        auto materialSet = std::make_shared<MaterialSet>("deserts_materials");
        materialSet->createMaterial("sand", -100.0f, 13.5f, "assets/images/terrain/sand.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("rock", 13.5f, 100.0f, "assets/images/terrain/rock.jpg", 0.3f, 0.3f, 14.0f);
        biome->materialSet = materialSet;

        BiomeStructure desertRock;
        desertRock.name = "desert_rock";
        desertRock.modelPath = "assets/models/Rock.obj";
        desertRock.density = 0.48f;
        desertRock.minHeight = -16.0f;
        desertRock.maxHeight = 28.0f;
        desertRock.minSlope = 0.0f;
        desertRock.maxSlope = 18.0f;
        desertRock.scale = Vector3(2.5f, 2.2f, 2.5f);
        desertRock.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        desertRock.positionOffset = Vector3(0, -0.76f, 0);
        desertRock.probability = 0.14f;
        desertRock.spacing = 12.0f;
        biome->addStructure(desertRock);

        BiomeStructure desertSlab;
        desertSlab.name = "desert_slab";
        desertSlab.modelPath = "assets/models/Rock3.obj";
        desertSlab.density = 0.46f;
        desertSlab.minHeight = -16.0f;
        desertSlab.maxHeight = 24.0f;
        desertSlab.minSlope = 0.0f;
        desertSlab.maxSlope = 14.0f;
        desertSlab.scale = Vector3(2.8f, 2.4f, 2.8f);
        desertSlab.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        desertSlab.positionOffset = Vector3(0, -1.08f, 0);
        desertSlab.probability = 0.15f;
        desertSlab.spacing = 11.5f;
        biome->addStructure(desertSlab);

        BiomeStructure desertSpire;
        desertSpire.name = "desert_spire";
        desertSpire.modelPath = "assets/models/Rock2.obj";
        desertSpire.density = 0.40f;
        desertSpire.minHeight = -12.0f;
        desertSpire.maxHeight = 28.0f;
        desertSpire.minSlope = 0.0f;
        desertSpire.maxSlope = 18.0f;
        desertSpire.scale = Vector3(2.4f, 3.2f, 2.4f);
        desertSpire.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        desertSpire.positionOffset = Vector3(0, -0.65f, 0);
        desertSpire.probability = 0.08f;
        desertSpire.spacing = 16.0f;
        biome->addStructure(desertSpire);

        BiomeStructure desertCluster;
        desertCluster.name = "desert_cluster";
        desertCluster.modelPath = "assets/models/Rock4.obj";
        desertCluster.density = 0.42f;
        desertCluster.minHeight = -16.0f;
        desertCluster.maxHeight = 26.0f;
        desertCluster.minSlope = 0.0f;
        desertCluster.maxSlope = 16.0f;
        desertCluster.scale = Vector3(2.6f, 2.3f, 2.6f);
        desertCluster.modelScale = Vector3(1.0f, 1.0f, 1.0f);
        desertCluster.positionOffset = Vector3(0, -0.88f, 0);
        desertCluster.probability = 0.10f;
        desertCluster.spacing = 14.0f;
        biome->addStructure(desertCluster);

        return biome;
    }
}

#endif