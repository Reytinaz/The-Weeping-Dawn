#ifndef RENDERER_HPP
#define RENDERER_HPP

#include "camera.hpp"
#include "Object3D.hpp"
#include "SourceLight.hpp"
#include "shader.hpp"
#include "shadowMap.hpp"
#include "lightManager.hpp"
#include "particleSystem.hpp"
#include "skybox.hpp"
#include "postProcessing.hpp"
#include "dimensionManager.hpp"
#include <memory>

class Renderer {
private:
    bool depthShaderLoaded = false;
    bool debugEnabled = false;
    bool wireframeEnabled = false;
    bool skyboxRenderedInPass = false;
    int shadowsQuality = 2;
    int giQuality = 1;
    int antiAliasingLevel = 2;
    int width = 1280;
    int height = 720;
    unsigned int whiteTexture = 0;
    unsigned int depthFBO = 0;
    unsigned int depthTexture = 0;

    unsigned int sceneFBO = 0;
    unsigned int sceneColorTex = 0;
    unsigned int sceneDepthTex = 0;
    int sceneFBOWidth = 0;
    int sceneFBOHeight = 0;
    unsigned int aoGiFBO = 0;
    unsigned int aoGiTex = 0;
    int aoGiWidth = 0;
    int aoGiHeight = 0;
    Shader aoGiShader;
    bool aoGiShaderReady = false;
    Shader compositeShader;
    bool compositeShaderReady = false;
    unsigned int compositeVao = 0;
    unsigned int compositeVbo = 0;

    unsigned int localShadowFBO = 0;
    unsigned int localShadowAtlas = 0;
    Shader localDepthShader;
    bool localDepthShaderReady = false;
    std::vector<Matrix4> spotShadowMatrices;

    unsigned int sunMaskFbo = 0;
    unsigned int sunMaskTexture = 0;
    unsigned int moonMaskFbo = 0;
    unsigned int moonMaskTexture = 0;

    Shader maskShader;
    bool maskInit = false;
    unsigned int maskVao = 0, maskVbo = 0;

    mutable Shader cascadeDebugShader;
    mutable bool cascadeDebugInit = false;
    mutable unsigned int cascadeQuadVao = 0, cascadeQuadVbo = 0;

    ChunkManager* chunkManager = nullptr;
    std::unique_ptr<PostProcess> postProcess;
    Dimension* currentDimension = nullptr;
    LightManager lightManager;
    ParticleSystem particleSystem;
    std::vector<SourceLight*> activeLightsScratch;
    std::vector<GodRayParams> rayParams;

    void renderLightMask(const SourceLight& light, unsigned int fbo);
    void initFramebuffers();
    void initSceneFramebuffer();
    void resizeSceneFramebuffer(int w, int h);
    void initLocalShadowAtlas();
    void renderLocalShadows(const std::vector<std::shared_ptr<Object3D>>& objects);
    void renderCompositePass(float fogStart, float fogEnd);
    void renderObjects(const std::vector<std::shared_ptr<Object3D>>& objects);
    void renderTerrain();

public:
    std::shared_ptr<Camera> camera;
    std::unique_ptr<Shader> shader;
    std::unique_ptr<ShadowMap> shadowMap;

    Renderer(int w, int h);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init();
    void setSize(int w, int h);
    void setDebug(bool b);
    void setWireframe(bool b) { wireframeEnabled = b; }
    bool isWireframe() const { return wireframeEnabled; }
    bool wasSkyboxRendered() const { return skyboxRenderedInPass; }
    void setGIQuality(int quality);
    int getGIQuality() const { return giQuality; }
    void setAntiAliasingLevel(int level);
    int getAntiAliasingLevel() const { return antiAliasingLevel; }
    void setShadowsQuality(int quality);
    int getShadowsQuality() const { return shadowsQuality; }
    void setShadowsEnabled(bool enabled) { setShadowsQuality(enabled ? 2 : 0); }
    bool areShadowsEnabled() const { return shadowsQuality > 0; }
    int getActiveLightCount() const { return lightManager.getTotalLights(); }
    void clear();
    void render(const std::vector<std::shared_ptr<Object3D>>& objects, const std::vector<std::shared_ptr<SourceLight>>& lights, float viewDistance, float gamma);
    void debugRenderCascade(int cascadeIndex) const;
    void setChunkManager(ChunkManager* chunkManage);
    void setCurrentDimension(Dimension* dimension);
    ParticleSystem& getParticleSystem() { return particleSystem; }
    const ParticleSystem& getParticleSystem() const { return particleSystem; }
    Vector2 getScreenPosition(const Vector3& worldPos);
};

#endif