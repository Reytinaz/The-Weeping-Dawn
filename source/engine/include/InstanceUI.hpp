#ifndef UI_INSTANCE_HPP
#define UI_INSTANCE_HPP

#include "instance.hpp"

class InstanceUI : public Instance {
public:
    sf::Vector2f position;
    sf::Vector2f size;
    int zIndex = 1;

    InstanceUI(const std::string& name, const std::string& className) : Instance(name, className) {}

    sf::FloatRect getAbsoluteRect(const sf::Vector2f& windowSize) const {
        auto p = parent.lock();
        while (p) {
            if (auto parentUI = std::dynamic_pointer_cast<InstanceUI>(p)) {
                sf::FloatRect parentRect = parentUI->getAbsoluteRect(windowSize);
                return sf::FloatRect(
                    sf::Vector2f(
                        parentRect.position.x + position.x * parentRect.size.x,
                        parentRect.position.y + position.y * parentRect.size.y
                    ),
                    sf::Vector2f(
                        size.x * parentRect.size.x,
                        size.y * parentRect.size.y
                    )
                );
            }
            p = p->parent.lock();
        }
        return sf::FloatRect(
            sf::Vector2f(position.x * windowSize.x, position.y * windowSize.y),
            sf::Vector2f(size.x * windowSize.x, size.y * windowSize.y)
        );
    }
};

#endif