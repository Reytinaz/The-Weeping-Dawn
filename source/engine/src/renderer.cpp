#include "renderer.hpp"
#include "glad.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr int kMaxShaderLights = 16;

float smoothstepFloat(float edge0, float edge1, float x) {
    float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
}

Renderer::Renderer(int w, int h) : width(w), height(h), chunkManager(nullptr), postProcess(nullptr), currentDimension(nullptr), shader(nullptr), shadowMap(nullptr) {}

Renderer::~Renderer() {
    delete shadowMap;
    delete shader;
    delete postProcess;
    if (whiteTexture) glDeleteTextures(1, &whiteTexture);
    if (depthFBO) glDeleteFramebuffers(1, &depthFBO);
    if (depthTexture) glDeleteTextures(1, &depthTexture);
    if (sunMaskFbo) glDeleteFramebuffers(1, &sunMaskFbo);
    if (sunMaskTexture) glDeleteTextures(1, &sunMaskTexture);
    if (moonMaskFbo) glDeleteFramebuffers(1, &moonMaskFbo);
    if (moonMaskTexture) glDeleteTextures(1, &moonMaskTexture);
}

bool Renderer::init() {
    shader = new Shader();
    shadowMap = new ShadowMap(4096);
    postProcess = new PostProcess(width, height);

    std::string vertex = R"(
        #version 330 core

        layout (location = 0) in vec3 aPos;
        layout (location = 1) in vec3 aNormal;
        layout (location = 2) in vec2 aTexCoord;
        layout (location = 3) in float aMaterial1;
        layout (location = 4) in float aMaterial2;
        layout (location = 5) in float aMaterial3;

        out vec3 FragPos;
        out vec3 Normal;
        out vec2 TexCoord;
        out float ViewDepth;
        out float WorldHeight;

        out float vMaterial1;
        out float vMaterial2;
        out float vMaterial3;

        uniform mat4 model;
        uniform mat4 view;
        uniform mat4 projection;

        void main() {
            vec4 worldPos = model * vec4(aPos, 1.0);
            vec4 viewPos = view * worldPos;

            FragPos = worldPos.xyz;
            Normal = mat3(transpose(inverse(model))) * aNormal;
            TexCoord = aTexCoord;

            vMaterial1 = aMaterial1;
            vMaterial2 = aMaterial2;
            vMaterial3 = aMaterial3;

            ViewDepth = -viewPos.z;
            WorldHeight = worldPos.y;

            gl_Position = projection * viewPos;
        }
    )";

    std::string sampleShadowHelper = "        float sampleShadowMap(int idx, vec3 uvc) {\n";
    std::string texelSizeHelper = "        vec2 getShadowMapTexel(int idx) {\n";
    for (int i = 0; i < MAX_CASCADES; ++i) {
        std::string idxStr = std::to_string(i);
        if (i == 0) {
            sampleShadowHelper += "            if (idx == 0) return texture(shadowMaps[0], uvc);\n";
            texelSizeHelper += "            if (idx == 0) return 1.0 / vec2(textureSize(shadowMaps[0], 0));\n";
        }
        else if (i < MAX_CASCADES - 1) {
            sampleShadowHelper += "            else if (idx == " + idxStr + ") return texture(shadowMaps[" + idxStr + "], uvc);\n";
            texelSizeHelper += "            else if (idx == " + idxStr + ") return 1.0 / vec2(textureSize(shadowMaps[" + idxStr + "], 0));\n";
        }
        else {
            sampleShadowHelper += "            return texture(shadowMaps[" + idxStr + "], uvc);\n";
            texelSizeHelper += "            return 1.0 / vec2(textureSize(shadowMaps[" + idxStr + "], 0));\n";
        }
    }
    sampleShadowHelper += "        }\n";
    texelSizeHelper += "        }\n";

    std::string fragment = R"(
        #version 330 core
        out vec4 FragColor;

        in vec2 TexCoord;
        in vec3 FragPos;
        in vec3 Normal;
        in float ViewDepth;
        in float WorldHeight;

        in float vMaterial1;
        in float vMaterial2;
        in float vMaterial3;

        uniform sampler2DShadow shadowMaps[)" + std::to_string(MAX_CASCADES) + R"(];
        uniform mat4 lightSpaceMatrices[)" + std::to_string(MAX_CASCADES) + R"(];
        uniform float cascadeSplits[)" + std::to_string(MAX_CASCADES + 1) + R"(];
        uniform float cascadeTexelSizes[)" + std::to_string(MAX_CASCADES) + R"(];
        uniform float cascadeDepthRanges[)" + std::to_string(MAX_CASCADES) + R"(];
        uniform int numCascades;
        uniform float shadowStrength;
        uniform vec3 shadowLightDir;

        uniform sampler2D diffuseTexture;
        uniform samplerCube skybox;
        uniform float reflectivity;
        uniform vec3 viewPos;
        uniform vec3 objectColor;
        uniform float ambientStrength;
        uniform float specularStrength;
        uniform float shininess;
        uniform float bias;
        uniform float gamma;

        #define MAX_LIGHTS )" + std::to_string(kMaxShaderLights) + R"(
        struct Light {
            int type;
            vec3 position;
            vec3 direction;
            vec3 color;
            float intensity;
            float constant;
            float linear;
            float quadratic;
            float cutOff;
            float outerCutOff;
        };
        uniform Light lights[MAX_LIGHTS];
        uniform int numLights;

        uniform sampler2D materialTextures[16];
        uniform vec3 materialColors[16];
        uniform float materialUVScale[16];
        uniform int materialCount;

        uniform float chunkSize = 16.0;
        uniform int isTerrain;

        uniform float slopeShadowStrength = 0.5;
        uniform float slopeShadowSmooth = 0.5;

        uniform float fogStart;
        uniform float fogEnd;
        uniform vec3 skyColor;

        float noise2D(vec2 p) {
            return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
        }
        float smoothNoise(vec2 p) {
            vec2 i = floor(p);
            vec2 f = fract(p);
            f = f * f * (3.0 - 2.0 * f);
            float a = mix(noise2D(i), noise2D(i + vec2(1.0, 0.0)), f.x);
            float b = mix(noise2D(i + vec2(0.0, 1.0)), noise2D(i + vec2(1.0, 1.0)), f.x);
            return mix(a, b, f.y);
        }

)" + sampleShadowHelper + texelSizeHelper + R"(
        float sampleCascade(int idx, vec3 worldPos, vec3 geomNorm, float NdotL) {
            float texelWorld = cascadeTexelSizes[idx];
            float depthRange = max(cascadeDepthRanges[idx], 1.0);
            float sinTheta = sqrt(max(1.0 - NdotL * NdotL, 0.0));
            float normalOffset = texelWorld * (0.9 + 1.8 * sinTheta);
            vec3 biasedPos = worldPos + geomNorm * normalOffset;

            vec4 fragPosLightSpace = lightSpaceMatrices[idx] * vec4(biasedPos, 1.0);
            vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;
            projCoords = projCoords * 0.5 + 0.5;

            if (projCoords.x <= 0.0 || projCoords.x >= 1.0 ||
                projCoords.y <= 0.0 || projCoords.y >= 1.0 ||
                projCoords.z >= 1.0) {
                return 1.0;
            }

            float depthBias = (0.35 * texelWorld + 1.0 * texelWorld * sinTheta) / depthRange;
            depthBias = clamp(depthBias, 0.00005, 0.005);
            float compareDepth = clamp(projCoords.z - depthBias, 0.0, 1.0);

            vec2 invTexSize = getShadowMapTexel(idx);
            float lit = 0.0;
            for (int x = -1; x <= 1; ++x) {
                for (int y = -1; y <= 1; ++y) {
                    vec2 uv = projCoords.xy + vec2(x, y) * invTexSize;
                    lit += sampleShadowMap(idx, vec3(uv, compareDepth));
                }
            }
            return lit / 9.0;
        }

        vec3 calcLightContribution(Light light, vec3 norm, vec3 fragPos, vec3 viewDir, out float diffOut) {
            vec3 lightDir = vec3(0.0, 1.0, 0.0);
            float attenuation = 1.0;
            float intensity = light.intensity;
            diffOut = 0.0;

            if (light.type == 0) {
                float dirLen = length(light.direction);
                if (dirLen <= 1e-5) return vec3(0.0);
                lightDir = -light.direction / dirLen;
            } else if (light.type == 1) {
                vec3 lightVec = light.position - fragPos;
                float dist = length(lightVec);
                if (dist > 1e-5) lightDir = lightVec / dist;
                float denom = max(light.constant + light.linear * dist + light.quadratic * dist * dist, 1e-4);
                attenuation = 1.0 / denom;
            } else if (light.type == 2) {
                vec3 lightVec = light.position - fragPos;
                float dist = length(lightVec);
                if (dist > 1e-5) lightDir = lightVec / dist;
                float dirLen = length(light.direction);
                if (dirLen <= 1e-5) return vec3(0.0);
                float theta = dot(lightDir, -light.direction / dirLen);
                float epsilon = max(light.cutOff - light.outerCutOff, 1e-4);
                float spotFactor = clamp((theta - light.outerCutOff) / epsilon, 0.0, 1.0);
                float denom = max(light.constant + light.linear * dist + light.quadratic * dist * dist, 1e-4);
                attenuation = spotFactor / denom;
            } else {
                return vec3(0.0);
            }

            float diff = max(dot(norm, lightDir), 0.0);
            diffOut = diff;
            vec3 diffuse = diff * light.color * intensity * attenuation;
            vec3 halfVec = lightDir + viewDir;
            float halfLen = length(halfVec);
            vec3 halfDir = (halfLen > 1e-5) ? (halfVec / halfLen) : norm;
            float spec = pow(max(dot(norm, halfDir), 0.0), max(shininess, 1.0));
            vec3 specular = specularStrength * spec * light.color * intensity * attenuation;
            return diffuse + specular;
        }

        vec4 getMaterialColor() {
            if (isTerrain == 0) {
                vec2 flippedUV = vec2(TexCoord.x, 1.0 - TexCoord.y);
                return texture(diffuseTexture, flippedUV);
            }
            if (materialCount <= 0) {
                return vec4(objectColor, 1.0);
            }

            int matIdx1 = clamp(int(round(vMaterial1)), 0, max(materialCount - 1, 0));
            int matIdx2 = clamp(int(round(vMaterial2)), 0, max(materialCount - 1, 0));
            float blend = clamp(vMaterial3, 0.0, 1.0);

            float uvScale1 = max(materialUVScale[matIdx1], 1e-4);
            float uvScale2 = max(materialUVScale[matIdx2], 1e-4);
            vec2 baseUV1 = TexCoord * (chunkSize / uvScale1);
            vec2 baseUV2 = TexCoord * (chunkSize / uvScale2);

            float noiseScale = 0.25;
            float offsetStrength = 0.5;

            vec2 worldPos = FragPos.xz;
            float offsetX = smoothNoise(worldPos * noiseScale + vec2(0.0, 0.0)) * 2.0 - 1.0;
            float offsetY = smoothNoise(worldPos * noiseScale + vec2(1.0, 2.0)) * 2.0 - 1.0;
            vec2 offset = vec2(offsetX, offsetY) * offsetStrength;

            vec2 finalUV1 = baseUV1 + offset;
            vec2 finalUV2 = baseUV2 + offset;

            vec4 col1 = texture(materialTextures[matIdx1], finalUV1);
            if (col1.r + col1.g + col1.b < 0.01) col1 = vec4(materialColors[matIdx1], 1.0);

            vec4 col2 = texture(materialTextures[matIdx2], finalUV2);
            if (col2.r + col2.g + col2.b < 0.01) col2 = vec4(materialColors[matIdx2], 1.0);

            return mix(col1, col2, blend);
        }

        void main() {
            vec4 materialColor = getMaterialColor();
            if (materialColor.a < 0.1) discard;

            float normLen = length(Normal);
            vec3 norm = (normLen > 1e-5) ? (Normal / normLen) : vec3(0.0, 1.0, 0.0);
            vec3 toView = viewPos - FragPos;
            float dist = length(toView);
            vec3 viewDir = (dist > 1e-5) ? (toView / dist) : vec3(0.0, 0.0, 1.0);

            float shadowFactor = 1.0;
            if (shadowStrength > 0.001 && numCascades > 0 &&
                ViewDepth >= cascadeSplits[0] && ViewDepth <= cascadeSplits[numCascades]) {
                int cascadeIndex = 0;
                for (int i = 0; i < numCascades - 1; ++i) {
                    if (ViewDepth > cascadeSplits[i + 1]) cascadeIndex = i + 1;
                }
                float shadowNdotL = max(dot(norm, shadowLightDir), 0.0);
                shadowFactor = sampleCascade(cascadeIndex, FragPos, norm, shadowNdotL);

                if (cascadeIndex < numCascades - 1) {
                    float splitNear = cascadeSplits[cascadeIndex];
                    float splitFar = cascadeSplits[cascadeIndex + 1];
                    float blendBand = (splitFar - splitNear) * 0.12;
                    float distToEdge = splitFar - ViewDepth;
                    if (blendBand > 0.001 && distToEdge < blendBand) {
                        float nextShadow = sampleCascade(cascadeIndex + 1, FragPos, norm, shadowNdotL);
                        float t = clamp(1.0 - distToEdge / blendBand, 0.0, 1.0);
                        shadowFactor = mix(shadowFactor, nextShadow, t);
                    }
                }
                else {
                    float maxDist = cascadeSplits[numCascades];
                    float fadeBand = max(maxDist * 0.1, 0.001);
                    float fade = clamp((maxDist - ViewDepth) / fadeBand, 0.0, 1.0);
                    shadowFactor = mix(1.0, shadowFactor, fade);
                }
            }

            vec3 sunDir = (numLights > 0 && length(lights[0].direction) > 1e-5)
                ? normalize(-lights[0].direction)
                : shadowLightDir;
            float NdotL = dot(norm, sunDir);
            float slopeFactor = smoothstep(-slopeShadowSmooth, slopeShadowSmooth, NdotL);
            float slopeShadow = mix(1.0 - slopeShadowStrength, 1.0, slopeFactor);
            float mainShadow = mix(1.0, shadowFactor, shadowStrength) * slopeShadow;

            vec3 lighting = vec3(0.0);
            float sunDiff = 0.0;
            int lightCount = min(numLights, MAX_LIGHTS);
            for (int i = 0; i < lightCount; ++i) {
                float diffFactor = 0.0;
                vec3 contrib = calcLightContribution(lights[i], norm, FragPos, viewDir, diffFactor);
                if (i == 0 && lights[i].type == 0) {
                    sunDiff = diffFactor;
                    lighting += contrib * mainShadow;
                }
                else {
                    lighting += contrib;
                }
            }

            vec3 ambientColor = (numLights > 0) ? lights[0].color : vec3(1.0);
            vec3 ambient = ambientStrength * ambientColor;
            vec3 directLight = (ambient + lighting) * materialColor.rgb;

            float reflectionStrength = reflectivity * pow(sunDiff, 0.5);
            vec3 incident = -viewDir;
            vec3 reflection = reflect(incident, norm);
            vec3 skyReflection = texture(skybox, reflection).rgb;
            vec3 finalColor = mix(directLight, skyReflection, reflectionStrength);

            vec3 fogColor = texture(skybox, incident).rgb * skyColor;
            float fogRange = max(fogEnd - fogStart, 1e-4);
            float fogFactor = clamp((dist - fogStart) / fogRange, 0.0, 1.0);
            finalColor = mix(finalColor, fogColor, fogFactor);

            FragColor = vec4(finalColor, materialColor.a);
        }
    )";

    if (!shader->loadFromSource(vertex, fragment)) {
        std::cerr << "Failed to load shaders" << std::endl;
        return false;
    }
    if (!shadowMap->init()) {
        std::cerr << "Failed to init shadow map" << std::endl;
        delete shadowMap;
        shadowMap = nullptr;
        return false;
    }
    if (!postProcess->init()) {
        std::cerr << "Failed to init post process" << std::endl;
        delete postProcess;
        postProcess = nullptr;
        return false;
    }

    shader->use();
    shader->setUniform("ambientStrength", 0.3f);
    shader->setUniform("specularStrength", 0.0f);
    shader->setUniform("shininess", 32.0f);
    shader->setUniform("reflectivity", 0.0f);
    shader->setUniform("bias", 0.001f);
    shader->setUniform("gamma", 2.2f);
    shader->setUniform("skybox", 2);
    shader->setUniform("diffuseTexture", 1);
    shader->setUniform("chunkSize", 16.0f);
    shader->setUniform("slopeShadowStrength", 0.5f);
    shader->setUniform("slopeShadowSmooth", 0.5f);

    //glEnable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_DEPTH_TEST);
    glCullFace(GL_BACK);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.2f, 0.2f, 0.2f, 1.0f);

    glGenTextures(1, &whiteTexture);
    glBindTexture(GL_TEXTURE_2D, whiteTexture);
    unsigned char whitePixel[] = { 255, 255, 255, 255 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, whitePixel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    glGenFramebuffers(1, &sunMaskFbo);
    glGenTextures(1, &sunMaskTexture);
    glBindTexture(GL_TEXTURE_2D, sunMaskTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, sunMaskFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sunMaskTexture, 0);

    glGenFramebuffers(1, &moonMaskFbo);
    glGenTextures(1, &moonMaskTexture);
    glBindTexture(GL_TEXTURE_2D, moonMaskTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, moonMaskFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, moonMaskTexture, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    std::cout << "Renderer initilized successfuly" << std::endl;
    return true;
}

void Renderer::setSize(int w, int h) {
    if (w <= 0 || h <= 0) return;
    width = w; height = h;
    if (camera) camera->aspectRatio = static_cast<float>(w) / static_cast<float>(h);
    glViewport(0, 0, w, h);
}

void Renderer::setDebug(bool b) {
    debugEnabled = b;
}

void Renderer::clear() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::render(const std::vector<std::shared_ptr<Object3D>>& objects, const std::vector<std::shared_ptr<SourceLight>>& lights, float viewDistance, float gamma) {
    if (!shader || !shadowMap || !camera || !postProcess) return;
    if (!currentDimension) return;

    std::shared_ptr<SourceLight> globalLight;
    for (auto& body : currentDimension->celestialBodies) {
        if (body && body->name == currentDimension->mainLightSource) {
            globalLight = body->sourceLight;
            break;
        }
    }

    if (!globalLight) return;

    Vector3 sunTravelDir = globalLight->getWorldDirection();
    float sunDirLen = sunTravelDir.length();
    if (sunDirLen > 1e-5f) {
        sunTravelDir = sunTravelDir * (1.0f / sunDirLen);
    }
    else {
        sunTravelDir = Vector3(0.0f, -1.0f, 0.0f);
    }
    float sunElevation = -sunTravelDir.y;
    bool mainLightActive = globalLight->enabled && globalLight->type == DIRECTIONAL_LIGHT;
    float shadowStrength = mainLightActive ? smoothstepFloat(0.03f, 0.22f, sunElevation) : 0.0f;

    // Keep shadow distance independent of sun angle so cascade radii stay stable.
    float maxShadowFar = std::max(30.0f, camera->farPlane);
    float shadowDist = std::clamp(viewDistance * 160.0f, 30.0f, maxShadowFar);

    shadowMap->render(objects, *camera, globalLight, shadowDist);

    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    clear();
    shader->use();

    Matrix4 view = camera->getViewMatrix();
    Matrix4 proj = camera->getProjectionMatrix();
    shader->setUniform("view", view);
    shader->setUniform("projection", proj);
    shader->setUniform("viewPos", camera->position);
    shader->setUniform("gamma", gamma);
    shader->setUniform("fogStart", (viewDistance * 170.0f) * currentDimension->fogStart);
    shader->setUniform("fogEnd", viewDistance * 170.0f);
    shader->setUniform("skyColor", currentDimension->skyColor);
    if (currentDimension->skybox) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_CUBE_MAP, currentDimension->skybox->getTextureID());
    }

    const unsigned int shadowUnitStart = 5;
    shadowMap->bindCascadeTextures(shadowUnitStart);

    for (int i = 0; i < MAX_CASCADES; ++i) {
        shader->setUniform("shadowMaps[" + std::to_string(i) + "]", static_cast<int>(shadowUnitStart + i));
    }

    const auto& cascades = shadowMap->getCascades();
    for (int i = 0; i < MAX_CASCADES; ++i) {
        std::string idx = std::to_string(i);
        shader->setUniform("lightSpaceMatrices[" + idx + "]", cascades[i].lightSpaceMatrix);
        shader->setUniform("cascadeTexelSizes[" + idx + "]", cascades[i].texelSize);
        shader->setUniform("cascadeDepthRanges[" + idx + "]", cascades[i].depthRange);
    }

    const auto& distances = shadowMap->getCascadeDistances();
    for (int i = 0; i <= MAX_CASCADES; ++i) {
        shader->setUniform("cascadeSplits[" + std::to_string(i) + "]", distances[i]);
    }

    Vector3 shadowLightDir = (-shadowMap->getEffectiveLightDir()).normalized();
    shader->setUniform("numCascades", MAX_CASCADES);
    shader->setUniform("shadowStrength", shadowStrength);
    shader->setUniform("shadowLightDir", shadowLightDir);

    std::vector<SourceLight*> activeLights;
    for (auto& body : currentDimension->celestialBodies) {
        if (body && body->sourceLight && body->sourceLight->enabled &&
            body->name == currentDimension->mainLightSource) {
            activeLights.push_back(body->sourceLight.get());
            break;
        }
    }
    for (auto& body : currentDimension->celestialBodies) {
        if (body && body->sourceLight && body->sourceLight->enabled &&
            body->name != currentDimension->mainLightSource) {
            activeLights.push_back(body->sourceLight.get());
        }
    }
    for (auto& light : lights) {
        if (light && light->enabled) {
            activeLights.push_back(light.get());
        }
    }

    int numActive = std::min(static_cast<int>(activeLights.size()), kMaxShaderLights);
    shader->setUniform("numLights", numActive);

    for (int i = 0; i < numActive; ++i) {
        const auto& L = activeLights[i];
        std::string base = "lights[" + std::to_string(i) + "]";
        shader->setUniform(base + ".type", static_cast<int>(L->type));
        shader->setUniform(base + ".position", L->getWorldPosition());
        shader->setUniform(base + ".direction", L->getWorldDirection());
        shader->setUniform(base + ".color", L->color);
        shader->setUniform(base + ".intensity", L->intensity);
        shader->setUniform(base + ".constant", L->constant);
        shader->setUniform(base + ".linear", L->linear);
        shader->setUniform(base + ".quadratic", L->quadratic);
        shader->setUniform(base + ".cutOff", static_cast<float>(std::cos(L->cutOff * 3.14159f / 180.0f)));
        shader->setUniform(base + ".outerCutOff", static_cast<float>(std::cos(L->outerCutOff * 3.14159f / 180.0f)));
    }

    shader->setUniform("isTerrain", 0);
    shader->setUniform("diffuseTexture", 1);
    for (auto& obj : objects) {
        if (!obj || !obj->initialized || !obj->isVisible()) continue;
        shader->setUniform("model", obj->getTransform());
        shader->setUniform("objectColor", obj->color[0], obj->color[1], obj->color[2]);

        glActiveTexture(GL_TEXTURE1);
        if (obj->diffuseTexture) {
            glBindTexture(GL_TEXTURE_2D, obj->diffuseTexture->getId());
        }
        else {
            glBindTexture(GL_TEXTURE_2D, whiteTexture);
        }

        obj->render();
    }

    shader->setUniform("isTerrain", 1);
    if (chunkManager) {
        auto chunks = chunkManager->getVisibleChunks();
        shader->setUniform("model", Matrix4::identity());
        shader->setUniform("objectColor", 1.0f, 1.0f, 1.0f);

        if (currentDimension->mergedMaterialSet) {
            auto globalSet = currentDimension->mergedMaterialSet;
            int count = std::min(static_cast<int>(globalSet->size()), 16);
            shader->setUniform("materialCount", count);

            for (int i = 0; i < count; ++i) {
                const auto& mat = globalSet->materials[i];
                if (mat->hasTexture && mat->getTextureId() == 0) {
                    mat->loadTexture();
                }
                std::string idx = std::to_string(i);
                glActiveTexture(GL_TEXTURE10 + i);
                if (mat->hasTexture && mat->getTextureId() != 0) {
                    glBindTexture(GL_TEXTURE_2D, mat->getTextureId());
                }
                else {
                    glBindTexture(GL_TEXTURE_2D, whiteTexture);
                }
                shader->setUniform("materialTextures[" + idx + "]", 10 + i);
                shader->setUniform("materialColors[" + idx + "]", mat->color.x, mat->color.y, mat->color.z);
                shader->setUniform("materialUVScale[" + idx + "]", mat->uvScale);
            }
        }
        else {
            shader->setUniform("materialCount", 0);
        }

        for (const auto& chunk : chunks) {
            if (!chunk) continue;
            if (chunk->getDiffuseTexture()) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, chunk->getDiffuseTexture()->getId());
            }
            chunk->draw();
        }
    }

    if (debugEnabled) {
       //debugRenderCascade(0);
    }
}

void Renderer::debugRenderCascade(int cascadeIndex) const {
    if (!shadowMap || cascadeIndex < 0 || cascadeIndex >= MAX_CASCADES) return;

    glViewport(0, 0, 200, 200);
    glDisable(GL_DEPTH_TEST);

    static Shader debugShader;
    static bool debugInit = false;
    if (!debugInit) {
        const char* vs = R"(
            #version 330 core
            layout (location = 0) in vec2 aPos;
            out vec2 TexCoords;
            void main() {
                TexCoords = aPos * 0.5 + 0.5;
                gl_Position = vec4(aPos, 0.0, 1.0);
            }
        )";
        const char* fs = R"(
            #version 330 core
            uniform sampler2D shadowMap;
            in vec2 TexCoords;
            out vec4 FragColor;
            void main() {
                float depth = texture(shadowMap, TexCoords).r;
                FragColor = vec4(vec3(depth), 1.0);
            }
        )";
        debugShader.loadFromSource(vs, fs);
        debugInit = true;
    }

    debugShader.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, shadowMap->getCascades()[cascadeIndex].depthTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    debugShader.setUniform("shadowMap", 0);

    static float quadVertices[] = { -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f };
    static unsigned int quadVAO = 0, quadVBO = 0;
    if (quadVAO == 0) {
        glGenVertexArrays(1, &quadVAO);
        glGenBuffers(1, &quadVBO);
        glBindVertexArray(quadVAO);
        glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        glEnableVertexAttribArray(0);
    }

    glBindVertexArray(quadVAO);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glEnable(GL_DEPTH_TEST);
    glViewport(0, 0, width, height);
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

Vector2 Renderer::getScreenPosition(const Vector3& worldPos) {
    Matrix4 view = camera->getViewMatrix();
    Matrix4 proj = camera->getProjectionMatrix();

    Vector4 clipPos = proj * view * Vector4(worldPos.x, worldPos.y, worldPos.z, 1.0f);

    if (clipPos.w == 0) return Vector2(0, 0);
    Vector3 ndc = Vector3(clipPos.x / clipPos.w, clipPos.y / clipPos.w, clipPos.z / clipPos.w);

    return Vector2(ndc.x * 0.5f + 0.5f, ndc.y * 0.5f + 0.5f);
}

void Renderer::renderLightMask(const SourceLight& light, unsigned int fbo) {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    //if (!light.enableGodRays || light.direction.y < 0.1f) {
    //    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    //    return;
    //}

    Vector3 worldPos = camera->position + light.direction * 1000.0f;
    Vector2 screenPos = getScreenPosition(worldPos);

    if (screenPos.u < 0 || screenPos.u > 1 || screenPos.v < 0 || screenPos.v > 1) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return;
    }

    static Shader maskShader;
    static unsigned int maskVao = 0, maskVbo = 0;
    static bool maskInit = false;

    if (!maskInit) {
        const char* vs = R"(
            #version 330 core
            layout (location = 0) in vec2 aPos;
            uniform mat4 model;
            void main() {
                gl_Position = model * vec4(aPos, 0.0, 1.0);
            }
        )";
        const char* fs = R"(
            #version 330 core
            out vec4 FragColor;
            uniform vec3 lightColor;
            void main() {
                FragColor = vec4(lightColor, 1.0);
            }
        )";
        if (!maskShader.loadFromSource(vs, fs)) {
            std::cerr << "Failed to load mask shader!" << std::endl;
            return;
        }

        float quad[] = { -1,-1, 1,-1, -1,1, 1,1 };
        glGenVertexArrays(1, &maskVao);
        glGenBuffers(1, &maskVbo);

        if (maskVao == 0 || maskVbo == 0) {
            std::cerr << "Failed to generate mask VAO/VBO!" << std::endl;
            return;
        }

        glBindVertexArray(maskVao);
        glBindBuffer(GL_ARRAY_BUFFER, maskVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        glEnableVertexAttribArray(0);
        maskInit = true;
    }

    float x = screenPos.u * 2.0f - 1.0f;
    float y = screenPos.v * 2.0f - 1.0f;
    float s = 1;

    Matrix4 model = Matrix4::translation(Vector3(x, y, 0)) *
        Matrix4::scale(Vector3(s, s, 1));

    maskShader.use();
    maskShader.setUniform("model", model);
    maskShader.setUniform("lightColor", light.color.x, light.color.y, light.color.z);

    glBindVertexArray(maskVao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::setChunkManager(ChunkManager* chunkManage) {
    chunkManager = chunkManage;
    if (shadowMap) {
        shadowMap->setChunkManager(chunkManage);
    }
}

void Renderer::setCurrentDimension(Dimension* dimension) {
    currentDimension = dimension;
}