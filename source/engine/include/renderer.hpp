#ifndef RENDERER_HPP
#define RENDERER_HPP

#include "camera.hpp"
#include "Object3D.hpp"
#include "SourceLight.hpp"
#include "shader.hpp"
#include "shadowMap.hpp"
#include "skybox.hpp"
#include "postProcessing.hpp"
#include "dimensionManager.hpp"

class Renderer {
private:
    bool depthShaderLoaded = false;
    bool debugEnabled = false;
    int width, height;
    unsigned int whiteTexture = 0;
    unsigned int depthFBO = 0;
    unsigned int depthTexture = 0;

    unsigned int sunMaskFbo = 0;
    unsigned int sunMaskTexture = 0;
    unsigned int moonMaskFbo = 0;
    unsigned int moonMaskTexture = 0;

    Shader maskShader;
    bool maskInit = false;
    unsigned int maskVao = 0, maskVbo = 0;

    ChunkManager* chunkManager = nullptr;
    PostProcess* postProcess = nullptr;
    Dimension* currentDimension = nullptr;
    std::vector<GodRayParams> rayParams;
    void renderLightMask(const SourceLight& light, unsigned int fbo);
public:
    std::shared_ptr<Camera> camera;
    Shader* shader;
    ShadowMap* shadowMap;

    Renderer(int w, int h);
    ~Renderer();
    bool init();
    void setSize(int w, int h);
    void setDebug(bool b);
    void clear();
    void render(const std::vector<std::shared_ptr<Object3D>>& objects, const std::vector<std::shared_ptr<SourceLight>>& lights, float viewDistance,  float gamma);
    void debugRenderCascade(int cascadeIndex) const;
    void setChunkManager(ChunkManager* chunkManage);
    void setCurrentDimension(Dimension* dimension);
    Vector2 getScreenPosition(const Vector3& worldPos);
};

#endif