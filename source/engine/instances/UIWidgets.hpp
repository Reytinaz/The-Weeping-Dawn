#ifndef UI_WIDGETS_HPP
#define UI_WIDGETS_HPP

#include "InstanceUI.hpp"
#include <functional>
#include <string>

class Slider : public InstanceUI {
public:
    float minValue = 0.0f;
    float maxValue = 1.0f;
    float value = 0.5f;
    float step = 0.0f;

    sf::Color trackColor = sf::Color(36, 34, 48, 240);
    sf::Color fillColor = sf::Color(196, 134, 88, 255);
    sf::Color knobColor = sf::Color(244, 238, 230, 255);
    sf::Color knobHoverColor = sf::Color(255, 214, 170, 255);
    sf::Color borderColor = sf::Color(84, 78, 108, 220);

    std::function<void(float)> onChange;

    Slider(const std::string& name, float minVal = 0.0f, float maxVal = 1.0f, float initialVal = 0.5f, float stepVal = 0.0f);

    void setValue(float newValue, bool notify = false);
    float getNormalized() const;

    void render(sf::RenderWindow& window) override;
    bool handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) override;
    bool isCapturingMouse() const override { return dragging; }

private:
    bool dragging = false;
    void updateFromMouseX(float mouseX, const sf::FloatRect& rect);
};

class Toggle : public InstanceUI {
public:
    bool checked = false;
    sf::Color offColor = sf::Color(40, 38, 54, 245);
    sf::Color onColor = sf::Color(168, 108, 72, 255);
    sf::Color knobColor = sf::Color(242, 237, 232, 255);
    sf::Color borderColor = sf::Color(92, 86, 118, 220);
    sf::Color hoverBorderColor = sf::Color(214, 166, 126, 255);

    std::function<void(bool)> onChange;

    Toggle(const std::string& name, const sf::Font& font, bool initial = false);

    void setChecked(bool value, bool notify = false);
    void render(sf::RenderWindow& window) override;
    bool handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) override;

private:
    sf::Text label;
};

class TextInput : public InstanceUI {
public:
    std::string value;
    std::string placeholder;
    size_t maxLength = 32;
    bool allowSignedNumeric = false;

    sf::Color backgroundColor = sf::Color(20, 19, 29, 240);
    sf::Color focusBackgroundColor = sf::Color(28, 26, 40, 250);
    sf::Color borderColor = sf::Color(78, 72, 102, 230);
    sf::Color focusBorderColor = sf::Color(210, 150, 102, 255);
    sf::Color textColor = sf::Color(240, 236, 232, 255);
    sf::Color placeholderColor = sf::Color(138, 132, 152, 210);
    sf::Color caretColor = sf::Color(232, 178, 130, 255);

    std::function<void(const std::string&)> onChange;
    std::function<void(const std::string&)> onSubmit;

    TextInput(const std::string& name, const sf::Font& font, const std::string& placeholderText = "", unsigned int fontSize = 18);

    void setValue(const std::string& text, bool notify = false);
    void render(sf::RenderWindow& window) override;
    bool handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) override;

private:
    sf::Text displayText;
    sf::Clock caretClock;
};

#endif
