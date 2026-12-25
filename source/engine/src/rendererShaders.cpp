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

    std::string sampleMaterialHelper = "        vec4 sampleMaterialTexture(int idx, vec2 uv, vec2 dx, vec2 dy) {\n";
    for (int i = 0; i < 16; ++i) {
        std::string idxStr = std::to_string(i);
        if (i == 0) {
            sampleMaterialHelper += "            if (idx == 0) return textureGrad(materialTextures[0], uv, dx, dy);\n";
        }
        else if (i < 15) {
            sampleMaterialHelper += "            else if (idx == " + idxStr + ") return textureGrad(materialTextures[" + idxStr + "], uv, dx, dy);\n";
        }
        else {
            sampleMaterialHelper += "            return textureGrad(materialTextures[15], uv, dx, dy);\n";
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

        uniform sampler2D localShadowAtlas;
        uniform int pointShadowCount;
        uniform int pointShadowLightIdx[2];
        uniform vec4 pointShadowPosRange[2];
        uniform int spotShadowCount;
        uniform int spotShadowLightIdx[4];
        uniform mat4 spotShadowMatrices[4];
        uniform vec4 spotShadowPosRange[4];
        uniform int giQuality;

        float noise2D(vec2 p) {
            vec3 p3 = fract(vec3(p.xyx) * 0.1031);
            p3 += dot(p3, p3.yzx + 33.33);
            return fract((p3.x + p3.y) * p3.z);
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
            float denom = max(atten.x + atten.y * dist + atten.z * distSq, 0.08);
            float attenuation = min(edgeFade / denom, 6.0);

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
        float sampleAtlasPCF(int tile, vec2 localUV, float currentDepth, float biasNorm) {
            float tx = float(tile - (tile / 4) * 4);
            float ty = float(tile / 4);
            float invAtlas = 1.0 / 1024.0;
            vec2 tileOrigin = vec2(tx, ty) * 0.25;
            vec2 innerMin = tileOrigin + vec2(1.5 * invAtlas);
            vec2 innerMax = tileOrigin + vec2(0.25 - 1.5 * invAtlas);
            vec2 clampedLocal = clamp(localUV, vec2(0.008), vec2(0.992));
            vec2 baseUV = tileOrigin + clampedLocal * 0.25;
            float cmp = clamp(currentDepth - biasNorm, 0.0, 1.0);

            // Manual bilinear depth compare eliminates GL_NEAREST stair-step blocks around local lights.
            vec2 texelPos = baseUV * 1024.0 - vec2(0.5);
            vec2 f = fract(texelPos);
            vec2 baseCenter = (floor(texelPos) + vec2(0.5)) * invAtlas;
            float d00 = texture(localShadowAtlas, clamp(baseCenter, innerMin, innerMax)).r;
            float d10 = texture(localShadowAtlas, clamp(baseCenter + vec2(invAtlas, 0.0), innerMin, innerMax)).r;
            float d01 = texture(localShadowAtlas, clamp(baseCenter + vec2(0.0, invAtlas), innerMin, innerMax)).r;
            float d11 = texture(localShadowAtlas, clamp(baseCenter + vec2(invAtlas, invAtlas), innerMin, innerMax)).r;
            float s00 = (cmp <= d00) ? 1.0 : 0.0;
            float s10 = (cmp <= d10) ? 1.0 : 0.0;
            float s01 = (cmp <= d01) ? 1.0 : 0.0;
            float s11 = (cmp <= d11) ? 1.0 : 0.0;
            float bil = mix(mix(s00, s10, f.x), mix(s01, s11, f.x), f.y);

            // Blend with a wider 4-tap ring for softer penumbra without leaking across tile edges.
            float r = 1.65 * invAtlas;
            float ring = 0.0;
            ring += (cmp <= texture(localShadowAtlas, clamp(baseUV + vec2(-r, -r), innerMin, innerMax)).r) ? 1.0 : 0.0;
            ring += (cmp <= texture(localShadowAtlas, clamp(baseUV + vec2( r, -r), innerMin, innerMax)).r) ? 1.0 : 0.0;
            ring += (cmp <= texture(localShadowAtlas, clamp(baseUV + vec2(-r,  r), innerMin, innerMax)).r) ? 1.0 : 0.0;
            ring += (cmp <= texture(localShadowAtlas, clamp(baseUV + vec2( r,  r), innerMin, innerMax)).r) ? 1.0 : 0.0;
            return mix(bil, ring * 0.25, 0.45);
        }

        float samplePointShadow(int slot, vec3 worldPos, vec3 geomNorm) {
            vec4 pr = (slot == 0) ? pointShadowPosRange[0] : pointShadowPosRange[1];
            float range = max(pr.w, 0.1);
            vec3 rawV = worldPos - pr.xyz;
            float rawDist = length(rawV);
            if (rawDist <= 0.12 || rawDist >= range) return 1.0;

            vec3 lightDir = -rawV / rawDist;
            float nDotL = max(dot(geomNorm, lightDir), 0.0);
            float sinTheta = sqrt(max(1.0 - nDotL * nDotL, 0.0));
            float texelWorld = (2.0 * rawDist) / 256.0;
            float normalOff = clamp(texelWorld * (1.05 + 2.0 * sinTheta), 0.05, 0.45);
            vec3 biasedPos = worldPos + geomNorm * normalOff;

            vec3 v = biasedPos - pr.xyz;
            float dist = length(v);
            if (dist <= 0.12 || dist >= range) return 1.0;

            vec3 av = abs(v);
            int face = 0;
            float ma = 1.0;
            vec2 sc = vec2(0.0);
            if (av.x >= av.y && av.x >= av.z) {
                ma = av.x;
                if (v.x >= 0.0) { face = 0; sc = vec2(-v.z, -v.y); }
                else            { face = 1; sc = vec2( v.z, -v.y); }
            }
            else if (av.y >= av.x && av.y >= av.z) {
                ma = av.y;
                if (v.y >= 0.0) { face = 2; sc = vec2( v.x,  v.z); }
                else            { face = 3; sc = vec2( v.x, -v.z); }
            }
            else {
                ma = av.z;
                if (v.z >= 0.0) { face = 4; sc = vec2( v.x, -v.y); }
                else            { face = 5; sc = vec2(-v.x, -v.y); }
            }
            vec2 localUV = 0.5 * (sc / max(ma, 1e-5) + 1.0);
            float currentDepth = dist / range;
            float biasNorm = max(0.0025, (0.04 + 0.12 * sinTheta + texelWorld * 0.65) / range);
            return sampleAtlasPCF(slot * 6 + face, localUV, currentDepth, biasNorm);
        }

        float sampleSpotShadow(int slot, vec3 worldPos, vec3 geomNorm) {
            vec4 pr = spotShadowPosRange[0];
            mat4 mat = spotShadowMatrices[0];
            if (slot == 1)      { pr = spotShadowPosRange[1]; mat = spotShadowMatrices[1]; }
            else if (slot == 2) { pr = spotShadowPosRange[2]; mat = spotShadowMatrices[2]; }
            else if (slot == 3) { pr = spotShadowPosRange[3]; mat = spotShadowMatrices[3]; }

            float range = max(pr.w, 0.1);
            vec3 rawV = worldPos - pr.xyz;
            float rawDist = length(rawV);
            if (rawDist <= 0.12 || rawDist >= range) return 1.0;

            vec3 lightDir = -rawV / rawDist;
            float nDotL = max(dot(geomNorm, lightDir), 0.0);
            float sinTheta = sqrt(max(1.0 - nDotL * nDotL, 0.0));
            float texelWorld = (2.0 * rawDist) / 256.0;
            float normalOff = clamp(texelWorld * (0.95 + 1.85 * sinTheta), 0.04, 0.40);
            vec3 biasedPos = worldPos + geomNorm * normalOff;

            vec4 clip = mat * vec4(biasedPos, 1.0);
            if (clip.w <= 1e-4) return 1.0;
            vec2 localUV = (clip.xy / clip.w) * 0.5 + 0.5;
            if (localUV.x <= 0.0 || localUV.x >= 1.0 || localUV.y <= 0.0 || localUV.y >= 1.0) return 1.0;

            float dist = length(biasedPos - pr.xyz);
            if (dist <= 0.12 || dist >= range) return 1.0;
            float currentDepth = dist / range;
            float biasNorm = max(0.0025, (0.035 + 0.11 * sinTheta + texelWorld * 0.55) / range);
            return sampleAtlasPCF(12 + slot, localUV, currentDepth, biasNorm);
        }

        float getLocalLightShadow(int lightIdx, vec3 worldPos, vec3 geomNorm) {
            if (pointShadowCount > 0 && pointShadowLightIdx[0] == lightIdx) {
                return samplePointShadow(0, worldPos, geomNorm);
            }
            if (pointShadowCount > 1 && pointShadowLightIdx[1] == lightIdx) {
                return samplePointShadow(1, worldPos, geomNorm);
            }
            for (int s = 0; s < 4; ++s) {
                if (s >= spotShadowCount) break;
                if (spotShadowLightIdx[s] == lightIdx) {
                    return sampleSpotShadow(s, worldPos, geomNorm);
                }
            }
            return 1.0;
        }

)" + R"(
        vec2 hash22(vec2 p) {
            vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
            p3 += dot(p3, p3.yzx + 33.33);
            return fract((p3.xx + p3.yz) * p3.zy);
        }

        // Stochastic triangle-lattice tiling: every cell gets a unique hashed rotation,
        // offset, and slight scale jitter so textures never form a repeating grid.
        vec4 sampleMaterialStochastic(int matIdx, vec2 worldCoord, vec2 dCoordX, vec2 dCoordY, float tileSize) {
            float invTile = 1.0 / max(tileSize, 0.5);
            vec2 p = worldCoord * invTile;
            vec2 baseDx = dCoordX * invTile;
            vec2 baseDy = dCoordY * invTile;

            // Skew world UV into a triangular/hex simplex lattice.
            vec2 skewUV = vec2(p.x - p.y * 0.57735027, p.y * 1.15470054);
            vec2 baseCell = floor(skewUV);
            vec2 f = fract(skewUV);
            float tri = step(f.x + f.y, 1.0);

            vec2 v1 = baseCell + vec2(1.0 - tri, 1.0 - tri);
            vec2 v2 = baseCell + vec2(tri, 1.0 - tri);
            vec2 v3 = baseCell + vec2(1.0 - tri, tri);

            vec3 b;
            b.x = (tri > 0.5) ? (1.0 - f.x - f.y) : (f.x + f.y - 1.0);
            b.y = (tri > 0.5) ? f.x : (1.0 - f.x);
            b.z = (tri > 0.5) ? f.y : (1.0 - f.y);
            // Smoothly trim tiny triangle-corner weights so most pixels only need 2 texture taps with zero seams.
            b = max(b - vec3(0.12), vec3(0.0));
            b /= max(b.x + b.y + b.z, 1e-5);

            vec4 c1 = vec4(0.0);
            vec4 c2 = vec4(0.0);
            vec4 c3 = vec4(0.0);
            float l1 = 0.0, l2 = 0.0, l3 = 0.0;

            if (b.x > 0.001) {
                vec2 h = hash22(v1);
                float a = h.x * 6.2831853;
                float ca = cos(a), sa = sin(a);
                float s = 0.90 + h.y * 0.24;
                mat2 r = mat2(ca, -sa, sa, ca);
                c1 = sampleMaterialTexture(matIdx, r * (p * s) + h, r * (baseDx * s), r * (baseDy * s));
                l1 = dot(c1.rgb, vec3(0.299, 0.587, 0.114));
            }
            if (b.y > 0.001) {
                vec2 h = hash22(v2);
                float a = h.x * 6.2831853;
                float ca = cos(a), sa = sin(a);
                float s = 0.90 + h.y * 0.24;
                mat2 r = mat2(ca, -sa, sa, ca);
                c2 = sampleMaterialTexture(matIdx, r * (p * s) + h, r * (baseDx * s), r * (baseDy * s));
                l2 = dot(c2.rgb, vec3(0.299, 0.587, 0.114));
            }
            if (b.z > 0.001) {
                vec2 h = hash22(v3);
                float a = h.x * 6.2831853;
                float ca = cos(a), sa = sin(a);
                float s = 0.90 + h.y * 0.24;
                mat2 r = mat2(ca, -sa, sa, ca);
                c3 = sampleMaterialTexture(matIdx, r * (p * s) + h, r * (baseDx * s), r * (baseDy * s));
                l3 = dot(c3.rgb, vec3(0.299, 0.587, 0.114));
            }

            // Contrast-preserving squared weights keep brushstrokes crisp while staying cheap.
            vec3 w = b * (vec3(0.65) + vec3(l1, l2, l3) * 0.7);
            w = w * w;
            w /= max(w.x + w.y + w.z, 1e-5);

            return c1 * w.x + c2 * w.y + c3 * w.z;
        }
)" + R"(
        vec4 sampleMaterialTriplanar(int matIdx, vec3 norm, float camDist, vec3 dPosX, vec3 dPosY) {
            float uvScale = max(materialUVScale[matIdx], 1.0);
            // Smaller world-space tile size: more repeats / finer detail up close when crouching.
            float tileSize = max(uvScale * 0.28, 1.5);

            float steepT = 1.0 - smoothstep(0.58, 0.90, abs(norm.y));
            vec4 colY = vec4(0.0);
            if (steepT < 0.98) {
                colY = sampleMaterialStochastic(matIdx, FragPos.xz, dPosX.xz, dPosY.xz, tileSize);
            }
            if (steepT > 0.02) {
                vec2 wXZ = abs(norm.xz);
                wXZ = wXZ * wXZ;
                float wSum = wXZ.x + wXZ.y;
                vec2 sideW = (wSum > 1e-5) ? (wXZ / wSum) : vec2(0.5, 0.5);
                vec4 colSide = vec4(0.0);
                if (sideW.x > 0.03) {
                    colSide += sampleMaterialStochastic(matIdx, FragPos.zy, dPosX.zy, dPosY.zy, tileSize) * sideW.x;
                }
                if (sideW.y > 0.03) {
                    colSide += sampleMaterialStochastic(matIdx, FragPos.xy, dPosX.xy, dPosY.xy, tileSize) * sideW.y;
                }
                colY = (steepT < 0.98) ? mix(colY, colSide, steepT) : colSide;
            }
            if (colY.r + colY.g + colY.b < 0.01) {
                colY = vec4(materialColors[matIdx], 1.0);
            }
            // Gently broaden scale on distant hills so horizon stays calm and varied.
            float farT = smoothstep(55.0, 160.0, camDist);
            if (farT > 0.02 && abs(norm.y) > 0.45) {
                vec4 colFar = sampleMaterialStochastic(matIdx, FragPos.xz * 0.42 + vec2(17.3, 9.1), dPosX.xz * 0.42, dPosY.xz * 0.42, tileSize);
                colY.rgb = mix(colY.rgb, colFar.rgb, farT * 0.40);
            }
            return colY;
        }

        vec4 getMaterialColor(vec3 norm) {
            vec3 dPosX = dFdx(FragPos);
            vec3 dPosY = dFdy(FragPos);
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

            vec2 worldPos = FragPos.xz;
            float camDist = length(viewPos - FragPos);

            // Break up straight biome/material border lines organically inside the transition band.
            if (blend > 0.001 && blend < 0.999 && matIdx1 != matIdx2) {
                float edgeN = smoothNoise(worldPos * 0.28 + vec2(4.2, 11.7));
                float edgeEnv = 1.0 - abs(blend * 2.0 - 1.0);
                blend = clamp(blend + (edgeN - 0.5) * 0.55 * edgeEnv, 0.0, 1.0);
            }

            vec4 outCol;
            if (blend <= 0.001 || matIdx1 == matIdx2) {
                outCol = sampleMaterialTriplanar(matIdx1, norm, camDist, dPosX, dPosY);
            }
            else if (blend >= 0.999) {
                outCol = sampleMaterialTriplanar(matIdx2, norm, camDist, dPosX, dPosY);
            }
            else {
                vec4 col1 = sampleMaterialTriplanar(matIdx1, norm, camDist, dPosX, dPosY);
                vec4 col2 = sampleMaterialTriplanar(matIdx2, norm, camDist, dPosX, dPosY);
                outCol = mix(col1, col2, blend);
            }

            // Lightweight 2-octave procedural world-space color and value variation (never repeats).
            float macroA = smoothNoise(worldPos * 0.014 + vec2(3.7, 9.2));
            float macroB = smoothNoise(worldPos * 0.048 + vec2(19.4, 7.1));
            float macroVal = mix(0.84, 1.14, macroA * 0.62 + macroB * 0.38);
            vec3 macroTint = mix(vec3(0.94, 1.00, 1.04), vec3(1.05, 1.01, 0.92), macroA);
            outCol.rgb *= macroVal * macroTint;

            return outCol;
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
                        vec3 lCol = calcLocalLight(lightIdx, norm, FragPos, viewDir);
                        if (dot(lCol, lCol) > 1e-7) {
                            lCol *= getLocalLightShadow(lightIdx, FragPos, norm);
                        }
                        lighting += lCol;
                    }
                }
            }

            float ambientSky = mix(0.12, 1.0, skyVis);
            vec3 ambient = ambientStrength * ambientLightColor * ambientSky;
            if (giQuality > 0) {
                float giAmt = (giQuality == 1) ? 0.12 : ((giQuality == 2) ? 0.20 : 0.28);
                float hemi = clamp(norm.y * 0.5 + 0.5, 0.0, 1.0);
                vec3 groundTint = mix(vec3(0.45, 0.40, 0.34), ambientLightColor, 0.45);
                vec3 skyTint = mix(ambientLightColor, skyColor, 0.35);
                vec3 bounceColor = mix(groundTint, skyTint, hemi);
                ambient += bounceColor * (ambientStrength * giAmt * mix(0.35, 1.0, skyVis));
            }
            vec3 directLight = (ambient + lighting) * materialColor.rgb;

            float reflectionStrength = reflectivity * sqrt(max(sunDiff, 0.0)) * skyVis;
            vec3 incident = -viewDir;
            vec3 finalColor = directLight;
            if (reflectionStrength > 0.001) {
                vec3 reflection = reflect(incident, norm);
                vec3 skyReflection = texture(skybox, reflection).rgb;
                finalColor = mix(directLight, skyReflection, reflectionStrength);
            }

            float fogRange = max(fogEnd - fogStart, 1e-4);
            float fogFactor = clamp((dist - fogStart) / fogRange, 0.0, 1.0);
            if (fogFactor > 0.002) {
                float fogSkyVis = max(skyVis, smoothstep(10.0, 44.0, dist));
                vec3 fogColor = texture(skybox, incident).rgb * skyColor * mix(0.16, 1.0, fogSkyVis);
                finalColor = mix(finalColor, fogColor, fogFactor);
            }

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

std::string buildLocalDepthVertexShader() {
    return R"(#version 330 core
        layout (location = 0) in vec3 aPos;
        uniform mat4 lightSpaceMatrix;
        uniform mat4 model;
        out vec3 vWorldPos;
        void main() {
            vec4 worldPos = model * vec4(aPos, 1.0);
            vWorldPos = worldPos.xyz;
            gl_Position = lightSpaceMatrix * worldPos;
        }
    )";
}

std::string buildLocalDepthFragmentShader() {
    return R"(#version 330 core
        in vec3 vWorldPos;
        uniform vec3 uLightPos;
        uniform float uLightRange;
        void main() {
            float d = length(vWorldPos - uLightPos) / max(uLightRange, 0.1);
            gl_FragDepth = clamp(d, 0.0, 1.0);
        }
    )";
}

std::string buildAoGiFragmentShader() {
    return std::string(R"(#version 330 core
        in vec2 vUV;
        out vec4 FragColor;

        uniform sampler2D sceneColor;
        uniform sampler2D sceneDepth;
        uniform float nearPlane;
        uniform float farPlane;
        uniform float tanHalfFov;
        uniform float aspect;
        uniform vec2 texelSize;
        uniform float fogStart;
        uniform float fogEnd;
        uniform int giQuality;

        float interleavedGradientNoise(vec2 p) {
            return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
        }

        vec3 reconstructViewPos(vec2 uv, float depth) {
            float zNdc = depth * 2.0 - 1.0;
            float viewZ = (2.0 * nearPlane * farPlane) /
                (zNdc * (farPlane - nearPlane) - (farPlane + nearPlane));
            vec2 ndc = uv * 2.0 - 1.0;
            float dist = -viewZ;
            return vec3(ndc.x * tanHalfFov * aspect * dist, ndc.y * tanHalfFov * dist, viewZ);
        }

        void main() {
            float rawDepth = texture(sceneDepth, vUV).r;
            if (rawDepth >= 0.999999) {
                FragColor = vec4(0.0, 0.0, 0.0, 1.0);
                return;
            }

            vec3 P = reconstructViewPos(vUV, rawDepth);
            float viewDist = -P.z;
            float fogFade = 1.0 - smoothstep(max(fogStart * 0.50, 14.0), max(fogEnd * 0.80, 28.0), viewDist);
            if (fogFade <= 0.005) {
                FragColor = vec4(0.0, 0.0, 0.0, 1.0);
                return;
            }

            // Reconstruct normal from adjacent depth texels (safe at half-res).
            float dR = texture(sceneDepth, vUV + vec2(texelSize.x, 0.0)).r;
            float dU = texture(sceneDepth, vUV + vec2(0.0, texelSize.y)).r;
            vec3 Px = reconstructViewPos(vUV + vec2(texelSize.x, 0.0), dR);
            vec3 Py = reconstructViewPos(vUV + vec2(0.0, texelSize.y), dU);
            vec3 N = cross(Px - P, Py - P);
            float nLen = length(N);
            if (nLen <= 1e-6) {
                FragColor = vec4(0.0, 0.0, 0.0, 1.0);
                return;
            }
            N /= nLen;
            if (dot(N, -P) < 0.0) N = -N;

            float rot = interleavedGradientNoise(gl_FragCoord.xy) * 6.2831853;
            float cRot = cos(rot), sRot = sin(rot);
            mat2 R = mat2(cRot, -sRot, sRot, cRot);

            float aoWorldRadius = 1.15;
            float projScale = 0.5 / max(tanHalfFov * max(viewDist, 0.35), 0.1);
            vec2 aoRadiusUV = clamp(vec2(aoWorldRadius * projScale / max(aspect, 0.2), aoWorldRadius * projScale),
                                    texelSize * 2.0, vec2(0.045));

            const vec2 aoOffsets[6] = vec2[6](
                vec2( 0.28,  0.00), vec2(-0.20,  0.35),
                vec2(-0.48, -0.16), vec2( 0.18, -0.56),
                vec2( 0.68,  0.28), vec2(-0.42,  0.72)
            );

            float occ = 0.0;
            for (int i = 0; i < 6; ++i) {
                vec2 suv = vUV + (R * aoOffsets[i]) * aoRadiusUV;
                if (suv.x <= 0.001 || suv.x >= 0.999 || suv.y <= 0.001 || suv.y >= 0.999) continue;
                float sd = texture(sceneDepth, suv).r;
                if (sd >= 0.999999) continue;
                vec3 S = reconstructViewPos(suv, sd);
                vec3 diff = S - P;
                float dLen = length(diff);
                if (dLen <= 0.03 || dLen > aoWorldRadius * 2.2) continue;
                float nDot = dot(N, diff / dLen);
                float rangeW = 1.0 - smoothstep(aoWorldRadius * 0.55, aoWorldRadius * 2.2, dLen);
                occ += max(nDot - 0.12, 0.0) * rangeW;
            }
            float ao = clamp(1.0 - (occ / 6.0) * 1.15 * fogFade, 0.64, 1.0);

            vec3 giOut = vec3(0.0);
            if (giQuality > 0 && viewDist > 0.7) {
                int giTaps = (giQuality == 1) ? 4 : ((giQuality == 2) ? 6 : 10);
                float giStrength = (giQuality == 1) ? 0.16 : ((giQuality == 2) ? 0.26 : 0.36);
                float giWorldRadius = 3.0;
                vec2 giRadiusUV = clamp(vec2(giWorldRadius * projScale / max(aspect, 0.2), giWorldRadius * projScale),
                                        texelSize * 4.0, vec2(0.085));

                vec3 giAccum = vec3(0.0);
                float giWeightSum = 0.0;
                float angleStep = 2.3999632;
                for (int i = 0; i < 10; ++i) {
                    if (i >= giTaps) break;
                    float frac = (float(i) + 0.5) / float(giTaps);
                    float ang = rot + float(i) * angleStep;
                    vec2 dir = vec2(cos(ang), sin(ang));
                    vec2 suv = vUV + dir * (giRadiusUV * sqrt(frac));
                    if (suv.x <= 0.002 || suv.x >= 0.998 || suv.y <= 0.002 || suv.y >= 0.998) continue;
                    float sd = texture(sceneDepth, suv).r;
                    if (sd >= 0.999999) continue;
                    vec3 S = reconstructViewPos(suv, sd);
                    vec3 diff = S - P;
                    float dLen = length(diff);
                    if (dLen <= 0.08 || dLen > giWorldRadius * 2.5) continue;
                    float rangeW = 1.0 - smoothstep(giWorldRadius * 0.4, giWorldRadius * 2.5, dLen);
                    float facing = max(dot(N, diff / dLen) * 0.7 + 0.3, 0.0);
                    vec3 sCol = min(texture(sceneColor, suv).rgb, vec3(1.5));
                    float w = rangeW * facing;
                    giAccum += sCol * w;
                    giWeightSum += w;
                }
                if (giWeightSum > 0.01) {
                    vec3 indirect = giAccum / max(giWeightSum, 1.0);
                    vec3 baseCol = texture(sceneColor, vUV).rgb;
                    vec3 albedoHint = mix(vec3(0.5), clamp(baseCol, vec3(0.0), vec3(1.0)), 0.5);
                    giOut = indirect * (albedoHint + vec3(0.35)) * (giStrength * fogFade);
                }
            }

            FragColor = vec4(max(giOut, vec3(0.0)), ao);
        }
    )");
}

std::string buildCompositeVertexShader() {
    return R"(#version 330 core
        layout (location = 0) in vec2 aPos;
        out vec2 vUV;
        void main() {
            vUV = aPos * 0.5 + 0.5;
            gl_Position = vec4(aPos, 0.0, 1.0);
        }
    )";
}

std::string buildCompositeFragmentShader() {
    return R"(#version 330 core
        in vec2 vUV;
        out vec4 FragColor;

        uniform sampler2D sceneColor;
        uniform sampler2D aoGiTex;
        uniform vec2 texelSize;
        uniform int aaLevel;

        float luma(vec3 c) {
            float l = max(dot(c, vec3(0.299, 0.587, 0.114)), 0.0);
            return l / (1.0 + l);
        }

        vec3 applyEdgeAA(vec2 uv, vec3 baseCol) {
            int lvl = clamp(aaLevel, 1, 3);
            vec3 cNW = texture(sceneColor, uv + texelSize * vec2(-1.0, -1.0)).rgb;
            vec3 cNE = texture(sceneColor, uv + texelSize * vec2( 1.0, -1.0)).rgb;
            vec3 cSW = texture(sceneColor, uv + texelSize * vec2(-1.0,  1.0)).rgb;
            vec3 cSE = texture(sceneColor, uv + texelSize * vec2( 1.0,  1.0)).rgb;

            float lM = luma(baseCol);
            float lNW = luma(cNW);
            float lNE = luma(cNE);
            float lSW = luma(cSW);
            float lSE = luma(cSE);

            float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
            float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
            float edgeThreshold = (lvl == 1) ? 0.12 : ((lvl == 2) ? 0.07 : 0.045);
            if ((lMax - lMin) < max(edgeThreshold, lMax * edgeThreshold)) {
                return baseCol;
            }

            vec2 dir = vec2(
                -((lNW + lNE) - (lSW + lSE)),
                ((lNW + lSW) - (lNE + lSE))
            );
            float dirReduce = max((lNW + lNE + lSW + lSE) * 0.03125, 1.0 / 128.0);
            float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
            float spanMax = (lvl == 1) ? 3.0 : ((lvl == 2) ? 5.0 : 8.0);
            dir = clamp(dir * rcpDirMin, vec2(-spanMax), vec2(spanMax)) * texelSize;

            vec3 rgbA = 0.5 * (
                texture(sceneColor, uv + dir * (1.0 / 3.0 - 0.5)).rgb +
                texture(sceneColor, uv + dir * (2.0 / 3.0 - 0.5)).rgb
            );
            if (lvl == 1) {
                return mix(baseCol, rgbA, 0.55);
            }
            vec3 rgbB = rgbA * 0.5 + 0.25 * (
                texture(sceneColor, uv + dir * -0.5).rgb +
                texture(sceneColor, uv + dir *  0.5).rgb
            );
            float lB = luma(rgbB);
            vec3 aaCol = (lB < lMin || lB > lMax) ? rgbA : rgbB;
            float blendAmt = (lvl == 2) ? 0.78 : 1.00;
            return mix(baseCol, aaCol, blendAmt);
        }

        void main() {
            vec4 baseSample = texture(sceneColor, vUV);
            vec3 baseAA = applyEdgeAA(vUV, baseSample.rgb);
            vec4 aoGi = texture(aoGiTex, vUV);
            vec3 color = baseAA * aoGi.a + aoGi.rgb;
            FragColor = vec4(max(color, vec3(0.0)), baseSample.a);
        }
    )";
}

} // namespace RendererShaders
