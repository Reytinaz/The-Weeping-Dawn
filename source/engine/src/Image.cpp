#include "Image.hpp"

Image::Image(const std::string& name, const std::string& texturePath, const sf::Color& backgroundColor)
    : InstanceUI(name, "Image") {
    shape = new sf::RectangleShape();
    shape->setFillColor(backgroundColor);

    texture = new sf::Texture();
    if (texture->loadFromFile(texturePath)) {
        shape->setTexture(texture, true);
    }
}

void Image::render(sf::RenderWindow& window) {
    if (!isVisible() || !shape) return;
    sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    shape->setSize(rect.size);
    shape->setPosition(rect.position);
    window.draw(*shape);
}
