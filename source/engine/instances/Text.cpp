#include "Text.hpp"

Text::Text(const std::string& name, const sf::Font& font,
    const std::string& content, unsigned int size, const sf::Color& textColor, const sf::Color& backgroundColor)
    : InstanceUI(name, "Text")
    , text(new sf::Text(font, content, size))
    , shape(new sf::RectangleShape())
    , texture(nullptr) {
    text->setFillColor(textColor);
    shape->setFillColor(backgroundColor);
}

Text::Text(const std::string& name, const std::string& texturePath, const sf::Font& font,
    const std::string& content, unsigned int size, const sf::Color& textColor, const sf::Color& backgroundColor)
    : InstanceUI(name, "Text")
    , text(new sf::Text(font, content, size))
    , shape(new sf::RectangleShape())
    , texture(new sf::Texture()) {
    text->setFillColor(textColor);
    shape->setFillColor(backgroundColor);

    if (texture->loadFromFile(texturePath)) {
        shape->setTexture(texture, true);
    }
}

Text::~Text() {
    delete shape;
    delete text;
    delete texture;
    shape = nullptr;
    text = nullptr;
    texture = nullptr;
}

void Text::render(sf::RenderWindow& window) {
    if (!isVisible() || !shape || !text) return;

    sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    shape->setSize(rect.size);
    shape->setPosition(rect.position);

    alignTextInRect(*text, rect, alignmentX, alignmentY, paddingX, paddingY);

    InstanceUI::drawRect(window, *shape);
    InstanceUI::drawText(window, *text);
}