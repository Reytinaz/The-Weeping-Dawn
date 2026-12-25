#include "worldManager.hpp"
#include "biome.hpp"
#include "Character.hpp"
#include "ParticleEmitter.hpp"
#include "Sound.hpp"
#include <filesystem>
#include <ctime>
#include <sstream>

namespace fs = std::filesystem;

static std::string normalizeWorldKey(const std::string& worldPath) {
    if (worldPath.empty()) return "";
    std::error_code ec;
    fs::path p = fs::path(worldPath).lexically_normal();
    return p.generic_string();
}

static std::string sanitizePathSegment(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            out.push_back('_');
        }
        else {
            out.push_back(c);
        }
    }
    return out.empty() ? "default" : out;
}

static std::string makeChunkKey(int gridX, int gridZ) {
    return std::to_string(gridX) + "_" + std::to_string(gridZ);
}

static fs::path getChunkDirPath(const std::string& worldPath, const std::string& dimensionName) {
    fs::path wp(worldPath);
    fs::path chunksRoot = wp.parent_path() / (wp.stem().string() + "_chunks");
    return chunksRoot / sanitizePathSegment(dimensionName);
}

static fs::path getChunkFilePath(const std::string& worldPath, const std::string& dimensionName, const std::string& chunkKey) {
    return getChunkDirPath(worldPath, dimensionName) / ("c_" + chunkKey + ".json");
}

static bool writeFileAtomic(const fs::path& targetPath, const std::string& content) {
    std::error_code ec;
    if (targetPath.has_parent_path()) {
        fs::create_directories(targetPath.parent_path(), ec);
        if (ec) return false;
    }

    std::ostringstream suffix;
    suffix << ".tmp." << std::hash<std::thread::id>{}(std::this_thread::get_id());
    fs::path tempPath = targetPath;
    tempPath += suffix.str();

    {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!out.good()) {
            out.close();
            fs::remove(tempPath, ec);
            return false;
        }
    }

    fs::rename(tempPath, targetPath, ec);
    if (ec) {
        std::error_code rmEc;
        fs::remove(targetPath, rmEc);
        ec.clear();
        fs::rename(tempPath, targetPath, ec);
        if (ec) {
            fs::remove(tempPath, rmEc);
            return false;
        }
    }
    return true;
}

static std::string objectTypeToString(ObjectType type) {
    switch (type) {
    case ObjectType::CUBE: return "CUBE";
    case ObjectType::SPHERE: return "SPHERE";
    case ObjectType::PYRAMID: return "PYRAMID";
    case ObjectType::CYLINDER: return "CYLINDER";
    case ObjectType::PLANE: return "PLANE";
    case ObjectType::CUSTOM: return "CUSTOM";
    default: return "CUBE";
    }
}

static ObjectType stringToObjectType(const std::string& s) {
    if (s == "CUBE") return ObjectType::CUBE;
    if (s == "SPHERE") return ObjectType::SPHERE;
    if (s == "PYRAMID") return ObjectType::PYRAMID;
    if (s == "CYLINDER") return ObjectType::CYLINDER;
    if (s == "PLANE") return ObjectType::PLANE;
    if (s == "CUSTOM") return ObjectType::CUSTOM;
    return ObjectType::CUBE;
}

static json lightToJson(const std::shared_ptr<SourceLight>& light) {
    json j;
    if (!light) return j;

    j["className"] = "SourceLight";
    j["name"] = light->name;
    j["type"] = static_cast<int>(light->type);
    j["position"] = { light->position.x, light->position.y, light->position.z };
    j["direction"] = { light->direction.x, light->direction.y, light->direction.z };
    j["color"] = { light->color.x, light->color.y, light->color.z };
    j["intensity"] = light->intensity;
    j["enabled"] = light->enabled;
    j["constant"] = light->constant;
    j["linear"] = light->linear;
    j["quadratic"] = light->quadratic;
    j["cutOff"] = light->cutOff;
    j["outerCutOff"] = light->outerCutOff;
    j["range"] = light->range;

    return j;
}

static std::shared_ptr<SourceLight> jsonToLight(const json& j) {
    auto light = std::make_shared<SourceLight>("SourceLight");
    if (!j.is_object()) return light;

    light->name = j.value("name", "SourceLight");
    light->type = static_cast<LightType>(j.value("type", static_cast<int>(DIRECTIONAL_LIGHT)));
    light->enabled = j.value("enabled", true);
    light->intensity = j.value("intensity", 1.0f);

    if (j.contains("position") && j["position"].is_array() && j["position"].size() >= 3) {
        light->position = Vector3(
            j["position"][0].get<float>(),
            j["position"][1].get<float>(),
            j["position"][2].get<float>()
        );
    }

    if (j.contains("direction") && j["direction"].is_array() && j["direction"].size() >= 3) {
        light->direction = Vector3(
            j["direction"][0].get<float>(),
            j["direction"][1].get<float>(),
            j["direction"][2].get<float>()
        );
    }
    else {
        light->direction = Vector3(0, -1, 0);
    }

    if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 3) {
        light->color = Vector3(
            j["color"][0].get<float>(),
            j["color"][1].get<float>(),
            j["color"][2].get<float>()
        );
    }
    else {
        light->color = Vector3(1, 1, 1);
    }

    light->constant = j.value("constant", 1.0f);
    light->linear = j.value("linear", 0.4f);
    light->quadratic = j.value("quadratic", 0.2f);
    light->cutOff = j.value("cutOff", 12.5f);
    light->outerCutOff = j.value("outerCutOff", 15.0f);
    light->range = j.value("range", 0.0f);

    return light;
}

static json particleEmitterToJson(const std::shared_ptr<ParticleEmitter>& emitter) {
    json j;
    if (!emitter) return j;

    j["className"] = "ParticleEmitter";
    j["name"] = emitter->name;
    j["position"] = { emitter->position.x, emitter->position.y, emitter->position.z };
    j["direction"] = { emitter->direction.x, emitter->direction.y, emitter->direction.z };
    j["spawnBoxSize"] = { emitter->spawnBoxSize.x, emitter->spawnBoxSize.y, emitter->spawnBoxSize.z };
    j["spawnRadius"] = emitter->spawnRadius;
    j["localSpace"] = emitter->localSpace;
    j["enabled"] = emitter->enabled;
    j["rate"] = emitter->rate;
    j["maxParticles"] = emitter->maxParticles;
    j["spreadAngle"] = emitter->spreadAngle;
    j["lifetimeMin"] = emitter->lifetimeMin;
    j["lifetimeMax"] = emitter->lifetimeMax;
    j["speedMin"] = emitter->speedMin;
    j["speedMax"] = emitter->speedMax;
    j["gravity"] = { emitter->gravity.x, emitter->gravity.y, emitter->gravity.z };
    j["drag"] = emitter->drag;
    j["initialRotationMin"] = emitter->initialRotationMin;
    j["initialRotationMax"] = emitter->initialRotationMax;
    j["rotationSpeedMin"] = emitter->rotationSpeedMin;
    j["rotationSpeedMax"] = emitter->rotationSpeedMax;
    if (!emitter->texturePath.empty()) j["texturePath"] = emitter->texturePath;
    j["colorStart"] = { emitter->colorStart.x, emitter->colorStart.y, emitter->colorStart.z, emitter->colorStart.w };
    j["colorEnd"] = { emitter->colorEnd.x, emitter->colorEnd.y, emitter->colorEnd.z, emitter->colorEnd.w };
    j["sizeStart"] = emitter->sizeStart;
    j["sizeEnd"] = emitter->sizeEnd;
    j["blendMode"] = (emitter->blendMode == ParticleBlendMode::ADDITIVE) ? "ADDITIVE" : "ALPHA";
    j["brightness"] = emitter->brightness;
    j["softEdge"] = emitter->softEdge;
    j["maxRenderDistance"] = emitter->maxRenderDistance;
    return j;
}

static std::shared_ptr<ParticleEmitter> jsonToParticleEmitter(const json& j) {
    auto emitter = std::make_shared<ParticleEmitter>(j.value("name", "ParticleEmitter"));
    if (!j.is_object()) return emitter;

    if (j.contains("position") && j["position"].is_array() && j["position"].size() >= 3) {
        emitter->position = Vector3(j["position"][0].get<float>(), j["position"][1].get<float>(), j["position"][2].get<float>());
    }
    if (j.contains("direction") && j["direction"].is_array() && j["direction"].size() >= 3) {
        emitter->direction = Vector3(j["direction"][0].get<float>(), j["direction"][1].get<float>(), j["direction"][2].get<float>());
    }
    if (j.contains("spawnBoxSize") && j["spawnBoxSize"].is_array() && j["spawnBoxSize"].size() >= 3) {
        emitter->spawnBoxSize = Vector3(j["spawnBoxSize"][0].get<float>(), j["spawnBoxSize"][1].get<float>(), j["spawnBoxSize"][2].get<float>());
    }
    emitter->spawnRadius = j.value("spawnRadius", 0.0f);
    emitter->localSpace = j.value("localSpace", false);
    emitter->enabled = j.value("enabled", true);
    emitter->rate = j.value("rate", 15.0f);
    emitter->maxParticles = j.value("maxParticles", 256);
    emitter->spreadAngle = j.value("spreadAngle", 25.0f);
    emitter->lifetimeMin = j.value("lifetimeMin", 0.8f);
    emitter->lifetimeMax = j.value("lifetimeMax", 1.6f);
    emitter->speedMin = j.value("speedMin", 1.0f);
    emitter->speedMax = j.value("speedMax", 3.0f);
    if (j.contains("gravity") && j["gravity"].is_array() && j["gravity"].size() >= 3) {
        emitter->gravity = Vector3(j["gravity"][0].get<float>(), j["gravity"][1].get<float>(), j["gravity"][2].get<float>());
    }
    emitter->drag = j.value("drag", 0.2f);
    emitter->initialRotationMin = j.value("initialRotationMin", 0.0f);
    emitter->initialRotationMax = j.value("initialRotationMax", 360.0f);
    emitter->rotationSpeedMin = j.value("rotationSpeedMin", -45.0f);
    emitter->rotationSpeedMax = j.value("rotationSpeedMax", 45.0f);
    emitter->texturePath = j.value("texturePath", "");
    if (j.contains("colorStart") && j["colorStart"].is_array() && j["colorStart"].size() >= 4) {
        emitter->colorStart = Vector4(j["colorStart"][0].get<float>(), j["colorStart"][1].get<float>(), j["colorStart"][2].get<float>(), j["colorStart"][3].get<float>());
    }
    if (j.contains("colorEnd") && j["colorEnd"].is_array() && j["colorEnd"].size() >= 4) {
        emitter->colorEnd = Vector4(j["colorEnd"][0].get<float>(), j["colorEnd"][1].get<float>(), j["colorEnd"][2].get<float>(), j["colorEnd"][3].get<float>());
    }
    emitter->sizeStart = j.value("sizeStart", 0.25f);
    emitter->sizeEnd = j.value("sizeEnd", 0.05f);
    const std::string mode = j.value("blendMode", "ALPHA");
    emitter->blendMode = (mode == "ADDITIVE") ? ParticleBlendMode::ADDITIVE : ParticleBlendMode::ALPHA;
    emitter->brightness = j.value("brightness", 1.0f);
    emitter->softEdge = j.value("softEdge", 0.5f);
    emitter->maxRenderDistance = j.value("maxRenderDistance", 120.0f);
    return emitter;
}

static json soundToJson(const std::shared_ptr<Sound>& sound) {
    json j;
    if (!sound) return j;

    j["className"] = "Sound";
    j["name"] = sound->name;
    j["position"] = { sound->position.x, sound->position.y, sound->position.z };
    j["direction"] = { sound->direction.x, sound->direction.y, sound->direction.z };
    j["spatial"] = sound->spatial;
    j["minDistance"] = sound->minDistance;
    j["maxDistance"] = sound->maxDistance;
    j["attenuation"] = sound->attenuation;
    j["dopplerFactor"] = sound->dopplerFactor;
    j["innerConeAngle"] = sound->innerConeAngle;
    j["outerConeAngle"] = sound->outerConeAngle;
    j["outerConeGain"] = sound->outerConeGain;
    if (!sound->soundPath.empty()) j["soundPath"] = sound->soundPath;
    j["streaming"] = sound->streaming;
    j["looping"] = sound->looping;
    j["playOnStart"] = sound->playOnStart;
    j["volume"] = sound->volume;
    j["pitch"] = sound->pitch;
    j["pan"] = sound->pan;
    j["group"] = sound->group;
    return j;
}

static std::shared_ptr<Sound> jsonToSound(const json& j) {
    auto sound = std::make_shared<Sound>(j.value("name", "Sound"));
    if (!j.is_object()) return sound;

    if (j.contains("position") && j["position"].is_array() && j["position"].size() >= 3) {
        sound->position = Vector3(j["position"][0].get<float>(), j["position"][1].get<float>(), j["position"][2].get<float>());
    }
    if (j.contains("direction") && j["direction"].is_array() && j["direction"].size() >= 3) {
        sound->direction = Vector3(j["direction"][0].get<float>(), j["direction"][1].get<float>(), j["direction"][2].get<float>());
    }
    sound->spatial = j.value("spatial", true);
    sound->minDistance = j.value("minDistance", 2.0f);
    sound->maxDistance = j.value("maxDistance", 60.0f);
    sound->attenuation = j.value("attenuation", 1.0f);
    sound->dopplerFactor = j.value("dopplerFactor", 1.0f);
    sound->innerConeAngle = j.value("innerConeAngle", 360.0f);
    sound->outerConeAngle = j.value("outerConeAngle", 360.0f);
    sound->outerConeGain = j.value("outerConeGain", 1.0f);
    sound->soundPath = j.value("soundPath", "");
    sound->streaming = j.value("streaming", false);
    sound->looping = j.value("looping", false);
    sound->playOnStart = j.value("playOnStart", false);
    sound->volume = j.value("volume", 100.0f);
    sound->pitch = j.value("pitch", 1.0f);
    sound->pan = j.value("pan", 0.0f);
    sound->group = j.value("group", "SFX");
    return sound;
}

static json instanceToJson(const std::shared_ptr<Instance>& inst) {
    if (!inst) return nullptr;
    if (std::dynamic_pointer_cast<Character>(inst)) return nullptr;

    json j;
    if (auto obj3d = std::dynamic_pointer_cast<Object3D>(inst)) {
        j["className"] = "Object3D";
        j["name"] = obj3d->name;
        j["modelPath"] = obj3d->modelPath;
        j["position"] = { obj3d->position.x, obj3d->position.y, obj3d->position.z };
        j["color"] = { obj3d->color[0], obj3d->color[1], obj3d->color[2] };
        j["scale"] = { obj3d->scale.x, obj3d->scale.y, obj3d->scale.z };
        j["modelScale"] = { obj3d->modelScale.x, obj3d->modelScale.y, obj3d->modelScale.z };
        j["rotation"] = { obj3d->rotation.x, obj3d->rotation.y, obj3d->rotation.z };
        j["isStatic"] = obj3d->isStatic;
        j["useGravity"] = obj3d->useGravity;
        j["canRaycast"] = obj3d->canRaycast;
        j["mass"] = obj3d->mass;
        j["restitution"] = obj3d->restitution;
        j["friction"] = obj3d->friction;
        j["type"] = objectTypeToString(obj3d->type);
        if (!obj3d->diffuseTexturePath.empty()) j["diffuseTexturePath"] = obj3d->diffuseTexturePath;
        if (!obj3d->normalTexturePath.empty()) j["normalTexturePath"] = obj3d->normalTexturePath;
    }
    else if (auto srcLight = std::dynamic_pointer_cast<SourceLight>(inst)) {
        j = lightToJson(srcLight);
    }
    else if (auto emitter = std::dynamic_pointer_cast<ParticleEmitter>(inst)) {
        j = particleEmitterToJson(emitter);
    }
    else if (auto sound = std::dynamic_pointer_cast<Sound>(inst)) {
        j = soundToJson(sound);
    }
    else if (auto container = std::dynamic_pointer_cast<Container>(inst)) {
        j["className"] = container->className.empty() ? "Container" : container->className;
        j["name"] = container->name;
    }
    else {
        return nullptr;
    }

    if (!inst->visible) {
        j["visible"] = false;
    }
    const auto& tags = inst->getTags();
    if (!tags.empty()) {
        j["tags"] = tags;
    }

    if (!inst->children.empty()) {
        json childrenJson = json::array();
        for (const auto& child : inst->children) {
            json childJson = instanceToJson(child);
            if (!childJson.is_null()) {
                childrenJson.push_back(std::move(childJson));
            }
        }
        if (!childrenJson.empty()) {
            j["children"] = std::move(childrenJson);
        }
    }

    return j;
}

static std::shared_ptr<Instance> jsonToInstance(const json& sJson) {
    if (!sJson.is_object()) return nullptr;

    std::string className = sJson.value("className", "Unknown");
    std::shared_ptr<Instance> inst;

    if (className == "Object3D") {
        auto obj = std::make_shared<Object3D>();
        if (sJson.contains("name") && sJson["name"].is_string()) {
            obj->name = sJson["name"].get<std::string>();
        }
        else {
            obj->name = sJson.value("structName", "Unknown");
        }
        obj->modelPath = sJson.value("modelPath", "");
        obj->diffuseTexturePath = sJson.value("diffuseTexturePath", "");
        obj->normalTexturePath = sJson.value("normalTexturePath", "");

        if (sJson.contains("position") && sJson["position"].is_array() && sJson["position"].size() >= 3) {
            const auto& pos = sJson["position"];
            obj->position = Vector3(pos[0].get<float>(), pos[1].get<float>(), pos[2].get<float>());
        }
        if (sJson.contains("color") && sJson["color"].is_array() && sJson["color"].size() >= 3) {
            const auto& col = sJson["color"];
            obj->color[0] = col[0].get<float>();
            obj->color[1] = col[1].get<float>();
            obj->color[2] = col[2].get<float>();
        }
        if (sJson.contains("scale") && sJson["scale"].is_array() && sJson["scale"].size() >= 3) {
            const auto& scale = sJson["scale"];
            obj->scale = Vector3(scale[0].get<float>(), scale[1].get<float>(), scale[2].get<float>());
        }
        if (sJson.contains("modelScale") && sJson["modelScale"].is_array() && sJson["modelScale"].size() >= 3) {
            const auto& modelScale = sJson["modelScale"];
            obj->modelScale = Vector3(modelScale[0].get<float>(), modelScale[1].get<float>(), modelScale[2].get<float>());
        }
        else {
            obj->modelScale = Vector3(1, 1, 1);
        }
        if (sJson.contains("rotation") && sJson["rotation"].is_array() && sJson["rotation"].size() >= 3) {
            const auto& rot = sJson["rotation"];
            obj->rotation = Vector3(rot[0].get<float>(), rot[1].get<float>(), rot[2].get<float>());
        }

        obj->isStatic = sJson.value("isStatic", true);
        obj->useGravity = sJson.value("useGravity", !obj->isStatic);
        obj->canRaycast = sJson.value("canRaycast", true);
        obj->mass = sJson.value("mass", 1.0f);
        obj->restitution = sJson.value("restitution", 0.5f);
        obj->friction = sJson.value("friction", 0.5f);
        obj->type = stringToObjectType(sJson.value("type", "CUBE"));
        inst = obj;
    }
    else if (className == "SourceLight") {
        inst = jsonToLight(sJson);
    }
    else if (className == "ParticleEmitter") {
        inst = jsonToParticleEmitter(sJson);
    }
    else if (className == "Sound") {
        inst = jsonToSound(sJson);
    }
    else if (className == "Container") {
        inst = std::make_shared<Container>(sJson.value("name", "Container"), className);
    }
    else {
        return nullptr;
    }

    inst->visible = sJson.value("visible", true);
    if (sJson.contains("tags") && sJson["tags"].is_array()) {
        for (const auto& t : sJson["tags"]) {
            if (t.is_string()) inst->addTag(t.get<std::string>());
        }
    }

    if (sJson.contains("children") && sJson["children"].is_array()) {
        for (const auto& childJson : sJson["children"]) {
            if (auto child = jsonToInstance(childJson)) {
                inst->addChild(child);
            }
        }
    }

    inst->clearHierarchyDirty(true);
    return inst;
}

static bool hasDirtyInstance(const std::shared_ptr<Terrain>& terrain) {
    if (!terrain) return false;
    if (terrain->dirty) return true;
    for (const auto& obj : terrain->objects) {
        if (obj && obj->hierarchyDirty) return true;
    }
    return false;
}

static void clearTerrainDirty(const std::shared_ptr<Terrain>& terrain) {
    if (!terrain) return;
    terrain->dirty = false;
    for (const auto& obj : terrain->objects) {
        if (obj) obj->clearHierarchyDirty(true);
    }
}

static json terrainToJson(const std::shared_ptr<Terrain>& terrain) {
    json j;
    j["gridX"] = terrain->gridX;
    j["gridZ"] = terrain->gridZ;

    if (!terrain->objects.empty()) {
        json objectsJson = json::array();
        for (const auto& inst : terrain->objects) {
            json instJson = instanceToJson(inst);
            if (!instJson.is_null()) {
                objectsJson.push_back(std::move(instJson));
            }
        }
        if (!objectsJson.empty()) {
            j["objects"] = std::move(objectsJson);
        }
    }

    return j;
}

static void parseChunkObjectsFromJson(const json& chunkJson, std::vector<std::shared_ptr<Instance>>& outObjects) {
    if (!chunkJson.is_object()) return;
    auto it = chunkJson.find("objects");
    if (it == chunkJson.end() || !it->is_array()) return;
    outObjects.reserve(outObjects.size() + it->size());
    for (const auto& sJson : *it) {
        if (auto inst = jsonToInstance(sJson)) {
            outObjects.push_back(std::move(inst));
        }
    }
}

static json materialToJson(std::shared_ptr<Material> material) {
    json j;
    j["name"] = material->name;
    j["minHeight"] = material->minHeight;
    j["maxHeight"] = material->maxHeight;
    j["blendStrength"] = material->blendStrength;
    j["noiseFactor"] = material->noiseFactor;
    j["uvScale"] = material->uvScale;
    j["roughness"] = material->roughness;
    j["metallic"] = material->metallic;
    j["emissive"] = material->emissive;
    j["color"] = { material->color.x, material->color.y, material->color.z };
    j["texturePath"] = material->texturePath;
    j["hasTexture"] = material->hasTexture;
    return j;
}

static std::shared_ptr<Material> jsonToMaterial(const json& j) {
    auto material = std::make_shared<Material>();

    material->name = j.value("name", "default");
    material->minHeight = j.value("minHeight", 0.0f);
    material->maxHeight = j.value("maxHeight", 100.0f);
    material->blendStrength = j.value("blendStrength", 0.2f);
    material->noiseFactor = j.value("noiseFactor", 0.3f);
    material->uvScale = j.value("uvScale", 1.0f);
    material->roughness = j.value("roughness", 0.5f);
    material->metallic = j.value("metallic", 0.0f);
    material->emissive = j.value("emissive", 0.0f);
    material->texturePath = j.value("texturePath", "");
    material->hasTexture = j.value("hasTexture", false);

    if (j.contains("color") && j["color"].is_array() && j["color"].size() >= 3) {
        material->color = Vector3(j["color"][0], j["color"][1], j["color"][2]);
    }

    return material;
}

static json materialSetToJson(std::shared_ptr<MaterialSet> materialSet) {
    json j;
    j["name"] = materialSet->name;
    j["materials"] = json::array();

    for (const auto& material : materialSet->materials) {
        j["materials"].push_back(materialToJson(material));
    }

    return j;
}

static std::shared_ptr<MaterialSet> jsonToMaterialSet(const json& j) {
    auto materialSet = std::make_shared<MaterialSet>(j.value("name", "default"));

    if (j.contains("materials") && j["materials"].is_array()) {
        for (const auto& matJson : j["materials"]) {
            materialSet->addMaterial(jsonToMaterial(matJson));
        }
    }

    return materialSet;
}

static json biomeNoiseParamsToJson(const BiomeNoiseParams& params) {
    json j;
    j["baseFreq"] = params.baseFreq;
    j["octaves"] = params.octaves;
    j["persistence"] = params.persistence;
    j["amplitude"] = params.amplitude;
    j["minHeight"] = params.minHeight;
    j["maxHeight"] = params.maxHeight;
    j["roughness"] = params.roughness;
    j["redistribution"] = params.redistribution;
    j["erosion"] = params.erosion;
    j["noiseType"] = params.noiseType;
    return j;
}

static BiomeNoiseParams jsonToBiomeNoiseParams(const json& j) {
    BiomeNoiseParams params;
    params.baseFreq = j.value("baseFreq", 0.02f);
    params.octaves = j.value("octaves", 4);
    params.persistence = j.value("persistence", 0.5f);
    params.amplitude = j.value("amplitude", 20.0f);
    params.minHeight = j.value("minHeight", -10.0f);
    params.maxHeight = j.value("maxHeight", 50.0f);
    params.roughness = j.value("roughness", 0.65f);
    params.redistribution = j.value("redistribution", 1.0f);
    params.erosion = j.value("erosion", 0.2f);
    params.noiseType = static_cast<BiomeNoiseParams::NoiseType>(j.value("noiseType", 0));
    return params;
}

static json biomeStructureToJson(const BiomeStructure& structure) {
    json j;
    j["name"] = structure.name;
    j["modelPath"] = structure.modelPath;
    j["density"] = structure.density;
    j["minHeight"] = structure.minHeight;
    j["maxHeight"] = structure.maxHeight;
    j["minSlope"] = structure.minSlope;
    j["maxSlope"] = structure.maxSlope;
    j["scale"] = { structure.scale.x, structure.scale.y, structure.scale.z };
    j["modelScale"] = { structure.modelScale.x, structure.modelScale.y, structure.modelScale.z };
    j["positionOffset"] = { structure.positionOffset.x, structure.positionOffset.y, structure.positionOffset.z };
    j["probability"] = structure.probability;
    j["spacing"] = structure.spacing;
    return j;
}

static BiomeStructure jsonToBiomeStructure(const json& j) {
    BiomeStructure structure;
    structure.name = j.value("name", "model");
    structure.modelPath = j.value("modelPath", "");
    structure.density = j.value("density", 0.5f);
    structure.minHeight = j.value("minHeight", 0.0f);
    structure.maxHeight = j.value("maxHeight", 20.0f);
    structure.minSlope = j.value("minSlope", 0.0f);
    structure.maxSlope = j.value("maxSlope", 30.0f);

    if (j.contains("scale") && j["scale"].is_array() && j["scale"].size() >= 3) {
        structure.scale = Vector3(j["scale"][0], j["scale"][1], j["scale"][2]);
    }
    if (j.contains("modelScale") && j["modelScale"].is_array() && j["modelScale"].size() >= 3) {
        structure.modelScale = Vector3(j["modelScale"][0], j["modelScale"][1], j["modelScale"][2]);
    }
    if (j.contains("positionOffset") && j["positionOffset"].is_array() && j["positionOffset"].size() >= 3) {
        structure.positionOffset = Vector3(j["positionOffset"][0], j["positionOffset"][1], j["positionOffset"][2]);
    }

    structure.probability = j.value("probability", 0.03f);
    structure.spacing = j.value("spacing", 6.0f);
    return structure;
}

static json biomeToJson(std::shared_ptr<Biome> biome) {
    json j;
    j["name"] = biome->name;
    j["noiseParams"] = biomeNoiseParamsToJson(biome->noiseParams);
    j["debugColor"] = { biome->debugColor.x, biome->debugColor.y, biome->debugColor.z };
    j["caveSpawnChance"] = biome->caveSpawnChance;

    if (biome->materialSet) {
        j["materialSet"] = materialSetToJson(biome->materialSet);
    }

    j["structures"] = json::array();
    for (const auto& structure : biome->structures) {
        j["structures"].push_back(biomeStructureToJson(structure));
    }

    return j;
}

static std::shared_ptr<Biome> jsonToBiome(const json& j) {
    std::string name = j.value("name", "unknown");
    auto biome = std::make_shared<Biome>(name);

    if (j.contains("noiseParams")) {
        biome->noiseParams = jsonToBiomeNoiseParams(j["noiseParams"]);
    }
    if (j.contains("debugColor") && j["debugColor"].is_array() && j["debugColor"].size() >= 3) {
        biome->debugColor = Vector3(j["debugColor"][0], j["debugColor"][1], j["debugColor"][2]);
    }
    biome->caveSpawnChance = j.value("caveSpawnChance", -1.0f);
    if (j.contains("materialSet")) {
        biome->materialSet = jsonToMaterialSet(j["materialSet"]);
    }
    if (j.contains("structures") && j["structures"].is_array()) {
        for (const auto& structJson : j["structures"]) {
            biome->addStructure(jsonToBiomeStructure(structJson));
        }
    }

    return biome;
}

static json celestialBodyToJson(std::shared_ptr<CelestialBody> body) {
    json j;
    j["name"] = body->name;
    j["size"] = body->size;
    j["softness"] = body->softness;
    j["texturePath"] = body->texturePath;
    j["sourceLight"] = lightToJson(body->sourceLight);
    return j;
}

static std::shared_ptr<CelestialBody> jsonToCelestialBody(const json& j) {
    auto body = std::make_shared<CelestialBody>();
    body->name = j.value("name", "Unknown");
    body->size = j.value("size", 1.0f);
    body->softness = j.value("softness", 0.2f);
    body->texturePath = j.value("texturePath", "");
    if (j.contains("sourceLight")) {
        body->sourceLight = jsonToLight(j["sourceLight"]);
    }
    else {
        body->sourceLight = std::make_shared<SourceLight>(body->name);
    }
    return body;
}

static json dimensionToJson(std::shared_ptr<Dimension> dim) {
    json j;
    j["name"] = dim->name;
    j["spawnPoint"] = { dim->spawnPoint.x, dim->spawnPoint.y, dim->spawnPoint.z };
    j["dayNightCycle_Enabled"] = dim->dayNightCycle;
    j["dayNightCycle_Speed"] = dim->daySpeed;
    j["timeOfDay"] = dim->timeOfDay;
    j["fogStart"] = dim->fogStart;
    j["hasClouds"] = dim->hasClouds;
    j["cloudsCover"] = dim->cloudsCover;
    j["cloudsDensity"] = dim->cloudsDensity;
    j["cloudsScale"] = dim->cloudsScale;
    j["cloudsWind"] = { dim->cloudsWind.x, dim->cloudsWind.y, dim->cloudsWind.z };
    j["noiseParams"] = { dim->noiseParams[0], dim->noiseParams[1], dim->noiseParams[2] };
    j["cavesEnabled"] = dim->cavesEnabled;
    j["biomeScale"] = dim->biomeScale;
    j["celestialBodies"] = json::array();
    j["biomes"] = json::array();

    for (const auto& body : dim->celestialBodies) {
        j["celestialBodies"].push_back(celestialBodyToJson(body));
    }
    for (const auto& biome : dim->biomes) {
        j["biomes"].push_back(biomeToJson(biome));
    }
    if (!dim->skyboxFaces.empty()) {
        j["skybox"] = dim->skyboxFaces;
    }

    return j;
}

static std::shared_ptr<Dimension> jsonToDimension(const json& j, const std::string& name) {
    auto dim = std::make_shared<Dimension>(j.value("name", name));

    if (j.contains("spawnPoint")) {
        const auto& sp = j["spawnPoint"];
        if (sp.is_array() && sp.size() >= 3) {
            dim->spawnPoint = Vector3(sp[0], sp[1], sp[2]);
        }
    }
    if (j.contains("skybox") && j["skybox"].is_array()) {
        dim->skyboxFaces = j["skybox"].get<std::vector<std::string>>();
    }

    dim->dayNightCycle = j.value("dayNightCycle_Enabled", true);
    dim->daySpeed = j.value("dayNightCycle_Speed", 0.001f);
    dim->timeOfDay = j.value("timeOfDay", 0.5f);
    dim->fogStart = j.value("fogStart", 0.5f);
    dim->hasClouds = j.value("hasClouds", true);
    dim->cloudsCover = j.value("cloudsCover", 0.5f);
    dim->cloudsDensity = j.value("cloudsDensity", 1.0f);
    dim->cloudsScale = j.value("cloudsScale", 0.00003f);
    dim->cavesEnabled = j.value("cavesEnabled", true);
    dim->biomeScale = std::clamp(j.value("biomeScale", dim->biomeScale), 0.0001f, 0.02f);

    if (j.contains("cloudsWind") && j["cloudsWind"].is_array() && j["cloudsWind"].size() >= 3) {
        const auto& sp = j["cloudsWind"];
        dim->cloudsWind = Vector3(sp[0], sp[1], sp[2]);
    }
    if (j.contains("celestialBodies") && j["celestialBodies"].is_array()) {
        for (const auto& bodyJson : j["celestialBodies"]) {
            dim->celestialBodies.push_back(jsonToCelestialBody(bodyJson));
        }
    }
    if (j.contains("noiseParams") && j["noiseParams"].is_array() && j["noiseParams"].size() >= 3) {
        const auto& sp = j["noiseParams"];
        dim->noiseParams[0] = sp[0];
        dim->noiseParams[1] = sp[1];
        dim->noiseParams[2] = sp[2];
    }
    if (j.contains("biomes") && j["biomes"].is_array()) {
        for (const auto& biomeJson : j["biomes"]) {
            dim->biomes.push_back(jsonToBiome(biomeJson));
        }
    }
    else {
        dim->biomes = {
            BiomePresets::createPlainsBiome(),
            BiomePresets::createMountainsBiome(),
            BiomePresets::createFieldsBiome(),
            BiomePresets::createPineWoodsBiome(),
            BiomePresets::createGreatwoodsBiome(),
            BiomePresets::createDesertsBiome()
        };
    }

    return dim;
}

WorldManager::~WorldManager() {
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        stopWriter = true;
    }
    writeCV.notify_all();
    if (writerThread.joinable()) {
        writerThread.join();
    }
}

void WorldManager::ensureWriterStartedLocked() {
    if (!writerStarted) {
        writerStarted = true;
        stopWriter = false;
        writerThread = std::thread(&WorldManager::writerLoop, this);
    }
}

void WorldManager::enqueueWriteLocked(PendingWrite&& write) {
    for (auto& existing : writeQueue) {
        if (existing.filePath == write.filePath) {
            if (write.version >= existing.version) {
                existing = std::move(write);
            }
            return;
        }
    }
    writeQueue.push_back(std::move(write));
    ensureWriterStartedLocked();
}

void WorldManager::writerLoop() {
    while (true) {
        PendingWrite task;
        {
            std::unique_lock<std::mutex> lock(stateMutex);
            writeCV.wait(lock, [this]() { return stopWriter || !writeQueue.empty(); });
            if (writeQueue.empty()) {
                if (stopWriter) break;
                continue;
            }
            task = std::move(writeQueue.front());
            writeQueue.pop_front();
            isWriting = true;
        }

        bool ok = writeFileAtomic(task.filePath, task.payload);

        {
            std::lock_guard<std::mutex> lock(stateMutex);
            if (ok) {
                auto wIt = chunkCache.find(task.worldKey);
                if (wIt != chunkCache.end()) {
                    auto dIt = wIt->second.find(task.dimensionName);
                    if (dIt != wIt->second.end()) {
                        auto cIt = dIt->second.find(task.chunkKey);
                        if (cIt != dIt->second.end() && cIt->second.version == task.version) {
                            cIt->second.persistedOnDisk = true;
                        }
                    }
                }
            }
            isWriting = false;
            if (writeQueue.empty()) {
                flushCV.notify_all();
            }
        }
    }
}

void WorldManager::flushPendingSaves() {
    std::unique_lock<std::mutex> lock(stateMutex);
    flushCV.wait(lock, [this]() { return writeQueue.empty() && !isWriting; });
}

void WorldManager::clearCache(const std::string& worldPath) {
    flushPendingSaves();
    std::lock_guard<std::mutex> lock(stateMutex);
    if (worldPath.empty()) {
        chunkCache.clear();
        missingChunks.clear();
    }
    else {
        std::string key = normalizeWorldKey(worldPath);
        chunkCache.erase(key);
        missingChunks.erase(key);
    }
}

bool WorldManager::loadChunkObjects(const std::string& worldPath, const std::string& dimensionName,
    int gridX, int gridZ, std::vector<std::shared_ptr<Instance>>& outObjects, bool& outFound) {
    outFound = false;
    if (worldPath.empty()) return false;

    std::string worldKey = normalizeWorldKey(worldPath);
    std::string chunkKey = makeChunkKey(gridX, gridZ);

    json chunkJson;
    bool fromCache = false;
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        auto wIt = chunkCache.find(worldKey);
        if (wIt != chunkCache.end()) {
            auto dIt = wIt->second.find(dimensionName);
            if (dIt != wIt->second.end()) {
                auto cIt = dIt->second.find(chunkKey);
                if (cIt != dIt->second.end()) {
                    chunkJson = cIt->second.data;
                    fromCache = true;
                }
            }
        }
        if (!fromCache) {
            auto mwIt = missingChunks.find(worldKey);
            if (mwIt != missingChunks.end()) {
                auto mdIt = mwIt->second.find(dimensionName);
                if (mdIt != mwIt->second.end() && mdIt->second.find(chunkKey) != mdIt->second.end()) {
                    return true;
                }
            }
        }
    }

    if (!fromCache) {
        fs::path filePath = getChunkFilePath(worldPath, dimensionName, chunkKey);
        std::ifstream file(filePath, std::ios::binary);
        if (!file.is_open()) {
            std::lock_guard<std::mutex> lock(stateMutex);
            auto& wCache = chunkCache[worldKey][dimensionName];
            auto cIt = wCache.find(chunkKey);
            if (cIt != wCache.end()) {
                chunkJson = cIt->second.data;
                fromCache = true;
            }
            else {
                missingChunks[worldKey][dimensionName].insert(chunkKey);
                return true;
            }
        }
        else {
            try {
                file >> chunkJson;
            }
            catch (const std::exception&) {
                return false;
            }
            std::lock_guard<std::mutex> lock(stateMutex);
            auto& entry = chunkCache[worldKey][dimensionName][chunkKey];
            if (entry.version == 0) {
                entry.data = chunkJson;
                entry.persistedOnDisk = true;
            }
            else {
                chunkJson = entry.data;
            }
        }
    }

    outFound = true;
    parseChunkObjectsFromJson(chunkJson, outObjects);
    return true;
}

std::vector<std::shared_ptr<Instance>>* WorldManager::getChunkObjetcs(const std::string& worldPath,
    const std::string& dimensionName, std::shared_ptr<Terrain>& chunk) {
    auto objs = new std::vector<std::shared_ptr<Instance>>();
    if (!chunk) return objs;
    bool found = false;
    loadChunkObjects(worldPath, dimensionName, chunk->gridX, chunk->gridZ, *objs, found);
    return objs;
}

bool WorldManager::saveChunk(const std::string& filename,
    const std::string& dimensionName,
    std::shared_ptr<Terrain> chunk) {
    if (filename.empty() || !chunk) return false;

    std::string worldKey = normalizeWorldKey(filename);
    std::string chunkKey = makeChunkKey(chunk->gridX, chunk->gridZ);
    fs::path filePath = getChunkFilePath(filename, dimensionName, chunkKey);
    json chunkJson = terrainToJson(chunk);
    std::string payload = chunkJson.dump();

    {
        std::lock_guard<std::mutex> lock(stateMutex);
        uint64_t ver = nextWriteVersion++;
        CachedChunk& entry = chunkCache[worldKey][dimensionName][chunkKey];
        entry.data = std::move(chunkJson);
        entry.persistedOnDisk = false;
        entry.version = ver;

        auto mwIt = missingChunks.find(worldKey);
        if (mwIt != missingChunks.end()) {
            auto mdIt = mwIt->second.find(dimensionName);
            if (mdIt != mwIt->second.end()) {
                mdIt->second.erase(chunkKey);
            }
        }

        PendingWrite write;
        write.filePath = filePath.string();
        write.worldKey = worldKey;
        write.dimensionName = dimensionName;
        write.chunkKey = chunkKey;
        write.payload = std::move(payload);
        write.version = ver;
        enqueueWriteLocked(std::move(write));
    }

    writeCV.notify_one();
    clearTerrainDirty(chunk);
    return true;
}

std::shared_ptr<Terrain> WorldManager::loadChunk(const std::string& worldPath,
    const std::string& dimensionName, std::shared_ptr<PerlinNoise> noise,
    int gridX, int gridZ, float noiseParams[3], ChunkManager& cm) {
    std::vector<std::shared_ptr<Instance>> objects;
    bool found = false;
    if (!loadChunkObjects(worldPath, dimensionName, gridX, gridZ, objects, found) || !found) {
        return nullptr;
    }

    auto chunk = std::make_shared<Terrain>(gridX, gridZ, cm.chunkSize, cm.chunkSize, cm.gridSpacing, cm.heightScale);
    chunk->noise = noise;
    chunk->objects = std::move(objects);

    if (cm.thisDim) {
        float chunkWorldSize = (cm.chunkSize - 1) * cm.gridSpacing;
        float chunkCenterX = (gridX + 0.5f) * chunkWorldSize;
        float chunkCenterZ = (gridZ + 0.5f) * chunkWorldSize;
        chunk->setDimension(cm.thisDim);
        auto biome = cm.thisDim->getBiomeAt(chunkCenterX, chunkCenterZ, noise);
        if (!biome) biome = BiomePresets::createPlainsBiome();
        chunk->generateWithBiome(biome, cm.seed);
        chunk->generateMaterials(noise, 0.2f);
        return chunk;
    }

    if (noiseParams) {
        chunk->generate(noiseParams[0], static_cast<int>(noiseParams[1]), noiseParams[2], false);
    }
    return chunk;
}

bool WorldManager::save(const std::string& filename,
    const std::map<std::string, std::shared_ptr<Dimension>>& dimensions) {
    if (filename.empty()) return false;

    json j;
    {
        std::ifstream inFile(filename);
        if (inFile.is_open()) {
            try {
                inFile >> j;
            }
            catch (...) {
                j = json::object();
            }
        }
        else {
            j = json::object();
        }
    }

    std::string worldKey = normalizeWorldKey(filename);

    // Import any uncached legacy embedded chunks before rewriting the lean world metadata file.
    if (j.contains("dimensions") && j["dimensions"].is_object()) {
        std::lock_guard<std::mutex> lock(stateMutex);
        for (auto& [dimName, dimJson] : j["dimensions"].items()) {
            if (!dimJson.is_object() || !dimJson.contains("chunks") || !dimJson["chunks"].is_object()) continue;
            auto& dimCache = chunkCache[worldKey][dimName];
            for (auto& [chunkKey, chunkJson] : dimJson["chunks"].items()) {
                if (dimCache.find(chunkKey) == dimCache.end()) {
                    dimCache.emplace(chunkKey, CachedChunk{ std::move(chunkJson), false, 0 });
                }
            }
        }
    }

    // Queue all dirty loaded chunks (including chunks whose nested children changed).
    for (const auto& [name, dim] : dimensions) {
        if (!dim) continue;
        for (const auto& [id, chunk] : dim->chunks) {
            if (hasDirtyInstance(chunk)) {
                saveChunk(filename, name, chunk);
            }
        }
    }

    // Ensure any unpersisted legacy chunks are migrated to per-chunk files.
    {
        std::lock_guard<std::mutex> lock(stateMutex);
        auto wIt = chunkCache.find(worldKey);
        if (wIt != chunkCache.end()) {
            for (auto& [dimName, dimCache] : wIt->second) {
                for (auto& [chunkKey, cached] : dimCache) {
                    if (!cached.persistedOnDisk && cached.version == 0) {
                        uint64_t ver = nextWriteVersion++;
                        cached.version = ver;
                        PendingWrite write;
                        write.filePath = getChunkFilePath(filename, dimName, chunkKey).string();
                        write.worldKey = worldKey;
                        write.dimensionName = dimName;
                        write.chunkKey = chunkKey;
                        write.payload = cached.data.dump();
                        write.version = ver;
                        enqueueWriteLocked(std::move(write));
                    }
                }
            }
        }
    }
    writeCV.notify_one();
    flushPendingSaves();

    json dimsJson = json::object();
    for (const auto& [name, dim] : dimensions) {
        if (!dim) continue;
        dimsJson[name] = dimensionToJson(dim);
    }

    j["version"] = 2;
    j["chunkStorage"] = "external";
    j["dimensions"] = std::move(dimsJson);
    j["lastPlayed"] = std::time(nullptr);

    if (!writeFileAtomic(filename, j.dump(2))) {
        std::cerr << "Failed to open file for saving: " << filename << std::endl;
        return false;
    }

    std::cout << "World saved to " << filename << std::endl;
    return true;
}

bool WorldManager::load(const std::string& filename,
    std::map<std::string, std::shared_ptr<Dimension>>& dimensions,
    std::shared_ptr<PerlinNoise> perlinNoise, ChunkManager& cm) {
    (void)perlinNoise;
    (void)cm;

    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Failed to open file for loading: " << filename << std::endl;
        return false;
    }

    json j;
    try {
        file >> j;
    }
    catch (const std::exception& e) {
        std::cerr << "JSON parse error: " << e.what() << std::endl;
        return false;
    }

    int version = j.value("version", 1);
    if (version != 1 && version != 2) {
        std::cerr << "Unsupported world version: " << version << std::endl;
        return false;
    }

    clearCache(filename);
    std::string worldKey = normalizeWorldKey(filename);

    if (j.contains("dimensions") && j["dimensions"].is_object()) {
        std::lock_guard<std::mutex> lock(stateMutex);
        auto& worldCache = chunkCache[worldKey];
        for (auto& [name, dimJson] : j["dimensions"].items()) {
            auto dim = jsonToDimension(dimJson, name);
            dimensions[name] = dim;

            if (dimJson.contains("chunks") && dimJson["chunks"].is_object()) {
                auto& dimCache = worldCache[name];
                dimCache.reserve(dimJson["chunks"].size());
                for (auto& [chunkKey, chunkJson] : dimJson["chunks"].items()) {
                    dimCache.emplace(chunkKey, CachedChunk{ std::move(chunkJson), false, 0 });
                }
            }
        }
    }

    std::cout << "World loaded from " << filename << std::endl;
    return true;
}

std::vector<std::shared_ptr<Dimension>> WorldManager::getDimensions() {
    return std::vector<std::shared_ptr<Dimension>>();
}

int WorldManager::getWorldSeed(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        std::cerr << "Failed to open file for loading: " << filepath << std::endl;
        return -1;
    }

    json j;
    try {
        file >> j;
    }
    catch (const std::exception& e) {
        std::cerr << "JSON parse error: " << e.what() << std::endl;
        return -1;
    }
    return j.value("seed", 12345);
}

std::string WorldManager::getWorldName(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        std::cerr << "Failed to open file for loading: " << filepath << std::endl;
        return "None";
    }

    json j;
    try {
        file >> j;
    }
    catch (const std::exception& e) {
        std::cerr << "JSON parse error: " << e.what() << std::endl;
        return "None";
    }
    return j.value("name", "None");
}

bool WorldManager::createNewWorld(const std::string& filename,
    const std::string& worldName,
    int seed) {

    std::cout << "Creating new world: " << worldName << std::endl;

    json worldJson;
    worldJson["version"] = 2;
    worldJson["chunkStorage"] = "external";
    worldJson["name"] = worldName;
    worldJson["seed"] = seed;
    worldJson["created"] = std::time(nullptr);
    worldJson["lastPlayed"] = std::time(nullptr);

    json dimsJson = json::object();

    json dimJson;
    dimJson["spawnPoint"] = { 0, 10, 0 };
    dimJson["noiseParams"] = { 0.05f, 6.0f, 0.5f };
    dimJson["fogStart"] = 0.5f;
    dimJson["hasClouds"] = true;
    dimJson["cloudsScale"] = 0.00003f;
    dimJson["cloudsDensity"] = 0.8f;
    dimJson["cloudsCover"] = 0.4f;
    dimJson["cloudsWind"] = { 0.001f, 0.0f, 0.001f };
    dimJson["cavesEnabled"] = true;
    dimJson["biomeScale"] = 0.0018f;

    auto materialSet = MaterialPresets::createOverworldSet();
    dimJson["materialSet"] = materialSetToJson(materialSet);

    json biomesJson = json::array();
    biomesJson.push_back(biomeToJson(BiomePresets::createPlainsBiome()));
    biomesJson.push_back(biomeToJson(BiomePresets::createMountainsBiome()));
    biomesJson.push_back(biomeToJson(BiomePresets::createFieldsBiome()));
    biomesJson.push_back(biomeToJson(BiomePresets::createPineWoodsBiome()));
    biomesJson.push_back(biomeToJson(BiomePresets::createGreatwoodsBiome()));
    biomesJson.push_back(biomeToJson(BiomePresets::createDesertsBiome()));
    dimJson["biomes"] = biomesJson;

    json sunLight;
    sunLight["name"] = "SunLight";
    sunLight["type"] = 0;
    sunLight["enabled"] = true;
    sunLight["direction"] = { 0, -1, 0 };
    sunLight["color"] = { 1.0f, 1.0f, 0.9f };
    sunLight["intensity"] = 1.2f;

    json moonLight;
    moonLight["name"] = "MoonLight";
    moonLight["type"] = 0;
    moonLight["enabled"] = false;
    moonLight["direction"] = { 0, 1, 0 };
    moonLight["color"] = { 0.9f, 0.9f, 1.0f };
    moonLight["intensity"] = 0.1f;

    json celestialBodiesJson = json::array();

    json sunBody;
    sunBody["sourceLight"] = sunLight;
    sunBody["name"] = "Sun";
    sunBody["size"] = 5.0f;
    sunBody["softness"] = 0.3f;
    sunBody["texturePath"] = "assets/images/skybox/overworld/sun.png";
    sunBody["textureId"] = 0;

    json moonBody;
    moonBody["sourceLight"] = moonLight;
    moonBody["name"] = "Moon";
    moonBody["size"] = 2.75f;
    moonBody["softness"] = 0.15f;
    moonBody["texturePath"] = "assets/images/skybox/overworld/moon.png";
    moonBody["textureId"] = 0;

    celestialBodiesJson.push_back(sunBody);
    celestialBodiesJson.push_back(moonBody);

    dimJson["celestialBodies"] = celestialBodiesJson;
    dimJson["dayNightCycle_Enabled"] = true;
    dimJson["dayNightCycle_Speed"] = 0.0015f;
    dimJson["timeOfDay"] = 0.35f;
    dimJson["skybox"] = {
        "assets/images/skybox/overworld/right.jpg",
        "assets/images/skybox/overworld/left.jpg",
        "assets/images/skybox/overworld/top.jpg",
        "assets/images/skybox/overworld/bottom.jpg",
        "assets/images/skybox/overworld/front.jpg",
        "assets/images/skybox/overworld/back.jpg"
    };
    dimsJson["overworld"] = dimJson;

    worldJson["dimensions"] = dimsJson;
    if (!writeFileAtomic(filename, worldJson.dump(2))) {
        std::cerr << "Failed to create world file: " << filename << std::endl;
        return false;
    }

    std::cout << "New world created: " << filename << std::endl;
    return true;
}

std::vector<WorldInfo> WorldManager::listWorlds(const std::string& dir) const {
    std::vector<WorldInfo> result;
    std::error_code ec;
    fs::path root(dir);
    if (!fs::exists(root, ec)) {
        fs::create_directories(root, ec);
        return result;
    }
    if (!fs::is_directory(root, ec)) {
        return result;
    }

    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec) || entry.path().extension() != ".json") continue;

        WorldInfo info;
        info.id = entry.path().stem().string();
        info.name = info.id;
        info.path = entry.path().generic_string();
        info.seed = 0;
        info.version = 1;

        std::ifstream file(entry.path());
        if (file.is_open()) {
            try {
                json j;
                file >> j;
                if (j.is_object()) {
                    info.name = j.value("name", info.id);
                    info.seed = j.value("seed", 0);
                    info.version = j.value("version", 1);
                    if (j.contains("created") && j["created"].is_number()) {
                        info.createdAt = j["created"].get<int64_t>();
                    }
                    if (j.contains("lastPlayed") && j["lastPlayed"].is_number()) {
                        info.lastPlayedAt = j["lastPlayed"].get<int64_t>();
                    }
                }
            }
            catch (...) {
                // Keep fallback filename metadata for unreadable saves.
            }
        }
        result.push_back(std::move(info));
    }

    std::sort(result.begin(), result.end(), [](const WorldInfo& a, const WorldInfo& b) {
        return a.name < b.name;
    });
    return result;
}

bool WorldManager::deleteWorld(const std::string& filepath, const std::string& worldsRoot) {
    if (filepath.empty() || worldsRoot.empty()) return false;

    std::error_code ec;
    fs::path rootAbs = fs::weakly_canonical(fs::path(worldsRoot), ec);
    if (ec || rootAbs.empty()) return false;

    fs::path rawTarget(filepath);
    if (rawTarget.extension() != ".json") return false;
    for (const auto& part : rawTarget) {
        if (part == "..") return false;
    }

    fs::path targetAbs = fs::weakly_canonical(rawTarget, ec);
    if (ec || targetAbs.empty() || targetAbs == rootAbs) return false;

    // Ensure target stays strictly inside worldsRoot (direct child .json file).
    if (targetAbs.parent_path() != rootAbs) return false;
    if (!fs::exists(targetAbs, ec) || !fs::is_regular_file(targetAbs, ec)) return false;

    flushPendingSaves();
    clearCache(filepath);

    fs::remove(targetAbs, ec);
    if (ec) return false;

    fs::path chunksDir = rootAbs / (targetAbs.stem().string() + "_chunks");
    std::error_code dirEc;
    if (fs::exists(chunksDir, dirEc) && fs::is_directory(chunksDir, dirEc)) {
        fs::remove_all(chunksDir, dirEc);
    }

    return true;
}