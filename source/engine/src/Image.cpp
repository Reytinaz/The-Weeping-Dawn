#include "Image.hpp"
#include <algorithm>

Image::Image(const std::string& name, const std::string& texturePath, const sf::Color& backgroundColor)
    : InstanceUI(name, "Image")
    , shape(new sf::RectangleShape())
    , texture(new sf::Texture()) {
    shape->setFillColor(backgroundColor);
    if (texture->loadFromFile(texturePath)) {
        texture->setSmooth(true);
        shape->setTexture(texture, true);
        textureLoaded = true;
    }
    else {
        shape->setFillColor(sf::Color(18, 16, 26));
    }
}

Image::~Image() {
    delete shape;
    delete texture;
    shape = nullptr;
    texture = nullptr;
}

void Image::render(sf::RenderWindow& window) {
    if (!isVisible() || !shape) return;
    sf::FloatRect rect = getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize()));
    shape->setSize(rect.size);
    shape->setPosition(rect.position);

    if (textureLoaded && preserveAspectCover && texture && rect.size.x > 1.0f && rect.size.y > 1.0f) {
        const sf::Vector2u texSize = texture->getSize();
        if (texSize.x > 0 && texSize.y > 0) {
            const float texAspect = static_cast<float>(texSize.x) / static_cast<float>(texSize.y);
            const float rectAspect = rect.size.x / rect.size.y;
            int cropW = static_cast<int>(texSize.x);
            int cropH = static_cast<int>(texSize.y);
            int cropX = 0;
            int cropY = 0;
            if (rectAspect > texAspect) {
                cropH = std::max(1, static_cast<int>(static_cast<float>(texSize.x) / rectAspect));
                cropY = (static_cast<int>(texSize.y) - cropH) / 2;
            }
            else {
                cropW = std::max(1, static_cast<int>(static_cast<float>(texSize.y) * rectAspect));
                cropX = (static_cast<int>(texSize.x) - cropW) / 2;
            }
            shape->setTextureRect(sf::IntRect(sf::Vector2i(cropX, cropY), sf::Vector2i(cropW, cropH)));
        }
    }

    InstanceUI::drawRect(window, *shape);
}
