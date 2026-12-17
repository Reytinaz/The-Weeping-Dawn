#ifndef SOURCE_LIGHT_HPP
#define SOURCE_LIGHT_HPP

#include "vector3.hpp"
#include "instance.hpp"

enum LightType {
    DIRECTIONAL_LIGHT,
    POINT_LIGHT,
    SPOT_LIGHT
};

class SourceLight : public Instance {
public:
    LightType type;
    Vector3 position;
    Vector3 direction;
    Vector3 color;
    float intensity = 1.0f;
    float constant = 1.0f;
    float linear = 0.09f;
    float quadratic = 0.032f;
    float cutOff = 12.5f;       // degrees, inner cone
    float outerCutOff = 17.5f;  // degrees, outer cone
    float range = 0.0f;         // <= 0 auto-computes radius from attenuation and intensity
    bool enabled = false;

    SourceLight(const std::string& name);

    Vector3 getWorldPosition() const;
    Vector3 getWorldDirection() const;
    float getEffectiveRange() const;
};

#endif