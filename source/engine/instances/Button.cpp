#include "Button.hpp"

Button::Button(const std::string& name, const sf::Font& font,
    const std::string& label, unsigned int size,
    const sf::Color& textColor, const sf::Color& backgroundColor)
    : InstanceUI(name, "Button")
    , shape(new sf::RectangleShape())
    , text(new sf::Text(font, label, size))
    , texture(nullptr)
    , hoverColor(210, 210, 210)
    , normalColor(backgroundColor)
    , pressedColor(150, 150, 150)
    , selectedColor(backgroundColor)
    , normalOutlineColor(sf::Color::Transparent)
    , hoverOutlineColor(sf::Color::White)
    , selectedOutlineColor(sf::Color::White) {
    interactive = true;
    text->setFillColor(textColor);
    shape->setFillColor(backgroundColor);
}

Button::Button(const std::string& name, const std::string& texturePath, const sf::Font& font,
    const std::string& label, unsigned int size,
    const sf::Color& textColor, const sf::Color& backgroundColor)
    : InstanceUI(name, "Button")
    , shape(new sf::RectangleShape())
    , text(new sf::Text(font, label, size))
    , texture(new sf::Texture())
    , hoverColor(210, 210, 210)
    , normalColor(backgroundColor)
    , pressedColor(150, 150, 150)
    , selectedColor(backgroundColor)
    , normalOutlineColor(sf::Color::Transparent)
    , hoverOutlineColor(sf::Color::White)
    , selectedOutlineColor(sf::Color::White) {
    interactive = true;
    text->setFillColor(textColor);
    shape->setFillColor(backgroundColor);

    if (texture->loadFromFile(texturePath)) {
        shape->setTexture(texture, true);
    }
}

Button::~Button() {
    delete shape;
    delete text;
    delete texture;
    shape = nullptr;
    text = nullptr;
    texture = nullptr;
}

void Button::syncVisualState() {
    if (!shape) return;
    if (!enabled) {
        sf::Color disabledCol = normalColor;
        disabledCol.a = static_cast<std::uint8_t>(disabledCol.a / 2);
        shape->setFillColor(disabledCol);
        if (useOutlineStates) shape->setOutlineColor(normalOutlineColor);
        return;
    }

    if (pressed && hovered) {
        shape->setFillColor(pressedColor);
    }
    else if (hovered) {
        shape->setFillColor(hoverColor);
    }
    else if (selected) {
        shape->setFillColor(selectedColor);
    }
    else {
        shape->setFillColor(normalColor);
    }

    if (useOutlineStates) {
        if (selected) {
            shape->setOutlineColor(selectedOutlineColor);
        }
        else if (hovered || pressed) {
            shape->setOutlineColor(hoverOutlineColor);
        }
        else {
            shape->setOutlineColor(normalOutlineColor);
        }
    }
}

void Button::updateHover(const sf::Vector2f& mousePos, bool isTopHovered, sf::RenderWindow& window) {
    (void)mousePos; (void)window;
    hovered = enabled && isTopHovered;
    if (!enabled) pressed = false;
    syncVisualState();
}

bool Button::handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) {
    if (!enabled || !isVisible()) {
        pressed = false;
        hovered = false;
        return false;
    }

    if (const auto* mb = event.getIf<sf::Event::MouseButtonPressed>()) {
        if (mb->button == sf::Mouse::Button::Left && InstanceUI::contains(mousePos, window)) {
            pressed = true;
            hovered = true;
            syncVisualState();
            return true;
        }
    }
    else if (const auto* mb = event.getIf<sf::Event::MouseButtonReleased>()) {
        if (mb->button == sf::Mouse::Button::Left && pressed) {
            const bool inside = InstanceUI::contains(mousePos, window);
            pressed = false;
            hovered = inside;
            syncVisualState();
            if (inside && onClick) {
                auto callback = onClick;
                auto selfBtn = std::dynamic_pointer_cast<Button>(shared_from_this());
                callback(engine, selfBtn);
            }
            return true;
        }
    }
    else if (event.is<sf::Event::MouseMoved>() && pressed) {
        hovered = InstanceUI::contains(mousePos, window);
        syncVisualState();
        return true;
    }

    return false;
}

void Button::render(sf::RenderWindow& window) {
    if (!isVisible() || !shape || !text) return;

    syncVisualState();
    sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    shape->setSize(rect.size);
    shape->setPosition(rect.position);

    alignTextInRect(*text, rect, alignmentX, alignmentY, paddingX, paddingY);

    InstanceUI::drawRect(window, *shape);
    InstanceUI::drawText(window, *text);
}

bool Button::contains(const sf::Vector2f& point, sf::RenderWindow& window) const {
    return InstanceUI::contains(point, window);
}