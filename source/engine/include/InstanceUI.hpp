#ifndef UI_INSTANCE_HPP
#define UI_INSTANCE_HPP

#include "instance.hpp"

class InstanceUI : public Instance {
public:
    sf::Vector2f position;
    sf::Vector2f size;
    int zIndex = 1;
    bool interactive = false;
    bool focused = false;
    bool enabled = true;
    bool hovered = false;

    InstanceUI(const std::string& name, const std::string& className) : Instance(name, className) {}
    virtual ~InstanceUI() override = default;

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

    bool contains(const sf::Vector2f& point, const sf::RenderWindow& window) const {
        return getAbsoluteRect(static_cast<sf::Vector2f>(window.getSize())).contains(point);
    }

    virtual void render(sf::RenderWindow& window) { (void)window; }
    virtual bool handleEvent(const sf::Event& event, const sf::Vector2f& mousePos, sf::RenderWindow& window, Engine& engine) {
        (void)event; (void)mousePos; (void)window; (void)engine;
        return false;
    }
    virtual void updateHover(const sf::Vector2f& mousePos, bool isTopHovered, sf::RenderWindow& window) {
        (void)mousePos; (void)window;
        hovered = isTopHovered;
    }
    virtual bool isCapturingMouse() const { return false; }

    static void alignTextInRect(sf::Text& text, const sf::FloatRect& rect, int alignmentX, int alignmentY, float padX = -1.0f, float padY = -1.0f);
    static void beginUI(sf::RenderWindow& window);
    static void endUI(sf::RenderWindow& window);
    static void shutdownUI();
    static void drawRect(sf::RenderWindow& window, const sf::RectangleShape& rect);
    static void drawText(sf::RenderWindow& window, const sf::Text& text);
};

#endif