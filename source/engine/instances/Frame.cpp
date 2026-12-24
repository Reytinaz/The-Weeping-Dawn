#include "Frame.hpp"

Frame::Frame(const std::string& name, const sf::Color& backgroundColor)
    : InstanceUI(name, "Frame")
    , shape(new sf::RectangleShape()) {
    shape->setFillColor(backgroundColor);
}

Frame::~Frame() {
    delete shape;
    shape = nullptr;
}

void Frame::render(sf::RenderWindow& window) {
    if (!isVisible() || !shape) return;
    sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    shape->setSize(rect.size);
    shape->setPosition(rect.position);
    InstanceUI::drawRect(window, *shape);
}