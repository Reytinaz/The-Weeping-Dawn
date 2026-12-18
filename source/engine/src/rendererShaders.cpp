#include "rendererShaders.hpp"

namespace RendererShaders {

std::string buildMainVertexShader() {
    return R"(#version 330 core

        layout (location = 0) in vec3 aPos;
        layout (location = 1) in vec3 aNormal;
        layout (location = 2) in vec2 aTexCoord;
        layout (location = 3) in float aMaterial1;
        layout (location = 4) in float aMaterial2;
        layout (location = 5) in float aMaterial3;
        layout (location = 6) in float aSkyVisibility;

        out vec3 FragPos;
        out vec3 Normal;
        out vec2 TexCoord;
        out float ViewDepth;
        out float WorldHeight;

        out float vMaterial1;
        out float vMaterial2;
        out float vMaterial3;
        out float vSkyVisibility;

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
            vSkyVisibility = aSkyVisibility;

            ViewDepth = -viewPos.z;
            WorldHeight = worldPos.y;

            gl_Position = projection * viewPos;
        }
    )";
}

std::string buildMainFragmentShader(int maxCascades) {
    const int cascades = (maxCascades > 0) ? maxCascades : 1;

    std::string sampleShadowHelper = "        float sampleShadowMap(int idx, vec3 uvc) {\n";
    std::string texelSizeHelper = "        vec2 getShadowMapTexel(int idx) {\n";
    for (int i = 0; i < cascades; ++i) {
        std::string idxStr = std::to_string(i);
        if (i == 0) {
            sampleShadowHelper += "            if (idx == 0) return texture(shadowMaps[0], uvc);\n";
            texelSizeHelper += "            if (idx == 0) return 1.0 / vec2(textureSize(shadowMaps[0], 0));\n";
        }
        else if (i < cascades - 1) {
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

    std::string sampleMaterialHelper = "        vec4 sampleMaterialTexture(int idx, vec2 uv) {\n";
    for (int i = 0; i < 16; ++i) {
        std::string idxStr = std::to_string(i);
        if (i == 0) {
            sampleMaterialHelper += "            if (idx == 0) return texture(materialTextures[0], uv);\n";
        }
        else if (i < 15) {
            sampleMaterialHelper += "            else if (idx == " + idxStr + ") return texture(materialTextures[" + idxStr + "], uv);\n";
        }
        else {
            sampleMaterialHelper += "            return texture(materialTextures[15], uv);\n";
        }
    }
    sampleMaterialHelper += "        }\n";

    return R"(#version 330 core
        out vec4 FragColor;

        in vec2 TexCoord;
        in vec3 FragPos;
        in vec3 Normal;
        in float ViewDepth;
        in float WorldHeight;

        in float vMaterial1;
        in float vMaterial2;
        in float vMaterial3;
        in float vSkyVisibility;

        uniform sampler2DShadow shadowMaps[)" + std::to_string(cascades) + R"(];
        uniform mat4 lightSpaceMatrices[)" + std::to_string(cascades) + R"(];
        uniform float cascadeSplits[)" + std::to_string(cascades + 1) + R"(];
        uniform float cascadeTexelSizes[)" + std::to_string(cascades) + R"(];
        uniform float cascadeDepthRanges[)" + std::to_string(cascades) + R"(];
        uniform int numCascades;
        uniform int shadowFilterMode;
        uniform float shadowStrength;
        uniform vec3 shadowLightDir;

        uniform sampler2D diffuseTexture;
        uniform samplerCube skybox;
        uniform float reflectivity;
        uniform vec3 viewPos;
        uniform vec3 objectColor;
        uniform float ambientStrength;
        uniform vec3 ambientLightColor;
        uniform float specularStrength;
        uniform float shininess;
        uniform float bias;
        uniform float gamma;

        uniform samplerBuffer lightDataTex;
        uniform isamplerBuffer lightGridTex;
        uniform isamplerBuffer lightIndexTex;
        uniform int numDirLights;
        uniform int numPointLights;
        uniform int numTotalLights;
        uniform vec2 lightGridOrigin;
        uniform float lightGridInvCellSize;
        uniform int lightGridSize;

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

)" + sampleShadowHelper + texelSizeHelper + sampleMaterialHelper + R"(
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

            if (shadowFilterMode <= 0) {
                return sampleShadowMap(idx, vec3(projCoords.xy, compareDepth));
            }

            vec2 invTexSize = getShadowMapTexel(idx);
            if (shadowFilterMode == 1) {
                vec2 o = invTexSize * 0.55;
                float lit = sampleShadowMap(idx, vec3(projCoords.xy + vec2(-o.x, -o.y), compareDepth))
                          + sampleShadowMap(idx, vec3(projCoords.xy + vec2( o.x, -o.y), compareDepth))
                          + sampleShadowMap(idx, vec3(projCoords.xy + vec2(-o.x,  o.y), compareDepth))
                          + sampleShadowMap(idx, vec3(projCoords.xy + vec2( o.x,  o.y), compareDepth));
                return lit * 0.25;
            }

            float lit = 0.0;
            for (int x = -1; x <= 1; ++x) {
                for (int y = -1; y <= 1; ++y) {
                    vec2 uv = projCoords.xy + vec2(x, y) * invTexSize;
                    lit += sampleShadowMap(idx, vec3(uv, compareDepth));
                }
            }
            return lit / 9.0;
        }

        vec3 shadeBlinnPhong(vec3 lightDir, vec3 color, float intensity, float attenuation, vec3 norm, vec3 viewDir, out float diffOut) {
            float diff = max(dot(norm, lightDir), 0.0);
            diffOut = diff;
            if (diff <= 0.0 && specularStrength <= 1e-5) {
                return vec3(0.0);
            }
            vec3 radiance = color * (intensity * attenuation);
            vec3 result = diff * radiance;
            if (specularStrength > 1e-5 && diff > 0.0) {
                vec3 halfVec = lightDir + viewDir;
                float halfLen = length(halfVec);
                vec3 halfDir = (halfLen > 1e-5) ? (halfVec / halfLen) : norm;
                float ndh = max(dot(norm, halfDir), 0.0);
                float spec = (ndh > 0.0) ? pow(ndh, max(shininess, 1.0)) : 0.0;
                result += (specularStrength * spec) * radiance;
            }
            return result;
        }

        vec3 calcDirectionalLight(int idx, vec3 norm, vec3 viewDir, out float diffOut) {
            int base = idx * 4;
            vec3 dir = texelFetch(lightDataTex, base + 1).xyz;
            vec4 colInt = texelFetch(lightDataTex, base + 2);
            float dirLen = length(dir);
            if (dirLen <= 1e-5) {
                diffOut = 0.0;
                return vec3(0.0);
            }
            return shadeBlinnPhong(-dir / dirLen, colInt.rgb, colInt.a, 1.0, norm, viewDir, diffOut);
        }

        vec3 calcLocalLight(int idx, vec3 norm, vec3 fragPos, vec3 viewDir) {
            int base = idx * 4;
            vec4 posRange = texelFetch(lightDataTex, base);
            float range = posRange.w;
            vec3 toLight = posRange.xyz - fragPos;
            float distSq = dot(toLight, toLight);
            if (distSq >= range * range) {
                return vec3(0.0);
            }

            float dist = sqrt(max(distSq, 0.0));
            vec3 lightDir = (dist > 1e-5) ? (toLight / dist) : vec3(0.0, 1.0, 0.0);
            vec4 colInt = texelFetch(lightDataTex, base + 2);
            vec4 atten = texelFetch(lightDataTex, base + 3);

            float edgeFade = 1.0 - smoothstep(range * 0.78, range, dist);
            float denom = max(atten.x + atten.y * dist + atten.z * distSq, 1e-4);
            float attenuation = edgeFade / denom;

            if (idx >= numDirLights + numPointLights) {
                vec4 dirCut = texelFetch(lightDataTex, base + 1);
                float dirLen = length(dirCut.xyz);
                if (dirLen <= 1e-5) return vec3(0.0);
                float theta = dot(lightDir, -dirCut.xyz / dirLen);
                float cutOff = dirCut.w;
                float outerCutOff = atten.w;
                float epsilon = max(cutOff - outerCutOff, 1e-4);
                float spotFactor = clamp((theta - outerCutOff) / epsilon, 0.0, 1.0);
                if (spotFactor <= 0.0) return vec3(0.0);
                attenuation *= spotFactor;
            }

            float unusedDiff = 0.0;
            return shadeBlinnPhong(lightDir, colInt.rgb, colInt.a, attenuation, norm, viewDir, unusedDiff);
        }

)" + R"(
        vec4 sampleMaterialTriplanar(int matIdx, vec3 norm, vec2 offset) {
            float uvScale = max(materialUVScale[matIdx], 1e-4);
            vec2 baseUV = TexCoord * (chunkSize / uvScale);
            vec4 colY = sampleMaterialTexture(matIdx, baseUV + offset);
            float steepT = 1.0 - smoothstep(0.58, 0.90, abs(norm.y));
            if (steepT > 0.001) {
                float worldFreq = (50.0 / 31.0) * (chunkSize / uvScale);
                vec2 uvX = FragPos.zy * worldFreq + offset;
                vec2 uvZ = FragPos.xy * worldFreq + offset;
                vec2 wXZ = abs(norm.xz);
                wXZ = wXZ * wXZ;
                float wSum = wXZ.x + wXZ.y;
                vec2 sideW = (wSum > 1e-5) ? (wXZ / wSum) : vec2(0.5, 0.5);
                vec4 colSide = sampleMaterialTexture(matIdx, uvX) * sideW.x
                             + sampleMaterialTexture(matIdx, uvZ) * sideW.y;
                colY = mix(colY, colSide, steepT);
            }
            if (colY.r + colY.g + colY.b < 0.01) {
                colY = vec4(materialColors[matIdx], 1.0);
            }
            return colY;
        }

        vec4 getMaterialColor(vec3 norm) {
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

            float noiseScale = 0.25;
            float offsetStrength = 0.5;

            vec2 worldPos = FragPos.xz;
            float offsetX = smoothNoise(worldPos * noiseScale) * 2.0 - 1.0;
            float offsetY = smoothNoise(worldPos * noiseScale + vec2(1.0, 2.0)) * 2.0 - 1.0;
            vec2 offset = vec2(offsetX, offsetY) * offsetStrength;

            if (blend <= 0.001 || matIdx1 == matIdx2) {
                return sampleMaterialTriplanar(matIdx1, norm, offset);
            }
            if (blend >= 0.999) {
                return sampleMaterialTriplanar(matIdx2, norm, offset);
            }

            vec4 col1 = sampleMaterialTriplanar(matIdx1, norm, offset);
            vec4 col2 = sampleMaterialTriplanar(matIdx2, norm, offset);
            return mix(col1, col2, blend);
        }
)" + R"(
        void main() {
            float normLen = length(Normal);
            vec3 norm = (normLen > 1e-5) ? (Normal / normLen) : vec3(0.0, 1.0, 0.0);
            vec4 materialColor = getMaterialColor(norm);
            if (materialColor.a < 0.1) discard;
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

            vec3 sunDir = shadowLightDir;
            if (numDirLights > 0) {
                vec3 rawDir = texelFetch(lightDataTex, 1).xyz;
                float rawLen = length(rawDir);
                if (rawLen > 1e-5) sunDir = -rawDir / rawLen;
            }
            float NdotL = dot(norm, sunDir);
            float slopeFactor = smoothstep(-slopeShadowSmooth, slopeShadowSmooth, NdotL);
            float slopeShadow = mix(1.0 - slopeShadowStrength, 1.0, slopeFactor);
            float mainShadow = mix(1.0, shadowFactor, shadowStrength) * slopeShadow;

            float skyVis = (isTerrain == 1) ? clamp(vSkyVisibility, 0.0, 1.0) : 1.0;

            vec3 lighting = vec3(0.0);
            float sunDiff = 0.0;
            for (int i = 0; i < numDirLights; ++i) {
                float diffFactor = 0.0;
                vec3 contrib = calcDirectionalLight(i, norm, viewDir, diffFactor) * skyVis;
                if (i == 0) {
                    sunDiff = diffFactor * skyVis;
                    lighting += contrib * mainShadow;
                }
                else {
                    lighting += contrib;
                }
            }

            if (numTotalLights > numDirLights && lightGridSize > 0) {
                ivec2 cell = ivec2(floor((FragPos.xz - lightGridOrigin) * lightGridInvCellSize));
                if (cell.x >= 0 && cell.x < lightGridSize && cell.y >= 0 && cell.y < lightGridSize) {
                    int cellIdx = cell.y * lightGridSize + cell.x;
                    ivec2 cellInfo = texelFetch(lightGridTex, cellIdx).rg;
                    int offset = cellInfo.x;
                    int count = cellInfo.y;
                    for (int i = 0; i < count; ++i) {
                        int lightIdx = texelFetch(lightIndexTex, offset + i).r;
                        lighting += calcLocalLight(lightIdx, norm, FragPos, viewDir);
                    }
                }
            }

            float ambientSky = mix(0.12, 1.0, skyVis);
            vec3 ambient = ambientStrength * ambientLightColor * ambientSky;
            vec3 directLight = (ambient + lighting) * materialColor.rgb;

            float reflectionStrength = reflectivity * sqrt(max(sunDiff, 0.0)) * skyVis;
            vec3 incident = -viewDir;
            vec3 reflection = reflect(incident, norm);
            vec3 skyReflection = texture(skybox, reflection).rgb;
            vec3 finalColor = mix(directLight, skyReflection, reflectionStrength);

            vec3 fogColor = texture(skybox, incident).rgb * skyColor * mix(0.08, 1.0, skyVis);
            float fogRange = max(fogEnd - fogStart, 1e-4);
            float fogFactor = clamp((dist - fogStart) / fogRange, 0.0, 1.0);
            finalColor = mix(finalColor, fogColor, fogFactor);

            float safeGamma = max(gamma, 0.2);
            finalColor = max(finalColor, vec3(0.0));
            if (abs(safeGamma - 1.0) > 1e-4) {
                finalColor = pow(max(finalColor, vec3(1e-6)), vec3(1.0 / safeGamma));
            }

            FragColor = vec4(finalColor, materialColor.a);
        }
    )";
}

std::string buildCascadeDebugVertexShader() {
    return R"(#version 330 core
        layout (location = 0) in vec2 aPos;
        out vec2 TexCoords;
        void main() {
            TexCoords = aPos * 0.5 + 0.5;
            gl_Position = vec4(aPos, 0.0, 1.0);
        }
    )";
}

std::string buildCascadeDebugFragmentShader() {
    return R"(#version 330 core
        uniform sampler2D shadowMap;
        in vec2 TexCoords;
        out vec4 FragColor;
        void main() {
            float depth = texture(shadowMap, TexCoords).r;
            FragColor = vec4(vec3(depth), 1.0);
        }
    )";
}

std::string buildMaskVertexShader() {
    return R"(#version 330 core
        layout (location = 0) in vec2 aPos;
        uniform mat4 model;
        void main() {
            gl_Position = model * vec4(aPos, 0.0, 1.0);
        }
    )";
}

std::string buildMaskFragmentShader() {
    return R"(#version 330 core
        out vec4 FragColor;
        uniform vec3 lightColor;
        void main() {
            FragColor = vec4(lightColor, 1.0);
        }
    )";
}

} // namespace RendererShaders
