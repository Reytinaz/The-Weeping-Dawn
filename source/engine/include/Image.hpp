#ifndef IMAGE_INSTANCE_HPP
#define IMAGE_INSTANCE_HPP

#include "InstanceUI.hpp"

class Image : public InstanceUI {
public:
    sf::RectangleShape* shape;
    sf::Texture* texture;
    bool preserveAspectCover = true;

    Image(const std::string& name, const std::string& texturePath, const sf::Color& backgroundColor = sf::Color::White);
    virtual ~Image() override;
    void render(sf::RenderWindow& window) override;

private:
    bool textureLoaded = false;
};

#endif