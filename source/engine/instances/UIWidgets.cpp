#include "UIWidgets.hpp"
#include <algorithm>
#include <cmath>

// ==================== Slider ====================

Slider::Slider(const std::string& name, float minVal, float maxVal, float initialVal, float stepVal)
    : InstanceUI(name, "Slider")
    , minValue(minVal)
    , maxValue(maxVal)
    , value(initialVal)
    , step(stepVal) {
    interactive = true;
    setValue(initialVal, false);
}

void Slider::setValue(float newValue, bool notify) {
    float clamped = std::clamp(newValue, minValue, maxValue);
    if (step > 0.0f) {
        clamped = minValue + std::round((clamped - minValue) / step) * step;
        clamped = std::clamp(clamped, minValue, maxValue);
    }
    const bool changed = std::abs(clamped - value) > 1e-6f;
    value = clamped;
    if (notify && changed && onChange) {
        auto cb = onChange;
        cb(value);
    }
}

float Slider::getNormalized() const {
    float span = maxValue - minValue;
    if (span <= 1e-6f) return 0.0f;
    return std::clamp((value - minValue) / span, 0.0f, 1.0f);
}

void Slider::updateFromMouseX(float mouseX, const sf::FloatRect& rect) {
    const float knobW = std::clamp(rect.size.y * 0.45f, 10.0f, 18.0f);
    const float trackLeft = rect.position.x + knobW * 0.5f;
    const float trackWidth = std::max(rect.size.x - knobW, 1.0f);
    const float t = std::clamp((mouseX - trackLeft) / trackWidth, 0.0f, 1.0f);
    setValue(minValue + t * (maxValue - minValue), true);
}

bool Slider::handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) {
    (void)engine;
    if (!enabled || !isVisible()) {
        dragging = false;
        return false;
    }

    const sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left && rect.contains(mousePos)) {
            dragging = true;
            hovered = true;
            updateFromMouseX(mousePos.x, rect);
            return true;
        }
    }
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonReleased>()) {
        if (mb->button == sf::Mouse::Button::Left && dragging) {
            dragging = false;
            return true;
        }
    }
    else if (event.is<sf::Event::MouseMoved>() && dragging) {
        updateFromMouseX(mousePos.x, rect);
        return true;
    }
    else if (const auto* mw = event.getIf<sf::Event::MouseWheelScrolled>()) {
        if (rect.contains(mousePos)) {
            float deltaStep = (step > 0.0f) ? step : (maxValue - minValue) * 0.05f;
            float dir = (mw->delta >= 0.0f) ? 1.0f : -1.0f;
            setValue(value + dir * deltaStep, true);
            return true;
        }
    }
    return false;
}

void Slider::render(sf::RenderWindow& window) {
    if (!isVisible()) return;

    const sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    const float knobW = std::clamp(rect.size.y * 0.45f, 10.0f, 18.0f);
    const float knobH = std::clamp(rect.size.y * 0.85f, 14.0f, rect.size.y);
    const float trackH = std::clamp(rect.size.y * 0.28f, 4.0f, 8.0f);
    const float trackLeft = rect.position.x + knobW * 0.5f;
    const float trackWidth = std::max(rect.size.x - knobW, 1.0f);
    const float trackTop = rect.position.y + (rect.size.y - trackH) * 0.5f;
    const float t = getNormalized();

    sf::RectangleShape track(sf::Vector2f(trackWidth, trackH));
    track.setPosition(sf::Vector2f(trackLeft, trackTop));
    track.setFillColor(trackColor);
    track.setOutlineColor(borderColor);
    track.setOutlineThickness(1.0f);
    InstanceUI::drawRect(window, track);

    if (t > 0.0f) {
        sf::RectangleShape fill(sf::Vector2f(trackWidth * t, trackH));
        fill.setPosition(sf::Vector2f(trackLeft, trackTop));
        fill.setFillColor(fillColor);
        InstanceUI::drawRect(window, fill);
    }

    sf::RectangleShape knob(sf::Vector2f(knobW, knobH));
    knob.setPosition(sf::Vector2f(
        trackLeft + trackWidth * t - knobW * 0.5f,
        rect.position.y + (rect.size.y - knobH) * 0.5f
    ));
    knob.setFillColor((hovered || dragging) ? knobHoverColor : knobColor);
    knob.setOutlineColor(sf::Color(22, 20, 30, 220));
    knob.setOutlineThickness(1.0f);
    InstanceUI::drawRect(window, knob);
}

// ==================== Toggle ====================

Toggle::Toggle(const std::string& name, const sf::Font& font, bool initial)
    : InstanceUI(name, "Toggle")
    , checked(initial)
    , label(font, initial ? "ON" : "OFF", 14) {
    interactive = true;
    label.setFillColor(sf::Color(242, 238, 248));
}

void Toggle::setChecked(bool value, bool notify) {
    const bool changed = (checked != value);
    checked = value;
    label.setString(checked ? "ON" : "OFF");
    if (notify && changed && onChange) {
        auto cb = onChange;
        cb(checked);
    }
}

bool Toggle::handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) {
    (void)engine;
    if (!enabled || !isVisible()) return false;

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left && contains(mousePos, window)) {
            setChecked(!checked, true);
            return true;
        }
    }
    return false;
}

void Toggle::render(sf::RenderWindow& window) {
    if (!isVisible()) return;

    const sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    const float h = std::clamp(rect.size.y, 18.0f, 32.0f);
    const float w = std::clamp(rect.size.x, 56.0f, 92.0f);
    const sf::FloatRect boxRect(
        sf::Vector2f(rect.position.x + rect.size.x - w, rect.position.y + (rect.size.y - h) * 0.5f),
        sf::Vector2f(w, h)
    );

    sf::RectangleShape bg(boxRect.size);
    bg.setPosition(boxRect.position);
    bg.setFillColor(checked ? onColor : offColor);
    bg.setOutlineColor(hovered ? hoverBorderColor : borderColor);
    bg.setOutlineThickness(1.0f);
    InstanceUI::drawRect(window, bg);

    const float pad = 3.0f;
    const float knobSize = std::max(h - pad * 2.0f, 8.0f);
    const float knobX = checked
        ? (boxRect.position.x + boxRect.size.x - knobSize - pad)
        : (boxRect.position.x + pad);

    sf::RectangleShape knob(sf::Vector2f(knobSize, knobSize));
    knob.setPosition(sf::Vector2f(knobX, boxRect.position.y + pad));
    knob.setFillColor(knobColor);
    InstanceUI::drawRect(window, knob);

    sf::FloatRect textRect = boxRect;
    if (checked) {
        textRect.size.x = std::max(boxRect.size.x - knobSize - pad * 2.0f, 1.0f);
    }
    else {
        textRect.position.x += knobSize + pad * 2.0f;
        textRect.size.x = std::max(boxRect.size.x - knobSize - pad * 2.0f, 1.0f);
    }
    label.setString(checked ? "ON" : "OFF");
    label.setCharacterSize(static_cast<unsigned int>(std::clamp(h * 0.48f, 11.0f, 16.0f)));
    label.setFillColor(checked ? sf::Color(248, 244, 255) : sf::Color(180, 174, 198));
    alignTextInRect(label, textRect, 3, 3, 0.0f, 0.0f);
    InstanceUI::drawText(window, label);
}

// ==================== TextInput ====================

TextInput::TextInput(const std::string& name, const sf::Font& font, const std::string& placeholderText, unsigned int fontSize)
    : InstanceUI(name, "TextInput")
    , placeholder(placeholderText)
    , displayText(font, "", fontSize) {
    interactive = true;
}

void TextInput::setValue(const std::string& text, bool notify) {
    std::string trimmed = text.substr(0, maxLength);
    const bool changed = (trimmed != value);
    value = std::move(trimmed);
    if (notify && changed && onChange) {
        auto cb = onChange;
        cb(value);
    }
}

bool TextInput::handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) {
    (void)engine;
    if (!enabled || !isVisible()) {
        focused = false;
        return false;
    }

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left && contains(mousePos, window)) {
            focused = true;
            caretClock.restart();
            return true;
        }
        return false;
    }

    if (!focused) return false;

    if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
        if (kp->code == sf::Keyboard::Key::Escape) {
            return true;
        }
        if (kp->code == sf::Keyboard::Key::Enter) {
            if (onSubmit) {
                auto cb = onSubmit;
                cb(value);
            }
            return true;
        }
        if (kp->code == sf::Keyboard::Key::Backspace) {
            if (!value.empty()) {
                value.pop_back();
                caretClock.restart();
                if (onChange) {
                    auto cb = onChange;
                    cb(value);
                }
            }
            return true;
        }
    }
    else if (const auto* kr = event.getIf<sf::Event::KeyReleased>()) {
        if (kr->code == sf::Keyboard::Key::Escape) {
            focused = false;
            return true;
        }
        return true;
    }
    else if (const auto* te = event.getIf<sf::Event::TextEntered>()) {
        const char32_t u = te->unicode;
        if (u == 8 || u == 13 || u == 27 || u == 127) {
            return true;
        }
        if (u >= 32 && u < 127 && value.size() < maxLength) {
            const char ch = static_cast<char>(u);
            bool accept = true;
            if (allowSignedNumeric) {
                accept = (ch >= '0' && ch <= '9') || (ch == '-' && value.empty());
            }
            if (accept) {
                value.push_back(ch);
                caretClock.restart();
                if (onChange) {
                    auto cb = onChange;
                    cb(value);
                }
            }
            return true;
        }
    }

    return false;
}

void TextInput::render(sf::RenderWindow& window) {
    if (!isVisible()) return;

    const sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    sf::RectangleShape bg(rect.size);
    bg.setPosition(rect.position);
    bg.setFillColor(focused ? focusBackgroundColor : backgroundColor);
    bg.setOutlineColor(focused ? focusBorderColor : (hovered ? sf::Color(126, 118, 152, 240) : borderColor));
    bg.setOutlineThickness(focused ? 1.5f : 1.0f);
    InstanceUI::drawRect(window, bg);

    const float padX = 10.0f;
    const float maxTextWidth = std::max(rect.size.x - padX * 2.0f - 4.0f, 8.0f);
    const bool showingPlaceholder = value.empty() && !focused;

    std::string shown = showingPlaceholder ? placeholder : value;
    displayText.setFillColor(showingPlaceholder ? placeholderColor : textColor);
    displayText.setString(shown);

    while (!showingPlaceholder && shown.size() > 1 && displayText.getLocalBounds().size.x > maxTextWidth) {
        shown.erase(shown.begin());
        displayText.setString(shown);
    }

    alignTextInRect(displayText, rect, 1, 3, padX, 0.0f);
    InstanceUI::drawText(window, displayText);

    if (focused) {
        const float blink = std::fmod(caretClock.getElapsedTime().asSeconds(), 1.0f);
        if (blink < 0.55f) {
            float caretX = rect.position.x + padX;
            if (!shown.empty()) {
                sf::FloatRect gb = displayText.getGlobalBounds();
                caretX = gb.position.x + gb.size.x + 2.0f;
                if (shown.back() == ' ') {
                    caretX += static_cast<float>(displayText.getCharacterSize()) * 0.28f;
                }
            }
            const float caretH = std::min(static_cast<float>(displayText.getCharacterSize()) + 4.0f, rect.size.y - 10.0f);
            sf::RectangleShape caret(sf::Vector2f(2.0f, std::max(caretH, 10.0f)));
            caret.setPosition(sf::Vector2f(
                std::min(caretX, rect.position.x + rect.size.x - padX),
                rect.position.y + (rect.size.y - caret.getSize().y) * 0.5f
            ));
            caret.setFillColor(caretColor);
            InstanceUI::drawRect(window, caret);
        }
    }
}
