#include "shader.hpp"
#include "glad.h"
#include <fstream>
#include <sstream>

Shader::Shader() : programID(0) {}

Shader::~Shader() {
    destroyProgram();
}

Shader::Shader(Shader&& other) noexcept
    : programID(other.programID), uniformCache(std::move(other.uniformCache)) {
    other.programID = 0;
}

Shader& Shader::operator=(Shader&& other) noexcept {
    if (this != &other) {
        destroyProgram();
        programID = other.programID;
        uniformCache = std::move(other.uniformCache);
        other.programID = 0;
    }
    return *this;
}

void Shader::destroyProgram() {
    if (programID) {
        glDeleteProgram(programID);
        programID = 0;
    }
    uniformCache.clear();
}

int Shader::getUniformLocation(const std::string& name) const {
    if (!programID) return -1;
    auto it = uniformCache.find(name);
    if (it != uniformCache.end()) {
        return it->second;
    }
    int loc = glGetUniformLocation(programID, name.c_str());
    uniformCache.emplace(name, loc);
    return loc;
}

std::string Shader::loadFile(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "ERROR: Could not open shader file: " << path << std::endl;
        return "";
    }

    std::stringstream stream;
    stream << file.rdbuf();
    return stream.str();
}

unsigned int Shader::compileShader(const std::string& source, unsigned int type) {
    unsigned int shader = glCreateShader(type);
    if (!shader) return 0;

    const char* src = source.c_str();
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);

    std::string label = "SHADER";
    if (type == GL_VERTEX_SHADER) label = "VERTEX";
    else if (type == GL_FRAGMENT_SHADER) label = "FRAGMENT";
    else if (type == GL_GEOMETRY_SHADER) label = "GEOMETRY";
    else if (type == GL_COMPUTE_SHADER) label = "COMPUTE";

    if (!checkCompileErrors(shader, label)) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool Shader::checkCompileErrors(unsigned int shader, const std::string& type) {
    int success = 0;
    char infoLog[1024];

    if (type != "PROGRAM") {
        glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
        if (!success) {
            glGetShaderInfoLog(shader, sizeof(infoLog), nullptr, infoLog);
            std::cerr << "ERROR::SHADER_COMPILATION_ERROR of type: " << type << "\n"
                << infoLog << "\n -- --------------------------------------------------- -- " << std::endl;
            return false;
        }
    }
    else {
        glGetProgramiv(shader, GL_LINK_STATUS, &success);
        if (!success) {
            glGetProgramInfoLog(shader, sizeof(infoLog), nullptr, infoLog);
            std::cerr << "ERROR::PROGRAM_LINKING_ERROR of type: " << type << "\n"
                << infoLog << "\n -- --------------------------------------------------- -- " << std::endl;
            return false;
        }
    }
    return true;
}

bool Shader::loadFromFile(const std::string& vertexPath, const std::string& fragmentPath) {
    std::string vertexCode = loadFile(vertexPath);
    std::string fragmentCode = loadFile(fragmentPath);

    if (vertexCode.empty() || fragmentCode.empty()) {
        return false;
    }

    return loadFromSource(vertexCode, fragmentCode);
}

bool Shader::loadFromSource(const std::string& vertexSrc, const std::string& fragSrc) {
    unsigned int vertexShader = compileShader(vertexSrc, GL_VERTEX_SHADER);
    unsigned int fragmentShader = compileShader(fragSrc, GL_FRAGMENT_SHADER);

    if (!vertexShader || !fragmentShader) {
        if (vertexShader) glDeleteShader(vertexShader);
        if (fragmentShader) glDeleteShader(fragmentShader);
        return false;
    }

    unsigned int newProgram = glCreateProgram();
    glAttachShader(newProgram, vertexShader);
    glAttachShader(newProgram, fragmentShader);
    glLinkProgram(newProgram);

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);

    if (!checkCompileErrors(newProgram, "PROGRAM")) {
        glDeleteProgram(newProgram);
        return false;
    }

    destroyProgram();
    programID = newProgram;
    return true;
}

bool Shader::loadFromSource(const std::string& vertexSource, const std::string& geometrySource, const std::string& fragmentSource) {
    unsigned int vertexShader = compileShader(vertexSource, GL_VERTEX_SHADER);
    unsigned int geometryShader = compileShader(geometrySource, GL_GEOMETRY_SHADER);
    unsigned int fragmentShader = compileShader(fragmentSource, GL_FRAGMENT_SHADER);

    if (!vertexShader || !geometryShader || !fragmentShader) {
        if (vertexShader) glDeleteShader(vertexShader);
        if (geometryShader) glDeleteShader(geometryShader);
        if (fragmentShader) glDeleteShader(fragmentShader);
        return false;
    }

    unsigned int newProgram = glCreateProgram();
    glAttachShader(newProgram, vertexShader);
    glAttachShader(newProgram, geometryShader);
    glAttachShader(newProgram, fragmentShader);
    glLinkProgram(newProgram);

    glDeleteShader(vertexShader);
    glDeleteShader(geometryShader);
    glDeleteShader(fragmentShader);

    if (!checkCompileErrors(newProgram, "PROGRAM")) {
        glDeleteProgram(newProgram);
        return false;
    }

    destroyProgram();
    programID = newProgram;
    return true;
}

bool Shader::loadComputeFromSource(const std::string& computeSrc) {
    unsigned int computeShader = compileShader(computeSrc, GL_COMPUTE_SHADER);
    if (!computeShader) {
        return false;
    }

    unsigned int newProgram = glCreateProgram();
    glAttachShader(newProgram, computeShader);
    glLinkProgram(newProgram);
    glDeleteShader(computeShader);

    if (!checkCompileErrors(newProgram, "PROGRAM")) {
        glDeleteProgram(newProgram);
        return false;
    }

    destroyProgram();
    programID = newProgram;
    return true;
}

void Shader::use() const {
    if (programID) {
        glUseProgram(programID);
    }
}

void Shader::setUniform(const std::string& name, unsigned int value) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform1i(loc, static_cast<int>(value));
}

void Shader::setUniform(const std::string& name, int value) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform1i(loc, value);
}

void Shader::setUniform(const std::string& name, float value) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform1f(loc, value);
}

void Shader::setUniform(const std::string& name, int x, int y) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform2i(loc, x, y);
}

void Shader::setUniform(const std::string& name, float x, float y) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform2f(loc, x, y);
}

void Shader::setUniform(const std::string& name, const float* values, int count) const {
    int loc = getUniformLocation(name);
    if (loc != -1 && values && count >= 16) {
        glUniformMatrix4fv(loc, count / 16, GL_FALSE, values);
    }
}

void Shader::setUniform(const std::string& name, const Vector3& vec3) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform3f(loc, vec3.x, vec3.y, vec3.z);
}

void Shader::setUniform(const std::string& name, const Vector2& vec2) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform2f(loc, vec2.u, vec2.v);
}

void Shader::setUniform(const std::string& name, const Matrix4& mat) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniformMatrix4fv(loc, 1, GL_FALSE, mat.ptr());
}

void Shader::setUniformTranspose(const std::string& name, const Matrix4& mat) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniformMatrix4fv(loc, 1, GL_TRUE, mat.ptr());
}

void Shader::setUniform(const std::string& name, float x, float y, float z) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform3f(loc, x, y, z);
}

void Shader::setUniform(const std::string& name, float x, float y, float z, float w) const {
    int loc = getUniformLocation(name);
    if (loc != -1) glUniform4f(loc, x, y, z, w);
}