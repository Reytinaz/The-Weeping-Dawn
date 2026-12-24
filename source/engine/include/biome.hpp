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
        tree.scale = Vector3(1.5f, 5.0f, 1.5f);
        tree.modelScale = Vector3(3.5f, 1.0f, 3.5f);
        tree.positionOffset = Vector3(0, 0, 0);
        tree.probability = 0.28f;
        tree.spacing = 6.0f;
        biome->addStructure(tree);

        BiomeStructure rock;
        rock.name = "medium_rock";
        rock.modelPath = "assets/models/rock.obj";
        rock.density = 0.5f;
        rock.minHeight = -20.0f;
        rock.maxHeight = 40.0f;
        rock.minSlope = 0.0f;
        rock.maxSlope = 10.0f;
        rock.scale = Vector3(2.5f, 0.8f, 2.5f);
        rock.modelScale = Vector3(1.1f, 3.0f, 1.1f);
        rock.positionOffset = Vector3(0, -0.75f, 0);
        rock.probability = 0.2f;
        rock.spacing = 9.0f;
        biome->addStructure(rock);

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

        auto materialSet = std::make_shared<MaterialSet>("mountains_materials");
        materialSet->createMaterial("ground", -60.0f, 14.0f, "assets/images/terrain/ground.jpg", 0.3f, 0.3f, 12.0f);
        materialSet->createMaterial("rock", 14.0f, 48.0f, "assets/images/terrain/rock.jpg", 0.3f, 0.3f, 14.0f);
        materialSet->createMaterial("snow", 48.0f, 200.0f, "assets/images/terrain/snow.jpg", 0.3f, 0.3f, 10.0f);

        biome->materialSet = materialSet;

        return biome;
    }
}

#endif