#include "skybox.hpp"
#include "glad.h"
#include "SFML/Graphics.hpp"
#include "renderer.hpp"
#include "dimensionManager.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace {
uint32_t hash3D(int x, int y, int z, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u
        ^ static_cast<uint32_t>(y) * 668265263u
        ^ static_cast<uint32_t>(z) * 2147483647u
        ^ (seed * 1274126177u);
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

float hashToUnit(uint32_t h) {
    return static_cast<float>(h & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

int wrapCoord(int v, int period) {
    int r = v % period;
    return (r < 0) ? (r + period) : r;
}

float fadeQuintic(float t) {
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

float grad3D(uint32_t hash, float x, float y, float z) {
    static constexpr float kGrads[12][3] = {
        { 1, 1, 0}, {-1, 1, 0}, { 1,-1, 0}, {-1,-1, 0},
        { 1, 0, 1}, {-1, 0, 1}, { 1, 0,-1}, {-1, 0,-1},
        { 0, 1, 1}, { 0,-1, 1}, { 0, 1,-1}, { 0,-1,-1}
    };
    const float* g = kGrads[hash % 12u];
    return g[0] * x + g[1] * y + g[2] * z;
}

float tileablePerlin3D(float u, float v, float w, int period, uint32_t seed) {
    float x = u * static_cast<float>(period);
    float y = v * static_cast<float>(period);
    float z = w * static_cast<float>(period);

    int xi = static_cast<int>(std::floor(x));
    int yi = static_cast<int>(std::floor(y));
    int zi = static_cast<int>(std::floor(z));

    float xf = x - static_cast<float>(xi);
    float yf = y - static_cast<float>(yi);
    float zf = z - static_cast<float>(zi);

    float tx = fadeQuintic(xf);
    float ty = fadeQuintic(yf);
    float tz = fadeQuintic(zf);

    int x0 = wrapCoord(xi, period);
    int x1 = wrapCoord(xi + 1, period);
    int y0 = wrapCoord(yi, period);
    int y1 = wrapCoord(yi + 1, period);
    int z0 = wrapCoord(zi, period);
    int z1 = wrapCoord(zi + 1, period);

    float n000 = grad3D(hash3D(x0, y0, z0, seed), xf, yf, zf);
    float n100 = grad3D(hash3D(x1, y0, z0, seed), xf - 1.0f, yf, zf);
    float n010 = grad3D(hash3D(x0, y1, z0, seed), xf, yf - 1.0f, zf);
    float n110 = grad3D(hash3D(x1, y1, z0, seed), xf - 1.0f, yf - 1.0f, zf);
    float n001 = grad3D(hash3D(x0, y0, z1, seed), xf, yf, zf - 1.0f);
    float n101 = grad3D(hash3D(x1, y0, z1, seed), xf - 1.0f, yf, zf - 1.0f);
    float n011 = grad3D(hash3D(x0, y1, z1, seed), xf, yf - 1.0f, zf - 1.0f);
    float n111 = grad3D(hash3D(x1, y1, z1, seed), xf - 1.0f, yf - 1.0f, zf - 1.0f);

    float nx00 = n000 + (n100 - n000) * tx;
    float nx10 = n010 + (n110 - n010) * tx;
    float nx01 = n001 + (n101 - n001) * tx;
    float nx11 = n011 + (n111 - n011) * tx;
    float nxy0 = nx00 + (nx10 - nx00) * ty;
    float nxy1 = nx01 + (nx11 - nx01) * ty;
    return nxy0 + (nxy1 - nxy0) * tz;
}

struct WorleyGrid {
    int period = 1;
    std::vector<float> pts;

    WorleyGrid(int p, uint32_t seed) : period(p), pts(static_cast<size_t>(p * p * p) * 3u) {
        for (int z = 0; z < p; ++z) {
            for (int y = 0; y < p; ++y) {
                for (int x = 0; x < p; ++x) {
                    size_t idx = (static_cast<size_t>(z * p + y) * static_cast<size_t>(p) + static_cast<size_t>(x)) * 3u;
                    pts[idx + 0] = 0.08f + 0.84f * hashToUnit(hash3D(x, y, z, seed));
                    pts[idx + 1] = 0.08f + 0.84f * hashToUnit(hash3D(x, y, z, seed + 17u));
                    pts[idx + 2] = 0.08f + 0.84f * hashToUnit(hash3D(x, y, z, seed + 53u));
                }
            }
        }
    }

    float sampleInverted(float u, float v, float w) const {
        float x = u * static_cast<float>(period);
        float y = v * static_cast<float>(period);
        float z = w * static_cast<float>(period);
        int cx = static_cast<int>(std::floor(x));
        int cy = static_cast<int>(std::floor(y));
        int cz = static_cast<int>(std::floor(z));

        float minDistSq = 4.0f;
        for (int dz = -1; dz <= 1; ++dz) {
            int nz = wrapCoord(cz + dz, period);
            float baseZ = static_cast<float>(cz + dz);
            for (int dy = -1; dy <= 1; ++dy) {
                int ny = wrapCoord(cy + dy, period);
                float baseY = static_cast<float>(cy + dy);
                for (int dx = -1; dx <= 1; ++dx) {
                    int nx = wrapCoord(cx + dx, period);
                    float baseX = static_cast<float>(cx + dx);
                    size_t idx = (static_cast<size_t>(nz * period + ny) * static_cast<size_t>(period) + static_cast<size_t>(nx)) * 3u;
                    float px = baseX + pts[idx + 0] - x;
                    float py = baseY + pts[idx + 1] - y;
                    float pz = baseZ + pts[idx + 2] - z;
                    float dSq = px * px + py * py + pz * pz;
                    if (dSq < minDistSq) minDistSq = dSq;
                }
            }
        }
        return std::clamp(1.0f - std::sqrt(minDistSq), 0.0f, 1.0f);
    }
};
} // namespace

static float smoothstep(float edge0, float edge1, float x) {
    float t = (x - edge0) / (edge1 - edge0);
    t = std::max(0.0f, std::min(1.0f, t));
    return t * t * (3.0f - 2.0f * t);
}

Skybox::Skybox() : VAO(0), VBO(0), cubemapTexture(0), renderer(nullptr) {}

Skybox::~Skybox() {
    cleanup();
}

bool Skybox::load(const std::vector<std::string>& faces, std::vector<std::shared_ptr<CelestialBody>>& bodies) {
    if (faces.size() != 6) {
        std::cerr << "Skybox requires exactly 6 texture faces" << std::endl;
        return false;
    }

    glGenTextures(1, &cubemapTexture);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemapTexture);

    for (unsigned int i = 0; i < faces.size(); i++) {
        sf::Image image;
        if (!image.loadFromFile(faces[i])) {
            std::cerr << "Failed to load skybox texture: " << faces[i] << std::endl;
            return false;
        }

        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA,
            image.getSize().x, image.getSize().y, 0, GL_RGBA,
            GL_UNSIGNED_BYTE, image.getPixelsPtr());
    }

    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

    const char* skyboxVertexSrc = R"(#version 330 core
        layout (location = 0) in vec3 aPos;
        out vec3 WorldPos;
        uniform mat4 projection;
        uniform mat4 view;
        void main() {
            WorldPos = aPos;
            vec4 pos = projection * view * vec4(aPos, 1.0);
            gl_Position = pos.xyww;
        }
    )";

    const std::string skyboxFragmentSrc = std::string(R"(#version 330 core
        out vec4 FragColor;
        in vec3 WorldPos;
        uniform samplerCube skyboxTexture;
        #define MAX_CELESTIAL_BODIES 4

        uniform sampler2D celestialTextures[MAX_CELESTIAL_BODIES];
        uniform vec3 celestialDirections[MAX_CELESTIAL_BODIES];
        uniform float celestialSizes[MAX_CELESTIAL_BODIES];
        uniform float celestialSoftness[MAX_CELESTIAL_BODIES];
        uniform int numCelestialBodies;

        uniform vec3 sunColor;
        uniform vec3 skyColor;

        uniform bool cloudsEnabled;
        uniform int cloudQuality;
        uniform sampler3D noiseTexture;
        uniform float cloudWindX, cloudWindY, cloudWindZ;
        uniform float cloudTime;
        uniform float cloudScale;
        uniform float cloudBottom, cloudTop, cloudDensity, cloudCover;
        uniform vec3 cameraWorldPos;
        uniform float sunGlowIntensity;

        vec3 safeNormalize(vec3 v, vec3 fallback) {
            float len = length(v);
            return (len > 1e-5) ? (v / len) : fallback;
        }

        float safePow(float base, float exponent) {
            return (base > 0.0) ? pow(base, exponent) : 0.0;
        }

        float remap(float value, float inMin, float inMax, float outMin, float outMax) {
            float denom = max(inMax - inMin, 1e-4);
            float t = clamp((value - inMin) / denom, 0.0, 1.0);
            return mix(outMin, outMax, t);
        }

        float interleavedGradientNoise(vec2 pixel) {
            return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
        }

        float henyeyGreenstein(float cosTheta, float g) {
            float g2 = g * g;
            float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
            return (1.0 - g2) / (12.5663706 * pow(denom, 1.5));
        }

        vec4 sampleCelestial(int idx, vec2 uv) {
            if (idx == 0) return texture(celestialTextures[0], uv);
            if (idx == 1) return texture(celestialTextures[1], uv);
            if (idx == 2) return texture(celestialTextures[2], uv);
            return texture(celestialTextures[3], uv);
        }

        float sampleCloudDensity(vec3 pos, float heightFrac, bool useDetail, bool useHighDetail) {
            float layerProfile = smoothstep(0.0, 0.16, heightFrac) * (1.0 - smoothstep(0.62, 1.0, heightFrac));
            if (layerProfile <= 0.001) return 0.0;

            vec3 wind = vec3(cloudWindX, cloudWindY, cloudWindZ);
            vec3 windOffset = wind * (cloudTime * 1.15);
            vec3 shear = clamp(wind, vec3(-0.002), vec3(0.002)) * (heightFrac * 24.0);
            float baseScale = max(cloudScale, 1e-6) * 1.85;

            vec2 macroUV = pos.xz * (baseScale * 0.28) + windOffset.xz * 0.35;
            float macroWeather = texture(noiseTexture, vec3(macroUV.x, 0.23, macroUV.y)).r;

            vec3 shapeCoord = vec3(pos.x, (pos.y - cloudBottom) * 1.65, pos.z) * baseScale + windOffset + shear;
            vec4 shapeSample = texture(noiseTexture, shapeCoord);
            float baseFbm = shapeSample.g * 0.625 + shapeSample.b * 0.25 + shapeSample.a * 0.125;
            float baseCloud = remap(shapeSample.r, 0.14 + (1.0 - baseFbm) * 0.22, 0.82, 0.0, 1.0);

            float coverBias = clamp(cloudCover, 0.0, 1.0);
            float anvilShrink = mix(0.0, 0.18, smoothstep(0.45, 1.0, heightFrac));
            float coverage = clamp(mix(0.30, 0.92, coverBias) + (macroWeather - 0.5) * 0.52 - anvilShrink, 0.02, 0.98);
            float shaped = remap(baseCloud * layerProfile, 1.0 - coverage, 1.0, 0.0, 1.0);

            if (shaped <= 0.001) return 0.0;

            if (useDetail) {
                vec3 detailCoord = pos * (baseScale * 4.2) - windOffset * 1.8 + vec3(0.17, 0.31, 0.43);
                if (useHighDetail) {
                    vec3 curl = (shapeSample.gba * 2.0 - 1.0) * 0.18 * (1.0 - heightFrac * 0.5);
                    detailCoord += curl;
                }
                vec4 detailSample = texture(noiseTexture, detailCoord);
                float detailFbm = detailSample.g * 0.55 + detailSample.b * 0.30 + detailSample.a * 0.15;
                float detailMod = mix(detailFbm, 1.0 - detailFbm, clamp(heightFrac * 4.0, 0.0, 1.0));
                float erodeStrength = useHighDetail ? 0.36 : 0.26;
                shaped = remap(shaped, detailMod * erodeStrength, 1.0, 0.0, 1.0);
            }

            return max(shaped, 0.0) * max(cloudDensity, 0.0);
        }
)") + std::string(R"(
        void main() {
            vec3 viewDir = safeNormalize(WorldPos, vec3(0.0, 1.0, 0.0));
            vec3 result = texture(skyboxTexture, viewDir).rgb * skyColor;
            int bodyCount = clamp(numCelestialBodies, 0, MAX_CELESTIAL_BODIES);

            for (int i = 0; i < bodyCount; ++i) {
                vec3 bodyDir = safeNormalize(celestialDirections[i], vec3(0.0, 1.0, 0.0));
                float bodySize = celestialSizes[i];

                vec3 rawRight = cross(bodyDir, vec3(0.0, 1.0, 0.0));
                vec3 right = (length(rawRight) < 0.001) ? vec3(1.0, 0.0, 0.0) : normalize(rawRight);
                vec3 up = safeNormalize(cross(right, bodyDir), vec3(0.0, 0.0, 1.0));

                float cosAngle = dot(viewDir, bodyDir);
                float cosSize = cos(radians(bodySize));

                if (cosAngle > cosSize) {
                    float dx = dot(viewDir, right);
                    float dy = dot(viewDir, up);
                    float maxOffset = sin(radians(bodySize));

                    vec2 uv = vec2(0.5);
                    if (maxOffset > 0.0001) {
                        uv = vec2(0.5) + 0.5 * vec2(dx, dy) / maxOffset;
                    }
                    uv = clamp(uv, 0.0, 1.0);

                    vec4 tex = sampleCelestial(i, uv);
                    if (i == 0) tex.rgb *= sunColor;

                    float brightness = dot(tex.rgb, vec3(0.333));
                    float texAlpha = (brightness < 0.1) ? 0.0 : tex.a;

                    float dist = length(uv - 0.5) * 2.0;
                    float edgeSoftness = max(celestialSoftness[i], 0.001);
                    float alpha = texAlpha * (1.0 - smoothstep(1.0 - edgeSoftness, 1.0, dist));

                    result = mix(result, tex.rgb, alpha);
                }
            }

            vec3 sunDir = (bodyCount > 0) ? safeNormalize(celestialDirections[0], vec3(0.0, 1.0, 0.0)) : vec3(0.0, 1.0, 0.0);
            float sunGlowAngle = dot(viewDir, sunDir);

            float glowCos = cos(radians(25.0));
            if (sunGlowAngle > glowCos) {
                float t2 = (sunGlowAngle - glowCos) / max(1.0 - glowCos, 1e-4);
                t2 = safePow(t2, 2.0);
                result += sunColor * (t2 * 0.48 * sunGlowIntensity);
            }

            float wideGlowCos = cos(radians(40.0));
            if (sunGlowAngle > wideGlowCos) {
                float t3 = (sunGlowAngle - wideGlowCos) / max(1.0 - wideGlowCos, 1e-4);
                t3 = safePow(t3, 3.0);
                result += sunColor * (t3 * 0.18 * min(sunGlowIntensity, 0.6));
            }

            vec3 moonDir = (bodyCount > 1) ? safeNormalize(celestialDirections[1], -sunDir) : -sunDir;
            float moonGlowAngle = dot(viewDir, moonDir);
            float moonGlowCos = cos(radians(10.0));
            if (moonGlowAngle > moonGlowCos) {
                float t2 = (moonGlowAngle - moonGlowCos) / max(1.0 - moonGlowCos, 1e-4);
                t2 = safePow(t2, 2.0);
                result += vec3(0.9, 0.9, 1.0) * (t2 * 0.3);
            }
)") + std::string(R"(
            if (cloudsEnabled && cloudQuality > 0 && cloudTop > cloudBottom + 1.0) {
                float slabThickness = cloudTop - cloudBottom;
                float tBottom = -1.0;
                float tTop = -1.0;
                float tStart = 0.0;
                float tEnd = -1.0;
                float maxDist = (cloudQuality >= 3) ? 28000.0 : 22000.0;

                if (abs(viewDir.y) > 0.002) {
                    tBottom = (cloudBottom - cameraWorldPos.y) / viewDir.y;
                    tTop = (cloudTop - cameraWorldPos.y) / viewDir.y;
                    float tMin = min(tBottom, tTop);
                    float tMax = max(tBottom, tTop);
                    tStart = max(tMin, 0.0);
                    tEnd = min(tMax, maxDist);
                }
                else if (cameraWorldPos.y >= cloudBottom && cameraWorldPos.y <= cloudTop) {
                    tStart = 0.0;
                    tEnd = maxDist;
                }

                float sunHeight = sunDir.y;
                float dayFactor = smoothstep(-0.18, 0.25, sunHeight);
                float sunsetFactor = smoothstep(-0.12, 0.08, sunHeight) * (1.0 - smoothstep(0.12, 0.42, sunHeight));
                float nightFactor = 1.0 - smoothstep(-0.22, -0.02, sunHeight);
                bool useMoon = (sunHeight < -0.06);
                vec3 activeLightDir = useMoon ? moonDir : sunDir;

                vec3 dayLight = mix(vec3(0.95, 0.93, 0.90), sunColor, 0.45);
                vec3 sunsetLight = vec3(1.45, 0.68, 0.40) * max(sunColor, vec3(0.45, 0.30, 0.20));
                vec3 moonLight = vec3(0.32, 0.42, 0.68) * max(nightFactor, 0.15);
                vec3 directLightColor = mix(moonLight, mix(dayLight, sunsetLight, sunsetFactor), dayFactor);

                vec3 dayTopAmb = vec3(0.44, 0.54, 0.72);
                vec3 dayBotAmb = vec3(0.22, 0.27, 0.40);
                vec3 sunsetTopAmb = vec3(0.56, 0.38, 0.58);
                vec3 sunsetBotAmb = vec3(0.20, 0.15, 0.28);
                vec3 nightTopAmb = vec3(0.09, 0.12, 0.22);
                vec3 nightBotAmb = vec3(0.04, 0.05, 0.10);

                vec3 topAmbient = mix(nightTopAmb, mix(dayTopAmb, sunsetTopAmb, sunsetFactor), dayFactor);
                vec3 bottomAmbient = mix(nightBotAmb, mix(dayBotAmb, sunsetBotAmb, sunsetFactor), dayFactor);

                if (tEnd > tStart + 1.0) {
                    int maxSteps = 28;
                    int lightSteps = 4;
                    bool useDetail = true;
                    bool useHighDetail = false;
                    bool usePowder = false;

                    if (cloudQuality == 1) {
                        maxSteps = 16;
                        lightSteps = 2;
                        useDetail = false;
                    }
                    else if (cloudQuality == 2) {
                        maxSteps = 28;
                        lightSteps = 4;
                    }
                    else if (cloudQuality == 3) {
                        maxSteps = 48;
                        lightSteps = 6;
                        useHighDetail = true;
                        usePowder = true;
                    }
                    else if (cloudQuality >= 4) {
                        maxSteps = 68;
                        lightSteps = 8;
                        useHighDetail = true;
                        usePowder = true;
                    }

                    float marchLen = tEnd - tStart;
                    float stepSize = marchLen / float(maxSteps);
                    float jitter = interleavedGradientNoise(gl_FragCoord.xy + vec2(cloudTime * 13.7, cloudTime * 7.3));
                    float dist = tStart + jitter * stepSize;

                    float cosTheta = dot(viewDir, activeLightDir);
                    float phase = mix(henyeyGreenstein(cosTheta, 0.72), henyeyGreenstein(cosTheta, -0.22), 0.36);
                    float silverLining = 0.65 + phase * 4.2;

                    vec3 scatteredLight = vec3(0.0);
                    float transmittance = 1.0;
                    float weightedDist = 0.0;
                    float totalWeight = 0.0;
                    float lightMarchDist = slabThickness * 0.75;
                    float absorption = 0.0038;
)") + std::string(R"(
                    for (int i = 0; i < maxSteps; ++i) {
                        if (transmittance < 0.015 || dist > tEnd) break;

                        vec3 samplePos = cameraWorldPos + viewDir * dist;
                        float heightFrac = clamp((samplePos.y - cloudBottom) / slabThickness, 0.0, 1.0);
                        float density = sampleCloudDensity(samplePos, heightFrac, useDetail, useHighDetail);

                        if (density > 0.002) {
                            float opticalDepth = 0.0;
                            float lStepBase = lightMarchDist / float(lightSteps);
                            float lDist = lStepBase * (0.35 + 0.35 * jitter);

                            for (int j = 0; j < lightSteps; ++j) {
                                vec3 lPos = samplePos + activeLightDir * lDist;
                                if (lPos.y >= cloudTop || lPos.y <= cloudBottom) break;
                                float lHeightFrac = clamp((lPos.y - cloudBottom) / slabThickness, 0.0, 1.0);
                                float lStep = lStepBase * (0.65 + 0.45 * float(j));
                                opticalDepth += sampleCloudDensity(lPos, lHeightFrac, false, false) * lStep;
                                lDist += lStep;
                            }

                            float sunEnergy = 0.68 * exp(-opticalDepth * absorption * 1.45)
                                            + 0.32 * exp(-opticalDepth * absorption * 0.35);
                            if (usePowder) {
                                float powder = 1.0 - 0.52 * exp(-opticalDepth * absorption * 2.6);
                                float powderBlend = mix(powder, 1.0, smoothstep(0.0, 0.75, cosTheta));
                                sunEnergy *= mix(0.75, 1.25, powderBlend);
                            }

                            float ambientHeight = mix(0.18, 1.0, smoothstep(0.05, 0.90, heightFrac));
                            vec3 ambient = mix(bottomAmbient, topAmbient, ambientHeight);
                            vec3 sampleLight = ambient + directLightColor * (sunEnergy * silverLining * 0.85);

                            float stepTrans = exp(-density * stepSize * absorption);
                            float contribWeight = transmittance * (1.0 - stepTrans);
                            scatteredLight += sampleLight * contribWeight;
                            weightedDist += dist * contribWeight;
                            totalWeight += contribWeight;
                            transmittance *= stepTrans;
                        }

                        dist += stepSize;
                    }

                    if (totalWeight > 0.0005) {
                        float avgDist = weightedDist / totalWeight;
                        float horizonFade = 1.0 - smoothstep(maxDist * 0.32, maxDist, avgDist);
                        float elevationFade = smoothstep(-0.02, 0.09, abs(viewDir.y));
                        float cloudAlpha = clamp((1.0 - transmittance) * horizonFade * mix(0.35, 1.0, elevationFade), 0.0, 1.0);
                        vec3 cloudColor = scatteredLight / max(1.0 - transmittance, 1e-4);
                        cloudColor = cloudColor / (vec3(1.0) + cloudColor * 0.28);
                        vec3 hazeColor = texture(skyboxTexture, viewDir).rgb * skyColor;
                        cloudColor = mix(hazeColor, cloudColor, horizonFade);
                        result = mix(result, cloudColor, cloudAlpha);
                    }
                }

                if (cloudQuality >= 4 && viewDir.y > 0.03) {
                    float cirrusHeight = cloudTop + 1400.0;
                    if (cameraWorldPos.y < cirrusHeight) {
                        float tCirrus = (cirrusHeight - cameraWorldPos.y) / viewDir.y;
                        if (tCirrus < 38000.0) {
                            vec3 cPos = cameraWorldPos + viewDir * tCirrus;
                            vec2 cWind = vec2(cloudWindX, cloudWindZ) * (cloudTime * 0.45);
                            vec2 cUV = cPos.xz * (max(cloudScale, 1e-6) * 0.95) + cWind;
                            float cWarp = texture(noiseTexture, vec3(cUV * 1.6, 0.61)).g;
                            float cNoise = texture(noiseTexture, vec3(cUV * vec2(2.4, 0.85) + vec2(cWarp * 0.35, -cWarp * 0.2), 0.77)).b;
                            float cirrus = smoothstep(0.60, 0.90, cNoise) * smoothstep(0.03, 0.22, viewDir.y);
                            cirrus *= (1.0 - smoothstep(14000.0, 38000.0, tCirrus));
                            vec3 cirrusColor = mix(topAmbient * 1.15, directLightColor * 1.1, 0.55);
                            result = mix(result, cirrusColor, clamp(cirrus * 0.32 * clamp(cloudCover + 0.25, 0.0, 1.0), 0.0, 0.38));
                        }
                    }
                }
            }

            FragColor = vec4(result, 1.0);
        }
    )");

    if (!skyboxShader.loadFromSource(skyboxVertexSrc, skyboxFragmentSrc)) {
        std::cerr << "Failed to load skybox shader" << std::endl;
        return false;
    }

    float vertices[] = {
        -1.0f,  1.0f, -1.0f,
        -1.0f, -1.0f, -1.0f,
         1.0f, -1.0f, -1.0f,
         1.0f, -1.0f, -1.0f,
         1.0f,  1.0f, -1.0f,
        -1.0f,  1.0f, -1.0f,

        -1.0f, -1.0f,  1.0f,
        -1.0f,  1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f, -1.0f,  1.0f,
        -1.0f, -1.0f,  1.0f,

        -1.0f,  1.0f,  1.0f,
        -1.0f,  1.0f, -1.0f,
        -1.0f, -1.0f, -1.0f,
        -1.0f, -1.0f, -1.0f,
        -1.0f, -1.0f,  1.0f,
        -1.0f,  1.0f,  1.0f,

         1.0f,  1.0f, -1.0f,
         1.0f,  1.0f,  1.0f,
         1.0f, -1.0f,  1.0f,
         1.0f, -1.0f,  1.0f,
         1.0f, -1.0f, -1.0f,
         1.0f,  1.0f, -1.0f,

         -1.0f,  1.0f, -1.0f,
          1.0f,  1.0f, -1.0f,
          1.0f,  1.0f,  1.0f,
          1.0f,  1.0f,  1.0f,
         -1.0f,  1.0f,  1.0f,
         -1.0f,  1.0f, -1.0f,

         -1.0f, -1.0f, -1.0f,
         -1.0f, -1.0f,  1.0f,
          1.0f, -1.0f, -1.0f,
          1.0f, -1.0f, -1.0f,
         -1.0f, -1.0f,  1.0f,
          1.0f, -1.0f,  1.0f
    };

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);

    for (auto& body : bodies) {
        if (!loadCelestialTexture(body->texturePath, body->textureId)) {
            std::cout << "Error was occured while loading celestial body texture" << std::endl;
        }
    }
    generateNoiseTexture();

    std::cout << "Skybox initiliazed" << std::endl;
    return true;
}

bool Skybox::loadCelestialTexture(const std::string& path, unsigned int& texID) {
    sf::Image image;
    if (!image.loadFromFile(path)) return false;
    glGenTextures(1, &texID);
    glBindTexture(GL_TEXTURE_2D, texID);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, image.getSize().x, image.getSize().y, 0,
        GL_RGBA, GL_UNSIGNED_BYTE, image.getPixelsPtr());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return true;
}

void Skybox::generateNoiseTexture() {
    constexpr int SIZE = 64;
    constexpr float invSize = 1.0f / static_cast<float>(SIZE);
    std::vector<GLubyte> data(static_cast<size_t>(SIZE * SIZE * SIZE) * 4u);

    const WorleyGrid worley4(4, 101u);
    const WorleyGrid worley8(8, 307u);
    const WorleyGrid worley16(16, 709u);
    const WorleyGrid worley16b(16, 1217u);

    for (int z = 0; z < SIZE; ++z) {
        const float w = (static_cast<float>(z) + 0.5f) * invSize;
        for (int y = 0; y < SIZE; ++y) {
            const float v = (static_cast<float>(y) + 0.5f) * invSize;
            for (int x = 0; x < SIZE; ++x) {
                const float u = (static_cast<float>(x) + 0.5f) * invSize;
                const float p4 = tileablePerlin3D(u, v, w, 4, 17u);
                const float p8 = tileablePerlin3D(u, v, w, 8, 59u);
                const float p16 = tileablePerlin3D(u, v, w, 16, 131u);
                const float perlinFbm = std::clamp((p4 * 0.58f + p8 * 0.28f + p16 * 0.14f) * 0.85f + 0.5f, 0.0f, 1.0f);

                const float w4 = worley4.sampleInverted(u, v, w);
                const float w8 = worley8.sampleInverted(u, v, w);
                const float w16 = worley16.sampleInverted(u, v, w);
                const float w16b = worley16b.sampleInverted(u, v, w);

                const float worleyFbm = w4 * 0.625f + w8 * 0.25f + w16 * 0.125f;
                const float perlinWorley = std::clamp(perlinFbm * 0.46f + worleyFbm * 0.70f - 0.08f, 0.0f, 1.0f);

                const size_t idx = (static_cast<size_t>(z * SIZE + y) * static_cast<size_t>(SIZE) + static_cast<size_t>(x)) * 4u;
                data[idx + 0] = static_cast<GLubyte>(std::round(perlinWorley * 255.0f));
                data[idx + 1] = static_cast<GLubyte>(std::round(w8 * 255.0f));
                data[idx + 2] = static_cast<GLubyte>(std::round(w16 * 255.0f));
                data[idx + 3] = static_cast<GLubyte>(std::round(w16b * 255.0f));
            }
        }
    }

    if (noise3DTexture) {
        glDeleteTextures(1, &noise3DTexture);
        noise3DTexture = 0;
    }
    glGenTextures(1, &noise3DTexture);
    glBindTexture(GL_TEXTURE_3D, noise3DTexture);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, SIZE, SIZE, SIZE, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
}

void Skybox::render(std::shared_ptr<Camera> camera,
    const std::vector<std::shared_ptr<CelestialBody>>& bodies)
{
    if (!camera || !thisDim) return;

    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    skyboxShader.use();

    Matrix4 view = camera->getViewMatrix();
    view.data[12] = 0; view.data[13] = 0; view.data[14] = 0;
    Matrix4 proj = camera->getProjectionMatrix();

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cubemapTexture);
    skyboxShader.setUniform("skyboxTexture", 0);

    int count = std::min(static_cast<int>(bodies.size()), 4);
    skyboxShader.setUniform("numCelestialBodies", count);
    skyboxShader.setUniform("projection", proj);
    skyboxShader.setUniform("view", view);
    skyboxShader.setUniform("skyColor", thisDim->skyColor);
    skyboxShader.setUniform("sunGlowIntensity", thisDim->sunGlowIntensity);

    const int clampedQuality = std::clamp(cloudQuality, 0, 4);
    const bool renderClouds = thisDim->hasClouds && clampedQuality > 0 && noise3DTexture != 0;
    skyboxShader.setUniform("cloudsEnabled", renderClouds);
    if (renderClouds) {
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_3D, noise3DTexture);
        skyboxShader.setUniform("noiseTexture", 5);
        skyboxShader.setUniform("cloudQuality", clampedQuality);
        skyboxShader.setUniform("cloudWindX", thisDim->cloudsWind.x);
        skyboxShader.setUniform("cloudWindY", thisDim->cloudsWind.y);
        skyboxShader.setUniform("cloudWindZ", thisDim->cloudsWind.z);
        skyboxShader.setUniform("cloudTime", cloudTime);
        skyboxShader.setUniform("cloudBottom", cloudBottom);
        skyboxShader.setUniform("cloudTop", cloudTop);
        skyboxShader.setUniform("cloudDensity", thisDim->cloudsDensity);
        skyboxShader.setUniform("cloudCover", thisDim->cloudsCover);
        skyboxShader.setUniform("cloudScale", thisDim->cloudsScale);
        skyboxShader.setUniform("cameraWorldPos", camera->position);
    }

    for (int i = 0; i < count; ++i) {
        const auto& body = bodies[i];
        if (!body || !body->sourceLight) continue;

        Vector3 dir = Vector3(body->sourceLight->direction.x, -body->sourceLight->direction.y, -body->sourceLight->direction.z);
        if (std::abs(dir.x) < 1e-4f) dir.x = 0.01f;
        if (std::abs(dir.z) < 1e-4f) dir.z = 0.01f;

        glActiveTexture(GL_TEXTURE1 + i);
        glBindTexture(GL_TEXTURE_2D, body->textureId);
        skyboxShader.setUniform("celestialTextures[" + std::to_string(i) + "]", 1 + i);
        skyboxShader.setUniform("celestialDirections[" + std::to_string(i) + "]", dir);
        skyboxShader.setUniform("celestialSizes[" + std::to_string(i) + "]", body->size);
        skyboxShader.setUniform("celestialSoftness[" + std::to_string(i) + "]", body->softness);
        if (body->name == "Sun") {
            skyboxShader.setUniform("sunColor", body->sourceLight->color);
        }
    }

    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);

    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
}

void Skybox::cleanup() const {
    if (VAO) glDeleteVertexArrays(1, &VAO);
    if (VBO) glDeleteBuffers(1, &VBO);
    if (cubemapTexture) glDeleteTextures(1, &cubemapTexture);
    if (noise3DTexture) glDeleteTextures(1, &noise3DTexture);
}

void Skybox::updateDayNightCycle(float deltaTime) {
    if (!thisDim || !renderer) return;

    thisDim->timeOfDay += deltaTime * thisDim->daySpeed;
    if (thisDim->timeOfDay >= 1.0f) thisDim->timeOfDay -= 1.0f;

    int numKeyframes = sizeof(keyframes) / sizeof(keyframes[0]);
    int idx1 = 0, idx2 = 0;
    for (int i = 0; i < numKeyframes - 1; i++) {
        if (thisDim->timeOfDay >= keyframes[i].time && thisDim->timeOfDay <= keyframes[i + 1].time) {
            idx1 = i;
            idx2 = i + 1;
            break;
        }
    }

    float t = (thisDim->timeOfDay - keyframes[idx1].time) /
        (keyframes[idx2].time - keyframes[idx1].time);

    float sunHeight = keyframes[idx1].height * (1.0f - t) + keyframes[idx2].height * t;
    float intensity = keyframes[idx1].intensity * (1.0f - t) + keyframes[idx2].intensity * t;
    Vector3 color = keyframes[idx1].color * (1.0f - t) + keyframes[idx2].color * t;

    float angle = thisDim->timeOfDay * 2.0f * 3.14159f;
    Vector3 sunPos = Vector3(
        sin(angle) * sunOrbitRadius,
        sunHeight,
        cos(angle) * sunOrbitRadius
    ).normalized();
    Vector3 lightDir = Vector3(-sunPos.x, -sunPos.y, -sunPos.z).normalized();

    float sunCurve = smoothstep(-0.1f, 0.6f, sunHeight);
    float sunIntensity = intensity * sunCurve;
    thisDim->isDay = (sunHeight > 0.0f);
    if (thisDim->isDay) thisDim->mainLightSource = "Sun";
    else thisDim->mainLightSource = "Moon";

    for (auto& body : thisDim->celestialBodies) {
        if (!body || !body->sourceLight) continue;

        if (body->name == "Sun") {
            body->sourceLight->direction = lightDir;
            body->sourceLight->color = color;
            body->sourceLight->intensity = sunIntensity;
            body->sourceLight->enabled = thisDim->isDay;
        }
        else if (body->name == "Moon") {
            body->sourceLight->direction = -lightDir;
            body->sourceLight->enabled = !thisDim->isDay;
        }
    }

    Vector3 daySkyColor = color * 0.8f + Vector3(0.2f, 0.2f, 0.3f);
    float horizonFactor = 1.0f - std::abs(sunHeight) * 2.0f;
    horizonFactor = std::clamp(horizonFactor, 0.0f, 1.0f);
    horizonFactor = smoothstep(0.0f, 1.0f, horizonFactor);

    float dayFactor = smoothstep(0.1f, 0.6f, sunHeight);
    float nightFactor = smoothstep(-0.2f, -0.4f, sunHeight);

    thisDim->skyColor = thisDim->nightSkyColor * nightFactor
        + thisDim->dawnSkyColor * horizonFactor * (1.0f - nightFactor)
        + daySkyColor * dayFactor * (1.0f - nightFactor - horizonFactor * 0.5f);
    thisDim->skyColor = thisDim->skyColor * (0.8f + 0.2f * horizonFactor);

    float glowIntensity = exp(-std::abs(sunHeight) * 3.0f) * 2.0f + 0.35f;
    thisDim->sunGlowIntensity = glowIntensity;

    float ambientFactor = std::max(0.5f * sunCurve, 0.12f);
    renderer->shader->use();
    renderer->shader->setUniform("ambientStrength", ambientFactor);
}

void Skybox::updateClouds(float deltaTime) {
    cloudTime += deltaTime;
}