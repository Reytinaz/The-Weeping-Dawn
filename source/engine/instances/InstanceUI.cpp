#include "InstanceUI.hpp"
#include <cmath>

void InstanceUI::alignTextInRect(sf::Text& text, const sf::FloatRect& rect, int alignmentX, int alignmentY, float padX, float padY) {
    const sf::FloatRect bounds = text.getLocalBounds();
    const float defaultPad = static_cast<float>(text.getCharacterSize()) * 0.25f;
    const float px = (padX >= 0.0f) ? padX : defaultPad;
    const float py = (padY >= 0.0f) ? padY : defaultPad;

    float x = rect.position.x + px - bounds.position.x;
    if (alignmentX == 2) {
        x = rect.position.x + rect.size.x - bounds.size.x - px - bounds.position.x;
    }
    else if (alignmentX == 3) {
        x = rect.position.x + (rect.size.x - bounds.size.x) * 0.5f - bounds.position.x;
    }

    float y = rect.position.y + py - bounds.position.y;
    if (alignmentY == 2) {
        y = rect.position.y + rect.size.y - bounds.size.y - py - bounds.position.y;
    }
    else if (alignmentY == 3) {
        y = rect.position.y + (rect.size.y - bounds.size.y) * 0.5f - bounds.position.y;
    }

    text.setPosition(sf::Vector2f(std::round(x), std::round(y)));
}