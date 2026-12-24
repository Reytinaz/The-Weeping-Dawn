#ifndef RENDERER_SHADERS_HPP
#define RENDERER_SHADERS_HPP

#include <string>

namespace RendererShaders {
std::string buildMainVertexShader();
std::string buildMainFragmentShader(int maxCascades);
std::string buildCascadeDebugVertexShader();
std::string buildCascadeDebugFragmentShader();
std::string buildMaskVertexShader();
std::string buildMaskFragmentShader();
std::string buildLocalDepthVertexShader();
std::string buildLocalDepthFragmentShader();
std::string buildAoGiFragmentShader();
std::string buildCompositeVertexShader();
std::string buildCompositeFragmentShader();
}

#endif
