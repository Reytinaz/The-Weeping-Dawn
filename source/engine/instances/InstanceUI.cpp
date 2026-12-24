#include "InstanceUI.hpp"
#include <cmath>
#include <vector>
#include <iostream>

#if defined(__APPLE__) || defined(TWD_CORE_UI)
#include "glad.h"
#include <algorithm>
#include <cstdint>

namespace {

struct UIVertex {
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct CoreUIState {
    bool initialized = false;
    bool initFailed = false;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint whiteTex = 0;
    GLint locViewport = -1;
    GLint locTex = -1;

    // Saved GL state between beginUI / endUI
    GLint prevProgram = 0;
    GLint prevVao = 0;
    GLint prevVbo = 0;
    GLint prevActiveTex = 0;
    GLint prevTex2D = 0;
    GLint prevBlendSrcRGB = 0;
    GLint prevBlendDstRGB = 0;
    GLint prevBlendSrcAlpha = 0;
    GLint prevBlendDstAlpha = 0;
    GLint prevViewport[4] = { 0, 0, 0, 0 };
    GLboolean prevBlend = GL_FALSE;
    GLboolean prevDepth = GL_FALSE;
    GLboolean prevCull = GL_FALSE;
    GLboolean prevScissor = GL_FALSE;

    sf::Vector2f viewCenter = sf::Vector2f(640.0f, 360.0f);
    sf::Vector2f viewSize = sf::Vector2f(1280.0f, 720.0f);
    std::vector<UIVertex> scratch;
};

CoreUIState g_ui;

GLuint compileUIShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = {};
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::cerr << "CoreUI shader compile error: " << log << std::endl;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool ensureCoreUIInit() {
    if (g_ui.initialized) return true;
    if (g_ui.initFailed) return false;

    const char* vsSrc = R"(#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec2 aUV;
layout (location = 2) in vec4 aColor;
uniform vec4 uView;
out vec2 vUV;
out vec4 vColor;
void main() {
    vec2 ndc = (aPos - uView.xy) / (uView.zw * 0.5);
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
    vUV = aUV;
    vColor = aColor;
}
)";

    const char* fsSrc = R"(#version 330 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTex;
out vec4 FragColor;
void main() {
    FragColor = texture(uTex, vUV) * vColor;
}
)";

    GLuint vs = compileUIShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileUIShader(GL_FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        g_ui.initFailed = true;
        return false;
    }

    g_ui.program = glCreateProgram();
    glAttachShader(g_ui.program, vs);
    glAttachShader(g_ui.program, fs);
    glLinkProgram(g_ui.program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(g_ui.program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512] = {};
        glGetProgramInfoLog(g_ui.program, sizeof(log), nullptr, log);
        std::cerr << "CoreUI program link error: " << log << std::endl;
        glDeleteProgram(g_ui.program);
        g_ui.program = 0;
        g_ui.initFailed = true;
        return false;
    }

    g_ui.locViewport = glGetUniformLocation(g_ui.program, "uView");
    g_ui.locTex = glGetUniformLocation(g_ui.program, "uTex");

    glGenVertexArrays(1, &g_ui.vao);
    glGenBuffers(1, &g_ui.vbo);
    glBindVertexArray(g_ui.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_ui.vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UIVertex), reinterpret_cast<void*>(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex), reinterpret_cast<void*>(4 * sizeof(float)));
    glBindVertexArray(0);

    const unsigned char white[4] = { 255, 255, 255, 255 };
    glGenTextures(1, &g_ui.whiteTex);
    glBindTexture(GL_TEXTURE_2D, g_ui.whiteTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);

    g_ui.initialized = true;
    return true;
}

void pushQuad(std::vector<UIVertex>& out,
              const sf::Vector2f& p0, const sf::Vector2f& p1,
              const sf::Vector2f& p2, const sf::Vector2f& p3,
              const sf::Vector2f& uv0, const sf::Vector2f& uv1,
              const sf::Vector2f& uv2, const sf::Vector2f& uv3,
              const sf::Color& color) {
    const float r = static_cast<float>(color.r) / 255.0f;
    const float g = static_cast<float>(color.g) / 255.0f;
    const float b = static_cast<float>(color.b) / 255.0f;
    const float a = static_cast<float>(color.a) / 255.0f;
    UIVertex v0{ p0.x, p0.y, uv0.x, uv0.y, r, g, b, a };
    UIVertex v1{ p1.x, p1.y, uv1.x, uv1.y, r, g, b, a };
    UIVertex v2{ p2.x, p2.y, uv2.x, uv2.y, r, g, b, a };
    UIVertex v3{ p3.x, p3.y, uv3.x, uv3.y, r, g, b, a };
    out.push_back(v0);
    out.push_back(v1);
    out.push_back(v2);
    out.push_back(v0);
    out.push_back(v2);
    out.push_back(v3);
}

void flushBatch(GLuint textureId, const std::vector<UIVertex>& verts) {
    if (verts.empty() || !g_ui.initialized) return;
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, textureId ? textureId : g_ui.whiteTex);
    glBindVertexArray(g_ui.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_ui.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(UIVertex)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size()));
}

} // namespace
#endif

void InstanceUI::alignTextInRect(sf::Text& text, const sf::FloatRect& rect, int alignmentX, int alignmentY, float padX, float padY) {
    const sf::FloatRect bounds = text.getLocalBounds();
    const float defaultPad = static_cast<float>(text.getCharacterSize()) * 0.25f;
    const float px = (padX >= 0.0f) ? padX : defaultPad;
    const float py = (padY >= 0.0f) ? padY : defaultPad;

    float x = rect.position.x + px - bounds.position.x;
    if (alignmentX == 2) {
        x = rect.position.x + rect.size.x - bounds.size.x - px - bounds.position.x;
    }
    else if (alignmentX == 3) {
        x = rect.position.x + (rect.size.x - bounds.size.x) * 0.5f - bounds.position.x;
    }

    float y = rect.position.y + py - bounds.position.y;
    if (alignmentY == 2) {
        y = rect.position.y + rect.size.y - bounds.size.y - py - bounds.position.y;
    }
    else if (alignmentY == 3) {
        y = rect.position.y + (rect.size.y - bounds.size.y) * 0.5f - bounds.position.y;
    }

    text.setPosition(sf::Vector2f(std::round(x), std::round(y)));
}

void InstanceUI::beginUI(sf::RenderWindow& window) {
#if defined(__APPLE__) || defined(TWD_CORE_UI)
    if (!ensureCoreUIInit()) return;

    glGetIntegerv(GL_CURRENT_PROGRAM, &g_ui.prevProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &g_ui.prevVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &g_ui.prevVbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &g_ui.prevActiveTex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &g_ui.prevTex2D);
    glGetIntegerv(GL_BLEND_SRC_RGB, &g_ui.prevBlendSrcRGB);
    glGetIntegerv(GL_BLEND_DST_RGB, &g_ui.prevBlendDstRGB);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &g_ui.prevBlendSrcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &g_ui.prevBlendDstAlpha);
    glGetIntegerv(GL_VIEWPORT, g_ui.prevViewport);
    g_ui.prevBlend = glIsEnabled(GL_BLEND);
    g_ui.prevDepth = glIsEnabled(GL_DEPTH_TEST);
    g_ui.prevCull = glIsEnabled(GL_CULL_FACE);
    g_ui.prevScissor = glIsEnabled(GL_SCISSOR_TEST);

    const sf::View& view = window.getView();
    g_ui.viewCenter = view.getCenter();
    g_ui.viewSize = view.getSize();
    if (g_ui.viewSize.x < 1.0f || g_ui.viewSize.y < 1.0f) {
        const sf::Vector2f sz = static_cast<sf::Vector2f>(window.getSize());
        g_ui.viewCenter = sz * 0.5f;
        g_ui.viewSize = sz;
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    glUseProgram(g_ui.program);
    glUniform4f(g_ui.locViewport, g_ui.viewCenter.x, g_ui.viewCenter.y, g_ui.viewSize.x, g_ui.viewSize.y);
    glUniform1i(g_ui.locTex, 0);
#else
    window.pushGLStates();
    window.resetGLStates();
#endif
}

void InstanceUI::endUI(sf::RenderWindow& window) {
#if defined(__APPLE__) || defined(TWD_CORE_UI)
    (void)window;
    if (!g_ui.initialized) return;

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(g_ui.prevTex2D));
    glActiveTexture(static_cast<GLenum>(g_ui.prevActiveTex));
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(g_ui.prevVbo));
    glBindVertexArray(static_cast<GLuint>(g_ui.prevVao));
    glUseProgram(static_cast<GLuint>(g_ui.prevProgram));
    glBlendFuncSeparate(
        static_cast<GLenum>(g_ui.prevBlendSrcRGB),
        static_cast<GLenum>(g_ui.prevBlendDstRGB),
        static_cast<GLenum>(g_ui.prevBlendSrcAlpha),
        static_cast<GLenum>(g_ui.prevBlendDstAlpha)
    );
    if (g_ui.prevBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (g_ui.prevDepth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (g_ui.prevCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (g_ui.prevScissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    glViewport(g_ui.prevViewport[0], g_ui.prevViewport[1], g_ui.prevViewport[2], g_ui.prevViewport[3]);
#else
    window.popGLStates();
#endif
}

void InstanceUI::shutdownUI() {
#if defined(__APPLE__) || defined(TWD_CORE_UI)
    if (g_ui.whiteTex) { glDeleteTextures(1, &g_ui.whiteTex); g_ui.whiteTex = 0; }
    if (g_ui.vbo) { glDeleteBuffers(1, &g_ui.vbo); g_ui.vbo = 0; }
    if (g_ui.vao) { glDeleteVertexArrays(1, &g_ui.vao); g_ui.vao = 0; }
    if (g_ui.program) { glDeleteProgram(g_ui.program); g_ui.program = 0; }
    g_ui.initialized = false;
    g_ui.initFailed = false;
    g_ui.scratch.clear();
#endif
}

void InstanceUI::drawRect(sf::RenderWindow& window, const sf::RectangleShape& rect) {
#if defined(__APPLE__) || defined(TWD_CORE_UI)
    (void)window;
    if (!g_ui.initialized) return;

    const sf::Transform& xf = rect.getTransform();
    const sf::Vector2f sz = rect.getSize();
    const sf::Color fill = rect.getFillColor();
    const sf::Texture* tex = rect.getTexture();

    if (fill.a > 0 && sz.x > 0.0f && sz.y > 0.0f) {
        g_ui.scratch.clear();
        GLuint texId = 0;
        sf::Vector2f uv0(0.0f, 0.0f), uv1(1.0f, 0.0f), uv2(1.0f, 1.0f), uv3(0.0f, 1.0f);
        if (tex) {
            const sf::Vector2u texSz = tex->getSize();
            if (texSz.x > 0 && texSz.y > 0) {
                texId = tex->getNativeHandle();
                const sf::IntRect tr = rect.getTextureRect();
                const float invW = 1.0f / static_cast<float>(texSz.x);
                const float invH = 1.0f / static_cast<float>(texSz.y);
                const float uL = static_cast<float>(tr.position.x) * invW;
                const float uR = static_cast<float>(tr.position.x + tr.size.x) * invW;
                const float vT = static_cast<float>(tr.position.y) * invH;
                const float vB = static_cast<float>(tr.position.y + tr.size.y) * invH;
                uv0 = sf::Vector2f(uL, vT);
                uv1 = sf::Vector2f(uR, vT);
                uv2 = sf::Vector2f(uR, vB);
                uv3 = sf::Vector2f(uL, vB);
            }
        }
        pushQuad(
            g_ui.scratch,
            xf.transformPoint(sf::Vector2f(0.0f, 0.0f)),
            xf.transformPoint(sf::Vector2f(sz.x, 0.0f)),
            xf.transformPoint(sf::Vector2f(sz.x, sz.y)),
            xf.transformPoint(sf::Vector2f(0.0f, sz.y)),
            uv0, uv1, uv2, uv3, fill
        );
        flushBatch(texId, g_ui.scratch);
    }

    const float t = rect.getOutlineThickness();
    const sf::Color outCol = rect.getOutlineColor();
    if (std::abs(t) > 1e-4f && outCol.a > 0) {
        g_ui.scratch.clear();
        const float o = (t > 0.0f) ? t : 0.0f;
        const float i = (t < 0.0f) ? -t : 0.0f;
        const float outerL = -o;
        const float outerT = -o;
        const float outerR = sz.x + o;
        const float outerB = sz.y + o;
        const float innerL = i;
        const float innerT = i;
        const float innerR = sz.x - i;
        const float innerB = sz.y - i;
        const sf::Vector2f z(0.0f, 0.0f);

        // Top, bottom, left, right strips
        pushQuad(g_ui.scratch,
            xf.transformPoint(sf::Vector2f(outerL, outerT)),
            xf.transformPoint(sf::Vector2f(outerR, outerT)),
            xf.transformPoint(sf::Vector2f(outerR, innerT)),
            xf.transformPoint(sf::Vector2f(outerL, innerT)),
            z, z, z, z, outCol);
        pushQuad(g_ui.scratch,
            xf.transformPoint(sf::Vector2f(outerL, innerB)),
            xf.transformPoint(sf::Vector2f(outerR, innerB)),
            xf.transformPoint(sf::Vector2f(outerR, outerB)),
            xf.transformPoint(sf::Vector2f(outerL, outerB)),
            z, z, z, z, outCol);
        pushQuad(g_ui.scratch,
            xf.transformPoint(sf::Vector2f(outerL, innerT)),
            xf.transformPoint(sf::Vector2f(innerL, innerT)),
            xf.transformPoint(sf::Vector2f(innerL, innerB)),
            xf.transformPoint(sf::Vector2f(outerL, innerB)),
            z, z, z, z, outCol);
        pushQuad(g_ui.scratch,
            xf.transformPoint(sf::Vector2f(innerR, innerT)),
            xf.transformPoint(sf::Vector2f(outerR, innerT)),
            xf.transformPoint(sf::Vector2f(outerR, innerB)),
            xf.transformPoint(sf::Vector2f(innerR, innerB)),
            z, z, z, z, outCol);
        flushBatch(0, g_ui.scratch);
    }
#else
    window.draw(rect);
#endif
}

void InstanceUI::drawText(sf::RenderWindow& window, const sf::Text& text) {
#if defined(__APPLE__) || defined(TWD_CORE_UI)
    (void)window;
    if (!g_ui.initialized) return;

    const sf::String& str = text.getString();
    const unsigned int charSize = text.getCharacterSize();
    const sf::Color fill = text.getFillColor();
    if (str.isEmpty() || charSize == 0 || fill.a == 0) return;

    const sf::Font& font = text.getFont();
    const bool isBold = (text.getStyle() & sf::Text::Bold) != 0;
    const bool isItalic = (text.getStyle() & sf::Text::Italic) != 0;
    const float italicShear = isItalic ? 0.209f : 0.0f;
    const float whiteSpaceW = font.getGlyph(U' ', charSize, isBold).advance;
    const float letterSpacing = (whiteSpaceW / 3.0f) * (text.getLetterSpacing() - 1.0f);
    const float lineSpacing = font.getLineSpacing(charSize) * text.getLineSpacing();
    const sf::Transform& xf = text.getTransform();

    struct PendingGlyph {
        sf::Vector2f p0, p1, p2, p3;
        sf::IntRect texRect;
    };
    std::vector<PendingGlyph> glyphs;
    glyphs.reserve(str.getSize());

    float x = 0.0f;
    float y = static_cast<float>(charSize);
    char32_t prevChar = 0;

    for (std::size_t i = 0; i < str.getSize(); ++i) {
        const char32_t cur = str[i];
        if (cur == U'\r') continue;

        x += font.getKerning(prevChar, cur, charSize, isBold);
        prevChar = cur;

        if (cur == U'\n') {
            y += lineSpacing;
            x = 0.0f;
            continue;
        }
        if (cur == U' ') {
            x += whiteSpaceW + letterSpacing;
            continue;
        }
        if (cur == U'\t') {
            x += whiteSpaceW * 4.0f + letterSpacing;
            continue;
        }

        const sf::Glyph& glyph = font.getGlyph(cur, charSize, isBold, 0.0f);
        const sf::FloatRect b = glyph.bounds;
        if (b.size.x > 0.0f && b.size.y > 0.0f) {
            const float left = x + b.position.x;
            const float top = y + b.position.y;
            const float right = left + b.size.x;
            const float bottom = top + b.size.y;
            const float topShear = italicShear * (y - top);
            const float botShear = italicShear * (y - bottom);
            PendingGlyph pg;
            pg.p0 = xf.transformPoint(sf::Vector2f(left + topShear, top));
            pg.p1 = xf.transformPoint(sf::Vector2f(right + topShear, top));
            pg.p2 = xf.transformPoint(sf::Vector2f(right + botShear, bottom));
            pg.p3 = xf.transformPoint(sf::Vector2f(left + botShear, bottom));
            pg.texRect = glyph.textureRect;
            glyphs.push_back(pg);
        }
        x += glyph.advance + letterSpacing;
    }

    if (glyphs.empty()) return;

    // Retrieve font atlas AFTER all getGlyph() calls in case the atlas resized.
    const sf::Texture& atlas = font.getTexture(charSize);
    const sf::Vector2u texSz = atlas.getSize();
    if (texSz.x == 0 || texSz.y == 0) return;

    const float invW = 1.0f / static_cast<float>(texSz.x);
    const float invH = 1.0f / static_cast<float>(texSz.y);

    g_ui.scratch.clear();
    g_ui.scratch.reserve(glyphs.size() * 6);
    for (const auto& pg : glyphs) {
        const float uL = static_cast<float>(pg.texRect.position.x) * invW;
        const float uR = static_cast<float>(pg.texRect.position.x + pg.texRect.size.x) * invW;
        const float vT = static_cast<float>(pg.texRect.position.y) * invH;
        const float vB = static_cast<float>(pg.texRect.position.y + pg.texRect.size.y) * invH;
        pushQuad(g_ui.scratch, pg.p0, pg.p1, pg.p2, pg.p3,
            sf::Vector2f(uL, vT), sf::Vector2f(uR, vT),
            sf::Vector2f(uR, vB), sf::Vector2f(uL, vB),
            fill);
    }

    flushBatch(atlas.getNativeHandle(), g_ui.scratch);
#else
    window.draw(text);
#endif
}