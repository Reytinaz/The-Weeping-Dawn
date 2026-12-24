#include "gameUI.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <random>
#include <sstream>

namespace {
namespace Theme {
    const sf::Color Scrim(10, 9, 16, 155);
    const sf::Color PauseScrim(8, 8, 14, 178);
    const sf::Color PanelBg(16, 15, 24, 228);
    const sf::Color CardBg(24, 22, 35, 232);
    const sf::Color InsetBg(13, 12, 20, 235);
    const sf::Color Border(88, 79, 112, 195);
    const sf::Color BorderSubtle(62, 56, 82, 170);
    const sf::Color Accent(154, 102, 232, 255);
    const sf::Color AccentText(198, 162, 252, 255);

    const sf::Color PrimaryNormal(114, 68, 188, 245);
    const sf::Color PrimaryHover(140, 88, 222, 255);
    const sf::Color PrimaryPressed(84, 48, 146, 255);
    const sf::Color PrimaryOutline(208, 178, 255, 228);

    const sf::Color SecondaryNormal(34, 31, 47, 238);
    const sf::Color SecondaryHover(52, 47, 70, 248);
    const sf::Color SecondaryPressed(24, 22, 34, 255);
    const sf::Color SecondaryOutline(94, 86, 120, 205);

    const sf::Color DangerNormal(112, 42, 48, 238);
    const sf::Color DangerHover(152, 58, 66, 250);
    const sf::Color DangerPressed(86, 30, 36, 255);
    const sf::Color DangerOutline(218, 108, 114, 225);

    const sf::Color RowNormal(28, 26, 40, 232);
    const sf::Color RowHover(42, 38, 58, 245);
    const sf::Color RowSelected(54, 38, 86, 248);
    const sf::Color RowSelectedOutline(174, 128, 246, 255);

    const sf::Color TextPrimary(242, 238, 248, 255);
    const sf::Color TextSecondary(182, 174, 198, 255);
    const sf::Color TextMuted(132, 124, 150, 255);
    const sf::Color TextError(236, 126, 126, 255);
    const sf::Color TextOk(170, 218, 168, 255);
}

enum class ButtonVariant { Primary, Secondary, Danger, Row };

std::shared_ptr<Frame> makePanel(const std::shared_ptr<Instance>& parent, const std::string& name,
                                 sf::Vector2f pos, sf::Vector2f size, int z,
                                 sf::Color bg, sf::Color border = sf::Color::Transparent, float borderThick = 1.0f) {
    auto f = parent->addChild<Frame>(name, bg);
    f->position = pos;
    f->size = size;
    f->zIndex = z;
    if (border != sf::Color::Transparent) {
        f->shape->setOutlineColor(border);
        f->shape->setOutlineThickness(borderThick);
    }
    return f;
}

std::shared_ptr<Text> makeLabel(const std::shared_ptr<Instance>& parent, const std::string& name,
                                const sf::Font& font, const std::string& content, unsigned int fontSize,
                                sf::Vector2f pos, sf::Vector2f size, int z,
                                sf::Color color, int alignX = 1, int alignY = 3, float padX = 0.0f) {
    auto t = parent->addChild<Text>(name, font, content, fontSize, color, sf::Color::Transparent);
    t->position = pos;
    t->size = size;
    t->zIndex = z;
    t->alignmentX = alignX;
    t->alignmentY = alignY;
    t->paddingX = padX;
    t->paddingY = 0.0f;
    return t;
}

void styleButton(const std::shared_ptr<Button>& btn, ButtonVariant variant) {
    btn->useOutlineStates = true;
    btn->shape->setOutlineThickness(1.0f);
    switch (variant) {
    case ButtonVariant::Primary:
        btn->normalColor = Theme::PrimaryNormal;
        btn->hoverColor = Theme::PrimaryHover;
        btn->pressedColor = Theme::PrimaryPressed;
        btn->selectedColor = Theme::PrimaryHover;
        btn->normalOutlineColor = Theme::PrimaryOutline;
        btn->hoverOutlineColor = sf::Color(232, 212, 255, 245);
        btn->selectedOutlineColor = Theme::PrimaryOutline;
        break;
    case ButtonVariant::Secondary:
        btn->normalColor = Theme::SecondaryNormal;
        btn->hoverColor = Theme::SecondaryHover;
        btn->pressedColor = Theme::SecondaryPressed;
        btn->selectedColor = Theme::SecondaryHover;
        btn->normalOutlineColor = Theme::SecondaryOutline;
        btn->hoverOutlineColor = Theme::Accent;
        btn->selectedOutlineColor = Theme::Accent;
        break;
    case ButtonVariant::Danger:
        btn->normalColor = Theme::DangerNormal;
        btn->hoverColor = Theme::DangerHover;
        btn->pressedColor = Theme::DangerPressed;
        btn->selectedColor = Theme::DangerHover;
        btn->normalOutlineColor = Theme::DangerOutline;
        btn->hoverOutlineColor = sf::Color(246, 152, 156, 250);
        btn->selectedOutlineColor = Theme::DangerOutline;
        break;
    case ButtonVariant::Row:
        btn->normalColor = Theme::RowNormal;
        btn->hoverColor = Theme::RowHover;
        btn->pressedColor = Theme::SecondaryPressed;
        btn->selectedColor = Theme::RowSelected;
        btn->normalOutlineColor = Theme::BorderSubtle;
        btn->hoverOutlineColor = Theme::SecondaryOutline;
        btn->selectedOutlineColor = Theme::RowSelectedOutline;
        break;
    }
    btn->shape->setFillColor(btn->normalColor);
    btn->shape->setOutlineColor(btn->normalOutlineColor);
}

std::shared_ptr<Button> makeButton(const std::shared_ptr<Instance>& parent, const std::string& name,
                                   const sf::Font& font, const std::string& label, unsigned int fontSize,
                                   sf::Vector2f pos, sf::Vector2f size, int z, ButtonVariant variant,
                                   int alignX = 3, float padX = 12.0f) {
    auto b = parent->addChild<Button>(name, font, label, fontSize, Theme::TextPrimary, Theme::SecondaryNormal);
    b->position = pos;
    b->size = size;
    b->zIndex = z;
    b->alignmentX = alignX;
    b->alignmentY = 3;
    b->paddingX = padX;
    b->paddingY = 0.0f;
    styleButton(b, variant);
    return b;
}

std::string trimWhitespace(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

std::string sanitizeWorldFilename(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (unsigned char c : name) {
        if (std::isalnum(c)) {
            out.push_back(static_cast<char>(c));
        }
        else if (c == ' ' || c == '-' || c == '_') {
            if (!out.empty() && out.back() != '_') out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    if (out.empty()) out = "World";
    return out;
}

std::string formatFloat(float val, int decimals) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(decimals) << val;
    return oss.str();
}

std::string formatFpsLimit(int limit, bool vsync) {
    if (vsync) return "VSYNC";
    if (limit <= 0) return "UNLIMITED";
    return std::to_string(limit) + " FPS";
}

std::string formatQualityLevel(int quality) {
    switch (quality) {
    case 0: return "OFF";
    case 1: return "LOW";
    case 2: return "MEDIUM";
    case 3: return "HIGH";
    default: return "MEDIUM";
    }
}

std::string formatTimestamp(int64_t epochSec) {
    if (epochSec <= 0) return "Unknown";
    std::time_t raw = static_cast<std::time_t>(epochSec);
    std::tm tmBuf{};
#ifdef _WIN32
    if (localtime_s(&tmBuf, &raw) != 0) return "Unknown";
#else
    if (!localtime_r(&raw, &tmBuf)) return "Unknown";
#endif
    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y-%m-%d %H:%M");
    return oss.str();
}
} // namespace

GameUI::GameUI(Engine& engineRef, const sf::Font& fontRef)
    : engine(engineRef)
    , font(fontRef) {
}

void GameUI::init() {
    buildBackdrop();
    buildMainMenu();
    buildWorldsMenu();
    buildSettingsMenu();
    buildPauseMenu();
    buildDevHUD();

    syncSettingsControls();
    showScreen(MenuScreen::MAIN);
}

void GameUI::buildBackdrop() {
    backgroundImage = engine.scene.interface->addChild<Image>("BackgroundImage", "assets/images/Menu.jpg");
    backgroundImage->position = sf::Vector2f(0.0f, 0.0f);
    backgroundImage->size = sf::Vector2f(1.0f, 1.0f);
    backgroundImage->zIndex = 0;

    menuScrim = makePanel(engine.scene.interface, "MenuScrim", { 0.0f, 0.0f }, { 1.0f, 1.0f }, 1, Theme::Scrim);
}

void GameUI::buildMainMenu() {
    menuUI = engine.scene.interface->addChild<Container>("MenuUI");

    auto panel = makePanel(menuUI, "MenuPanel", { 0.06f, 0.17f }, { 0.34f, 0.66f }, 10, Theme::PanelBg, Theme::Border, 1.0f);
    makePanel(panel, "AccentBar", { 0.0f, 0.0f }, { 1.0f, 0.008f }, 11, Theme::Accent);

    makeLabel(panel, "TitleLine1", font, "THE WEEPING", 40, { 0.10f, 0.115f }, { 0.82f, 0.10f }, 12, Theme::TextPrimary);
    makeLabel(panel, "TitleLine2", font, "DAWN", 46, { 0.10f, 0.21f }, { 0.82f, 0.115f }, 12, Theme::AccentText);

    makePanel(panel, "Divider", { 0.10f, 0.37f }, { 0.80f, 0.002f }, 12, Theme::BorderSubtle);

    auto playBtn = makeButton(panel, "Play", font, "PLAY", 20, { 0.10f, 0.445f }, { 0.80f, 0.115f }, 14, ButtonVariant::Primary);
    playBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        refreshWorldsList();
        showScreen(MenuScreen::WORLDS);
    };

    auto settingsBtn = makeButton(panel, "Settings", font, "SETTINGS", 20, { 0.10f, 0.595f }, { 0.80f, 0.115f }, 14, ButtonVariant::Secondary);
    settingsBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        settingsReturnScreen = MenuScreen::MAIN;
        syncSettingsControls();
        showScreen(MenuScreen::SETTINGS);
    };

    auto exitBtn = makeButton(panel, "Exit", font, "EXIT", 20, { 0.10f, 0.745f }, { 0.80f, 0.115f }, 14, ButtonVariant::Secondary);
    exitBtn->onClick = [](Engine& eng, std::shared_ptr<Button>&) {
        eng.exit();
    };
}

void GameUI::buildWorldsMenu() {
    worldsUI = engine.scene.interface->addChild<Container>("WorldsUI");

    auto panel = makePanel(worldsUI, "WorldsPanel", { 0.08f, 0.07f }, { 0.84f, 0.86f }, 10, Theme::PanelBg, Theme::Border, 1.0f);
    makePanel(panel, "AccentBar", { 0.0f, 0.0f }, { 1.0f, 0.006f }, 11, Theme::Accent);

    makeLabel(panel, "Title", font, "WORLDS", 30, { 0.035f, 0.03f }, { 0.40f, 0.065f }, 12, Theme::TextPrimary);
    worldsCountText = makeLabel(panel, "Count", font, "0 saved worlds", 14, { 0.035f, 0.095f }, { 0.40f, 0.035f }, 12, Theme::TextMuted);
    makePanel(panel, "HeaderDivider", { 0.035f, 0.145f }, { 0.93f, 0.002f }, 12, Theme::BorderSubtle);

    // Left column: saved worlds list
    auto leftCol = makePanel(panel, "LeftCol", { 0.035f, 0.175f }, { 0.545f, 0.695f }, 11, sf::Color::Transparent);
    makeLabel(leftCol, "ListHeading", font, "SAVED WORLDS", 13, { 0.0f, 0.0f }, { 0.6f, 0.045f }, 12, Theme::AccentText);

    worldsListContainer = makePanel(leftCol, "Worlds", { 0.0f, 0.06f }, { 1.0f, 0.82f }, 12, Theme::InsetBg, Theme::BorderSubtle, 1.0f);

    worldsPrevBtn = makeButton(leftCol, "PrevPage", font, "< PREV", 14, { 0.0f, 0.91f }, { 0.22f, 0.085f }, 14, ButtonVariant::Secondary);
    worldsPrevBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        if (worldsPage > 0) {
            --worldsPage;
            rebuildWorldsPage();
        }
    };

    worldsPageText = makeLabel(leftCol, "PageLabel", font, "Page 1 / 1", 14, { 0.25f, 0.91f }, { 0.50f, 0.085f }, 13, Theme::TextSecondary, 3, 3);

    worldsNextBtn = makeButton(leftCol, "NextPage", font, "NEXT >", 14, { 0.78f, 0.91f }, { 0.22f, 0.085f }, 14, ButtonVariant::Secondary);
    worldsNextBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        const int totalPages = std::max(1, static_cast<int>((cachedWorlds.size() + kWorldsPerPage - 1) / kWorldsPerPage));
        if (worldsPage + 1 < totalPages) {
            ++worldsPage;
            rebuildWorldsPage();
        }
    };

    // Right column: selected world + create new world
    auto rightCol = makePanel(panel, "RightCol", { 0.61f, 0.175f }, { 0.355f, 0.695f }, 11, sf::Color::Transparent);

    auto infoCard = makePanel(rightCol, "SelectedCard", { 0.0f, 0.06f }, { 1.0f, 0.39f }, 12, Theme::CardBg, Theme::BorderSubtle, 1.0f);
    makeLabel(infoCard, "Heading", font, "SELECTED WORLD", 13, { 0.06f, 0.08f }, { 0.88f, 0.11f }, 13, Theme::AccentText);
    selectedWorldNameText = makeLabel(infoCard, "Name", font, "None selected", 22, { 0.06f, 0.22f }, { 0.88f, 0.19f }, 13, Theme::TextPrimary);
    selectedWorldMetaText = makeLabel(infoCard, "Meta", font, "Choose a world from the list\nor create a new one below.", 14,
                                      { 0.06f, 0.43f }, { 0.88f, 0.26f }, 13, Theme::TextSecondary, 1, 1);

    playSelectedBtn = makeButton(infoCard, "PlaySelected", font, "PLAY WORLD", 16, { 0.06f, 0.73f }, { 0.50f, 0.20f }, 14, ButtonVariant::Primary);
    playSelectedBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        launchSelectedWorld();
    };

    deleteWorldBtn = makeButton(infoCard, "DeleteWorld", font, "DELETE", 15, { 0.60f, 0.73f }, { 0.34f, 0.20f }, 14, ButtonVariant::Danger);
    deleteWorldBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        if (engine.selectedWorld.empty()) return;
        if (!deleteArmed) {
            deleteArmed = true;
            deleteWorldBtn->text->setString("CONFIRM?");
            setWorldsStatus("Click CONFIRM? again to permanently delete.", true);
            return;
        }
        std::string targetPath;
        std::string targetName = engine.selectedWorld;
        for (const auto& w : cachedWorlds) {
            if (w.id == engine.selectedWorld) {
                targetPath = w.path;
                targetName = w.name;
                break;
            }
        }
        deleteArmed = false;
        deleteWorldBtn->text->setString("DELETE");
        if (!targetPath.empty() && engine.worldManagment.deleteWorld(targetPath)) {
            engine.selectedWorld.clear();
            refreshWorldsList();
            setWorldsStatus("Deleted \"" + targetName + "\".", false);
        }
        else {
            setWorldsStatus("Failed to delete world.", true);
        }
    };

    auto createCard = makePanel(rightCol, "CreateCard", { 0.0f, 0.49f }, { 1.0f, 0.505f }, 12, Theme::CardBg, Theme::BorderSubtle, 1.0f);
    makeLabel(createCard, "Heading", font, "CREATE NEW WORLD", 13, { 0.06f, 0.06f }, { 0.88f, 0.09f }, 13, Theme::AccentText);

    makeLabel(createCard, "NameCaption", font, "World Name", 13, { 0.06f, 0.17f }, { 0.88f, 0.08f }, 13, Theme::TextSecondary);
    newWorldNameInput = createCard->addChild<TextInput>("WorldNameInput", font, "New World", 16);
    newWorldNameInput->position = { 0.06f, 0.255f };
    newWorldNameInput->size = { 0.88f, 0.145f };
    newWorldNameInput->zIndex = 14;
    newWorldNameInput->maxLength = 28;
    newWorldNameInput->onSubmit = [this](const std::string&) { createWorldFromInputs(); };

    makeLabel(createCard, "SeedCaption", font, "Seed (leave blank for random)", 13, { 0.06f, 0.435f }, { 0.88f, 0.08f }, 13, Theme::TextSecondary);
    newWorldSeedInput = createCard->addChild<TextInput>("WorldSeedInput", font, "Random", 16);
    newWorldSeedInput->position = { 0.06f, 0.52f };
    newWorldSeedInput->size = { 0.88f, 0.145f };
    newWorldSeedInput->zIndex = 14;
    newWorldSeedInput->maxLength = 10;
    newWorldSeedInput->allowSignedNumeric = true;
    newWorldSeedInput->onSubmit = [this](const std::string&) { createWorldFromInputs(); };

    auto createBtn = makeButton(createCard, "CreateWorld", font, "CREATE WORLD", 16, { 0.06f, 0.71f }, { 0.88f, 0.155f }, 14, ButtonVariant::Primary);
    createBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        createWorldFromInputs();
    };

    worldsStatusText = makeLabel(createCard, "Status", font, "", 13, { 0.06f, 0.885f }, { 0.88f, 0.09f }, 13, Theme::TextMuted);

    // Footer
    makePanel(panel, "FooterDivider", { 0.035f, 0.89f }, { 0.93f, 0.002f }, 12, Theme::BorderSubtle);

    auto backBtn = makeButton(panel, "Back", font, "BACK", 16, { 0.035f, 0.912f }, { 0.14f, 0.064f }, 14, ButtonVariant::Secondary);
    backBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        showScreen(MenuScreen::MAIN);
    };

    auto refreshBtn = makeButton(panel, "Refresh", font, "REFRESH", 15, { 0.19f, 0.912f }, { 0.13f, 0.064f }, 14, ButtonVariant::Secondary);
    refreshBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        refreshWorldsList();
        setWorldsStatus("Worlds list refreshed.", false);
    };
}

void GameUI::buildSettingsMenu() {
    settingsUI = engine.scene.interface->addChild<Container>("SettingsUI");

    auto panel = makePanel(settingsUI, "SettingsPanel", { 0.10f, 0.08f }, { 0.80f, 0.84f }, 10, Theme::PanelBg, Theme::Border, 1.0f);
    makePanel(panel, "AccentBar", { 0.0f, 0.0f }, { 1.0f, 0.006f }, 11, Theme::Accent);

    makeLabel(panel, "Title", font, "SETTINGS", 30, { 0.04f, 0.03f }, { 0.45f, 0.065f }, 12, Theme::TextPrimary);
    makeLabel(panel, "Subtitle", font, "Changes apply immediately and save to assets/data/settings.json", 14,
              { 0.04f, 0.095f }, { 0.70f, 0.035f }, 12, Theme::TextMuted);
    makePanel(panel, "HeaderDivider", { 0.04f, 0.145f }, { 0.92f, 0.002f }, 12, Theme::BorderSubtle);

    // Helper for slider rows
    auto addSliderRow = [&](const std::shared_ptr<Instance>& col, const std::string& id, const std::string& label,
                            float y, float minV, float maxV, float initV, float stepV,
                            std::shared_ptr<Slider>& outSlider, std::shared_ptr<Text>& outValText,
                            std::function<void(float)> onChanged) {
        makeLabel(col, id + "Lbl", font, label, 16, { 0.06f, y }, { 0.60f, 0.055f }, 13, Theme::TextPrimary);
        outValText = makeLabel(col, id + "Val", font, "", 15, { 0.66f, y }, { 0.28f, 0.055f }, 13, Theme::AccentText, 2, 3);
        outSlider = col->addChild<Slider>(id + "Slider", minV, maxV, initV, stepV);
        outSlider->position = { 0.06f, y + 0.06f };
        outSlider->size = { 0.88f, 0.05f };
        outSlider->zIndex = 14;
        outSlider->onChange = std::move(onChanged);
    };

    auto addToggleRow = [&](const std::shared_ptr<Instance>& col, const std::string& id, const std::string& label,
                            float y, bool initV, std::shared_ptr<Toggle>& outToggle,
                            std::function<void(bool)> onChanged) {
        makeLabel(col, id + "Lbl", font, label, 16, { 0.06f, y }, { 0.66f, 0.065f }, 13, Theme::TextPrimary);
        outToggle = col->addChild<Toggle>(id + "Toggle", font, initV);
        outToggle->position = { 0.72f, y + 0.005f };
        outToggle->size = { 0.22f, 0.055f };
        outToggle->zIndex = 14;
        outToggle->onChange = std::move(onChanged);
    };

    // Left column: Graphics
    auto gfxCard = makePanel(panel, "GraphicsCard", { 0.04f, 0.18f }, { 0.44f, 0.68f }, 11, Theme::CardBg, Theme::BorderSubtle, 1.0f);
    makeLabel(gfxCard, "Heading", font, "GRAPHICS", 13, { 0.06f, 0.04f }, { 0.88f, 0.04f }, 12, Theme::AccentText);

    addSliderRow(gfxCard, "ViewDist", "View Distance", 0.088f, 0.25f, 1.50f, engine.usrSettings.view_distance, 0.05f,
                 viewDistSlider, viewDistValueText, [this](float v) {
        engine.usrSettings.view_distance = v;
        applyAndFormatSettings();
    });

    addSliderRow(gfxCard, "Fov", "Field of View", 0.194f, 45.0f, 100.0f, engine.usrSettings.fov, 1.0f,
                 fovSlider, fovValueText, [this](float v) {
        engine.usrSettings.fov = v;
        applyAndFormatSettings();
    });

    addSliderRow(gfxCard, "Gamma", "Gamma", 0.300f, 0.60f, 2.20f, engine.usrSettings.gamma, 0.05f,
                 gammaSlider, gammaValueText, [this](float v) {
        engine.usrSettings.gamma = v;
        applyAndFormatSettings();
    });

    makeLabel(gfxCard, "ShadowsQualityLbl", font, "Shadows Quality", 15, { 0.06f, 0.420f }, { 0.56f, 0.062f }, 13, Theme::TextPrimary);
    shadowsQualityBtn = makeButton(gfxCard, "ShadowsQualityBtn", font, "MEDIUM", 14, { 0.62f, 0.421f }, { 0.32f, 0.058f }, 14, ButtonVariant::Secondary);
    shadowsQualityBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        engine.usrSettings.shadowsQuality = (engine.usrSettings.shadowsQuality + 1) % 4;
        applyAndFormatSettings();
    };

    makeLabel(gfxCard, "CloudsQualityLbl", font, "Clouds Quality", 15, { 0.06f, 0.498f }, { 0.56f, 0.062f }, 13, Theme::TextPrimary);
    cloudsQualityBtn = makeButton(gfxCard, "CloudsQualityBtn", font, "MEDIUM", 14, { 0.62f, 0.499f }, { 0.32f, 0.058f }, 14, ButtonVariant::Secondary);
    cloudsQualityBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        engine.usrSettings.cloudsQuality = (engine.usrSettings.cloudsQuality + 1) % 4;
        applyAndFormatSettings();
    };

    makeLabel(gfxCard, "GIQualityLbl", font, "Global Illumination", 15, { 0.06f, 0.576f }, { 0.56f, 0.062f }, 13, Theme::TextPrimary);
    giQualityBtn = makeButton(gfxCard, "GIQualityBtn", font, "LOW", 14, { 0.62f, 0.577f }, { 0.32f, 0.058f }, 14, ButtonVariant::Secondary);
    giQualityBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        engine.usrSettings.giQuality = (engine.usrSettings.giQuality + 1) % 4;
        applyAndFormatSettings();
    };

    makeLabel(gfxCard, "AntiAliasingLbl", font, "Anti-Aliasing Level", 15, { 0.06f, 0.654f }, { 0.56f, 0.062f }, 13, Theme::TextPrimary);
    antiAliasingBtn = makeButton(gfxCard, "AntiAliasingBtn", font, "LEVEL 2", 14, { 0.62f, 0.655f }, { 0.32f, 0.058f }, 14, ButtonVariant::Secondary);
    antiAliasingBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        engine.usrSettings.antiAliasingLevel = (engine.usrSettings.antiAliasingLevel % 3) + 1;
        applyAndFormatSettings();
    };

    addToggleRow(gfxCard, "VSync", "Vertical Sync (VSync)", 0.734f, engine.usrSettings.vsync, vsyncToggle, [this](bool v) {
        engine.usrSettings.vsync = v;
        applyAndFormatSettings();
    });

    makeLabel(gfxCard, "FpsLimitLbl", font, "Frame Rate Limit", 15, { 0.06f, 0.818f }, { 0.56f, 0.062f }, 13, Theme::TextPrimary);
    fpsLimitBtn = makeButton(gfxCard, "FpsLimitBtn", font, "60 FPS", 14, { 0.62f, 0.819f }, { 0.32f, 0.058f }, 14, ButtonVariant::Secondary);
    fpsLimitBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        static constexpr int kPresets[] = { 30, 60, 120, 144, 0 };
        int nextIdx = 0;
        for (int i = 0; i < 5; ++i) {
            if (engine.usrSettings.fpsLimit == kPresets[i]) {
                nextIdx = (i + 1) % 5;
                break;
            }
        }
        engine.usrSettings.fpsLimit = kPresets[nextIdx];
        applyAndFormatSettings();
    };

    // Right column: Controls & Debug
    auto ctrlCard = makePanel(panel, "ControlsCard", { 0.52f, 0.18f }, { 0.44f, 0.68f }, 11, Theme::CardBg, Theme::BorderSubtle, 1.0f);
    makeLabel(ctrlCard, "Heading", font, "CONTROLS & DEBUG", 13, { 0.06f, 0.04f }, { 0.88f, 0.04f }, 12, Theme::AccentText);

    addSliderRow(ctrlCard, "Sens", "Mouse Sensitivity", 0.10f, 0.05f, 2.00f, engine.usrSettings.mouse_sensivity, 0.05f,
                 sensSlider, sensValueText, [this](float v) {
        engine.usrSettings.mouse_sensivity = v;
        applyAndFormatSettings();
    });

    addToggleRow(ctrlCard, "InvertY", "Invert Y-Axis", 0.25f, engine.usrSettings.invert_y, invertYToggle, [this](bool v) {
        engine.usrSettings.invert_y = v;
        applyAndFormatSettings();
    });

    addToggleRow(ctrlCard, "FreeCam", "Free Camera in Debug (F5)", 0.345f, engine.usrSettings.freeCameraEnabled, freeCamToggle, [this](bool v) {
        engine.usrSettings.freeCameraEnabled = v;
        applyAndFormatSettings();
    });

    addToggleRow(ctrlCard, "Hierarchy", "Show Scene Hierarchy (F5)", 0.44f, engine.usrSettings.showHieararchy, hierarchyToggle, [this](bool v) {
        engine.usrSettings.showHieararchy = v;
        applyAndFormatSettings();
    });

    addToggleRow(ctrlCard, "Wireframe", "Wireframe Rendering (F5)", 0.535f, engine.usrSettings.wireframeRendering, wireframeToggle, [this](bool v) {
        engine.usrSettings.wireframeRendering = v;
        applyAndFormatSettings();
    });

    auto keysBox = makePanel(ctrlCard, "KeysBox", { 0.06f, 0.645f }, { 0.88f, 0.295f }, 12, Theme::InsetBg, Theme::BorderSubtle, 1.0f);
    makeLabel(keysBox, "KeysHeading", font, "KEYBINDS", 12, { 0.05f, 0.09f }, { 0.90f, 0.17f }, 13, Theme::AccentText);
    makeLabel(keysBox, "KeysCol1", font,
              "WASD        Move\nShift       Sprint\nCtrl        Crouch\nSpace       Jump", 13,
              { 0.05f, 0.29f }, { 0.44f, 0.63f }, 13, Theme::TextSecondary, 1, 1);
    makeLabel(keysBox, "KeysCol2", font,
              "R           Spawn Light\nZ           Unlock Cursor\nF5          Debug Overlay\nEsc         Pause / Back", 13,
              { 0.51f, 0.29f }, { 0.44f, 0.63f }, 13, Theme::TextSecondary, 1, 1);

    // Footer
    makePanel(panel, "FooterDivider", { 0.04f, 0.89f }, { 0.92f, 0.002f }, 12, Theme::BorderSubtle);

    auto resetBtn = makeButton(panel, "ResetDefaults", font, "RESET DEFAULTS", 15, { 0.04f, 0.912f }, { 0.20f, 0.064f }, 14, ButtonVariant::Secondary);
    resetBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        engine.usrSettings.resetDefaults();
        engine.applySettings();
        syncSettingsControls();
        if (settingsStatusText) {
            settingsStatusText->text->setString("Defaults restored (not yet saved).");
            settingsStatusText->text->setFillColor(Theme::AccentText);
        }
    };

    settingsStatusText = makeLabel(panel, "Status", font, "", 14, { 0.26f, 0.912f }, { 0.48f, 0.064f }, 13, Theme::TextOk, 3, 3);

    auto saveBackBtn = makeButton(panel, "SaveBack", font, "SAVE & BACK", 16, { 0.76f, 0.912f }, { 0.20f, 0.064f }, 14, ButtonVariant::Primary);
    saveBackBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        engine.usrSettings.save();
        showScreen(settingsReturnScreen);
    };
}

void GameUI::buildPauseMenu() {
    pauseUI = engine.scene.interface->addChild<Container>("PauseUI");

    makePanel(pauseUI, "Scrim", { 0.0f, 0.0f }, { 1.0f, 1.0f }, 9, Theme::PauseScrim);
    auto card = makePanel(pauseUI, "PauseCard", { 0.34f, 0.20f }, { 0.32f, 0.60f }, 10, Theme::PanelBg, Theme::Border, 1.0f);
    makePanel(card, "AccentBar", { 0.0f, 0.0f }, { 1.0f, 0.008f }, 11, Theme::Accent);

    makeLabel(card, "Title", font, "PAUSED", 32, { 0.10f, 0.08f }, { 0.80f, 0.10f }, 12, Theme::TextPrimary, 3, 3);
    pauseWorldText = makeLabel(card, "WorldName", font, "", 15, { 0.10f, 0.185f }, { 0.80f, 0.06f }, 12, Theme::AccentText, 3, 3);
    makePanel(card, "Divider", { 0.10f, 0.27f }, { 0.80f, 0.002f }, 12, Theme::BorderSubtle);

    auto resumeBtn = makeButton(card, "Resume", font, "RESUME", 18, { 0.10f, 0.33f }, { 0.80f, 0.12f }, 14, ButtonVariant::Primary);
    resumeBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        showScreen(MenuScreen::IN_GAME);
    };

    auto settingsBtn = makeButton(card, "Settings", font, "SETTINGS", 18, { 0.10f, 0.485f }, { 0.80f, 0.12f }, 14, ButtonVariant::Secondary);
    settingsBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        settingsReturnScreen = MenuScreen::PAUSE;
        syncSettingsControls();
        showScreen(MenuScreen::SETTINGS);
    };

    auto menuBtn = makeButton(card, "MainMenu", font, "SAVE & MAIN MENU", 17, { 0.10f, 0.64f }, { 0.80f, 0.12f }, 14, ButtonVariant::Secondary);
    menuBtn->onClick = [this](Engine&, std::shared_ptr<Button>&) {
        engine.returnToMenu(true);
        activeWorldDisplayName.clear();
        if (devUI) devUI->visible = false;
        showScreen(MenuScreen::MAIN);
    };

    auto exitBtn = makeButton(card, "ExitGame", font, "SAVE & EXIT", 17, { 0.10f, 0.795f }, { 0.80f, 0.12f }, 14, ButtonVariant::Danger);
    exitBtn->onClick = [](Engine& eng, std::shared_ptr<Button>&) {
        if (!eng.currentWorldPath.empty() && !eng.dimensions.empty()) {
            eng.worldManagment.save(eng.currentWorldPath, eng.dimensions);
        }
        eng.exit();
    };
}

void GameUI::buildDevHUD() {
    devUI = engine.scene.interface->addChild<Container>("DevUI");
    devUI->visible = false;

    auto card = makePanel(devUI, "DevCard", { 0.012f, 0.016f }, { 0.23f, 0.245f }, 20, sf::Color(14, 13, 22, 208), Theme::Border, 1.0f);
    makePanel(card, "Accent", { 0.0f, 0.0f }, { 0.015f, 1.0f }, 21, Theme::Accent);

    makeLabel(card, "Header", font, "DEBUG OVERLAY", 13, { 0.06f, 0.06f }, { 0.88f, 0.11f }, 22, Theme::AccentText);
    devFpsText = makeLabel(card, "FPS", font, "FPS: --", 14, { 0.06f, 0.20f }, { 0.88f, 0.12f }, 22, Theme::TextPrimary);
    devPosText = makeLabel(card, "Pos", font, "Pos: 0.0, 0.0, 0.0", 14, { 0.06f, 0.33f }, { 0.88f, 0.12f }, 22, Theme::TextPrimary);
    devChunksText = makeLabel(card, "Chunks", font, "Chunks: 0", 14, { 0.06f, 0.46f }, { 0.88f, 0.12f }, 22, Theme::TextSecondary);
    devLightsText = makeLabel(card, "Lights", font, "Lights: 0", 14, { 0.06f, 0.59f }, { 0.88f, 0.12f }, 22, Theme::TextSecondary);
    devPhysicsText = makeLabel(card, "Physics", font, "Physics: 0 active / 0 sleep", 14, { 0.06f, 0.72f }, { 0.88f, 0.12f }, 22, Theme::TextSecondary);
    devMemoryText = makeLabel(card, "Memory", font, "Mem: -- MB", 14, { 0.06f, 0.85f }, { 0.88f, 0.11f }, 22, Theme::TextMuted);
}

void GameUI::showScreen(MenuScreen screen) {
    currentScreen = screen;
    engine.scene.clearFocus();

    const bool hasWorld = (engine.getCharacter() != nullptr);
    const bool showBackdrop = !hasWorld && (screen == MenuScreen::MAIN || screen == MenuScreen::WORLDS || screen == MenuScreen::SETTINGS);
    const bool showPauseScrimUnderSettings = hasWorld && (screen == MenuScreen::SETTINGS);

    if (backgroundImage) backgroundImage->visible = showBackdrop;
    if (menuScrim) {
        menuScrim->visible = showBackdrop || showPauseScrimUnderSettings;
        menuScrim->shape->setFillColor(showPauseScrimUnderSettings ? Theme::PauseScrim : Theme::Scrim);
    }

    if (menuUI) menuUI->visible = (screen == MenuScreen::MAIN);
    if (worldsUI) worldsUI->visible = (screen == MenuScreen::WORLDS);
    if (settingsUI) settingsUI->visible = (screen == MenuScreen::SETTINGS);
    if (pauseUI) pauseUI->visible = (screen == MenuScreen::PAUSE);
    if (devUI) devUI->visible = (screen == MenuScreen::IN_GAME && engine.isDebuging());

    if (screen == MenuScreen::PAUSE && pauseWorldText) {
        pauseWorldText->text->setString(activeWorldDisplayName.empty() ? "Active World" : activeWorldDisplayName);
    }

    if (screen == MenuScreen::SETTINGS && settingsStatusText) {
        settingsStatusText->text->setString("");
    }

    if (screen == MenuScreen::IN_GAME) {
        engine.paused = false;
        engine.setMouseUnlocked(false);
        engine.setMouseCursorVisible(false);
    }
    else if (screen == MenuScreen::PAUSE || (screen == MenuScreen::SETTINGS && hasWorld)) {
        engine.paused = true;
        if (auto ch = engine.getCharacter()) ch->resetInput();
        engine.setMouseUnlocked(true);
        engine.setMouseCursorVisible(true);
    }
    else {
        engine.paused = false;
        engine.setMouseUnlocked(true);
        engine.setMouseCursorVisible(true);
    }
}

void GameUI::refreshWorldsList() {
    cachedWorlds = engine.worldManagment.listWorlds("assets/data/worlds");
    deleteArmed = false;
    if (deleteWorldBtn) deleteWorldBtn->text->setString("DELETE");

    if (!engine.selectedWorld.empty()) {
        bool stillExists = false;
        for (const auto& w : cachedWorlds) {
            if (w.id == engine.selectedWorld) {
                stillExists = true;
                break;
            }
        }
        if (!stillExists) {
            engine.selectedWorld.clear();
        }
    }

    if (engine.selectedWorld.empty() && !cachedWorlds.empty()) {
        engine.selectedWorld = cachedWorlds.front().id;
    }

    const int totalPages = std::max(1, static_cast<int>((cachedWorlds.size() + kWorldsPerPage - 1) / kWorldsPerPage));
    worldsPage = std::clamp(worldsPage, 0, totalPages - 1);

    if (worldsCountText) {
        const size_t n = cachedWorlds.size();
        worldsCountText->text->setString(std::to_string(n) + (n == 1 ? " saved world" : " saved worlds"));
    }

    rebuildWorldsPage();
    updateSelectedWorldCard();
}

void GameUI::rebuildWorldsPage() {
    if (!worldsListContainer) return;
    worldsListContainer->removeAll();

    const int totalPages = std::max(1, static_cast<int>((cachedWorlds.size() + kWorldsPerPage - 1) / kWorldsPerPage));
    if (worldsPageText) {
        worldsPageText->text->setString("Page " + std::to_string(worldsPage + 1) + " / " + std::to_string(totalPages));
    }
    if (worldsPrevBtn) worldsPrevBtn->enabled = (worldsPage > 0);
    if (worldsNextBtn) worldsNextBtn->enabled = (worldsPage + 1 < totalPages);

    if (cachedWorlds.empty()) {
        makeLabel(worldsListContainer, "EmptyMsg", font, "No saved worlds found.\nCreate one on the right to begin.", 17,
                  { 0.08f, 0.30f }, { 0.84f, 0.35f }, 13, Theme::TextMuted, 3, 3);
        return;
    }

    const size_t startIdx = static_cast<size_t>(worldsPage * kWorldsPerPage);
    const size_t endIdx = std::min(cachedWorlds.size(), startIdx + static_cast<size_t>(kWorldsPerPage));

    const float padX = 0.025f;
    const float startY = 0.03f;
    const float rowH = 0.142f;
    const float gapY = 0.017f;

    for (size_t i = startIdx; i < endIdx; ++i) {
        const WorldInfo info = cachedWorlds[i];
        const float y = startY + static_cast<float>(i - startIdx) * (rowH + gapY);

        std::string rowLabel = info.name + "   |   Seed " + std::to_string(info.seed) + "   [v" + std::to_string(info.version) + "]";
        auto rowBtn = makeButton(worldsListContainer, info.id, font, rowLabel, 15,
                                 { padX, y }, { 1.0f - padX * 2.0f, rowH }, 14, ButtonVariant::Row, 1, 16.0f);
        rowBtn->alignmentY = 1;
        rowBtn->paddingY = 6.0f;
        rowBtn->selected = (info.id == engine.selectedWorld);
        rowBtn->shape->setOutlineThickness(rowBtn->selected ? 1.5f : 1.0f);

        std::string timeSub = "Last Played: " + formatTimestamp(info.lastPlayedAt) +
                              "   |   Last Created: " + formatTimestamp(info.createdAt);
        makeLabel(rowBtn, info.id + "_Times", font, timeSub, 11,
                  { 0.0f, 0.54f }, { 1.0f, 0.42f }, 15, Theme::TextMuted, 1, 3, 16.0f);

        rowBtn->onClick = [this, id = info.id](Engine&, std::shared_ptr<Button>&) {
            engine.selectedWorld = id;
            deleteArmed = false;
            if (deleteWorldBtn) deleteWorldBtn->text->setString("DELETE");
            setWorldsStatus("", false);
            for (const auto& child : worldsListContainer->children) {
                if (auto b = std::dynamic_pointer_cast<Button>(child)) {
                    b->selected = (b->name == id);
                    b->shape->setOutlineThickness(b->selected ? 1.5f : 1.0f);
                }
            }
            updateSelectedWorldCard();
        };
    }
}

void GameUI::updateSelectedWorldCard() {
    const WorldInfo* selected = nullptr;
    for (const auto& w : cachedWorlds) {
        if (w.id == engine.selectedWorld) {
            selected = &w;
            break;
        }
    }

    if (!selected) {
        if (selectedWorldNameText) selectedWorldNameText->text->setString("None selected");
        if (selectedWorldMetaText) selectedWorldMetaText->text->setString("Choose a world from the list\nor create a new one below.");
        if (playSelectedBtn) playSelectedBtn->enabled = false;
        if (deleteWorldBtn) deleteWorldBtn->enabled = false;
        return;
    }

    if (selectedWorldNameText) selectedWorldNameText->text->setString(selected->name);
    if (selectedWorldMetaText) {
        std::ostringstream meta;
        meta << "Seed: " << selected->seed << "  |  v" << selected->version << (selected->version >= 2 ? " (Chunked)" : " (Legacy)") << "\n"
             << "Last Played: " << formatTimestamp(selected->lastPlayedAt) << "\n"
             << "Last Created: " << formatTimestamp(selected->createdAt) << "\n"
             << "File: " << selected->id << ".json";
        selectedWorldMetaText->text->setString(meta.str());
    }
    if (playSelectedBtn) playSelectedBtn->enabled = true;
    if (deleteWorldBtn) deleteWorldBtn->enabled = true;
}

void GameUI::launchSelectedWorld() {
    if (engine.selectedWorld.empty()) return;

    std::string filepath;
    std::string displayName = engine.selectedWorld;
    for (const auto& w : cachedWorlds) {
        if (w.id == engine.selectedWorld) {
            filepath = w.path;
            displayName = w.name;
            break;
        }
    }
    if (filepath.empty()) {
        filepath = "assets/data/worlds/" + engine.selectedWorld + ".json";
    }

    if (engine.loadWorld(filepath)) {
        engine.spawnCharacter();
        activeWorldDisplayName = displayName;
        setWorldsStatus("", false);
        showScreen(MenuScreen::IN_GAME);
    }
    else {
        setWorldsStatus("Failed to load world file.", true);
    }
}

void GameUI::createWorldFromInputs() {
    std::string displayName = newWorldNameInput ? trimWhitespace(newWorldNameInput->value) : "";
    if (displayName.empty()) {
        displayName = "New World";
    }

    int seed = 0;
    std::string seedStr = newWorldSeedInput ? trimWhitespace(newWorldSeedInput->value) : "";
    if (!seedStr.empty() && seedStr != "-") {
        try {
            long long parsed = std::stoll(seedStr);
            seed = static_cast<int>(parsed & 0x7FFFFFFFLL);
        }
        catch (...) {
            setWorldsStatus("Invalid seed number.", true);
            return;
        }
    }
    else {
        std::random_device rd;
        const auto nowTicks = static_cast<uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count()
        );
        std::seed_seq seq{
            rd(),
            rd(),
            static_cast<unsigned int>(nowTicks & 0xFFFFFFFFULL),
            static_cast<unsigned int>((nowTicks >> 32) & 0xFFFFFFFFULL)
        };
        std::mt19937 gen(seq);
        std::uniform_int_distribution<int> dist(1, 2147483646);
        seed = dist(gen);
    }

    const std::string baseDir = "assets/data/worlds/";
    const std::string slug = sanitizeWorldFilename(displayName);
    std::string candidateId = slug;
    std::string filename = baseDir + candidateId + ".json";
    int counter = 1;
    std::error_code ec;
    while (std::filesystem::exists(filename, ec)) {
        candidateId = slug + "_" + std::to_string(counter++);
        filename = baseDir + candidateId + ".json";
    }

    if (!engine.worldManagment.createNewWorld(filename, displayName, seed)) {
        setWorldsStatus("Failed to create world file.", true);
        return;
    }

    engine.selectedWorld = candidateId;
    if (newWorldNameInput) newWorldNameInput->setValue("");
    if (newWorldSeedInput) newWorldSeedInput->setValue("");
    refreshWorldsList();

    for (size_t i = 0; i < cachedWorlds.size(); ++i) {
        if (cachedWorlds[i].id == candidateId) {
            worldsPage = static_cast<int>(i / kWorldsPerPage);
            rebuildWorldsPage();
            break;
        }
    }
    setWorldsStatus("Created \"" + displayName + "\".", false);
}

void GameUI::setWorldsStatus(const std::string& msg, bool isError) {
    if (!worldsStatusText) return;
    worldsStatusText->text->setString(msg);
    worldsStatusText->text->setFillColor(isError ? Theme::TextError : Theme::TextOk);
}

void GameUI::applyAndFormatSettings() {
    engine.applySettings();
    const auto& s = engine.usrSettings;

    if (viewDistValueText) viewDistValueText->text->setString(std::to_string(static_cast<int>(std::round(s.view_distance * 100.0f))) + "%");
    if (fovValueText) fovValueText->text->setString(std::to_string(static_cast<int>(std::round(s.fov))) + " deg");
    if (gammaValueText) gammaValueText->text->setString(formatFloat(s.gamma, 2));
    if (sensValueText) sensValueText->text->setString(formatFloat(s.mouse_sensivity, 2));
    if (shadowsQualityBtn) {
        shadowsQualityBtn->text->setString(formatQualityLevel(s.shadowsQuality));
    }
    if (cloudsQualityBtn) {
        cloudsQualityBtn->text->setString(formatQualityLevel(s.cloudsQuality));
    }
    if (giQualityBtn) {
        giQualityBtn->text->setString(formatQualityLevel(s.giQuality));
    }
    if (antiAliasingBtn) {
        antiAliasingBtn->text->setString("LEVEL " + std::to_string(std::clamp(s.antiAliasingLevel, 1, 3)));
    }
    if (fpsLimitBtn) {
        fpsLimitBtn->text->setString(formatFpsLimit(s.fpsLimit, s.vsync));
        fpsLimitBtn->enabled = !s.vsync;
    }
}

void GameUI::syncSettingsControls() {
    const auto& s = engine.usrSettings;
    if (viewDistSlider) viewDistSlider->setValue(s.view_distance, false);
    if (fovSlider) fovSlider->setValue(s.fov, false);
    if (gammaSlider) gammaSlider->setValue(s.gamma, false);
    if (vsyncToggle) vsyncToggle->setChecked(s.vsync, false);
    if (sensSlider) sensSlider->setValue(s.mouse_sensivity, false);
    if (invertYToggle) invertYToggle->setChecked(s.invert_y, false);
    if (freeCamToggle) freeCamToggle->setChecked(s.freeCameraEnabled, false);
    if (hierarchyToggle) hierarchyToggle->setChecked(s.showHieararchy, false);
    if (wireframeToggle) wireframeToggle->setChecked(s.wireframeRendering, false);
    applyAndFormatSettings();
}

void GameUI::handleEscape() {
    switch (currentScreen) {
    case MenuScreen::IN_GAME:
        showScreen(MenuScreen::PAUSE);
        break;
    case MenuScreen::PAUSE:
        showScreen(MenuScreen::IN_GAME);
        break;
    case MenuScreen::WORLDS:
        showScreen(MenuScreen::MAIN);
        break;
    case MenuScreen::SETTINGS:
        engine.usrSettings.save();
        showScreen(settingsReturnScreen);
        break;
    case MenuScreen::MAIN:
        break;
    }
}

void GameUI::toggleDebug() {
    if (currentScreen != MenuScreen::IN_GAME) return;
    engine.setDebugMode(!engine.isDebuging());
    if (devUI) devUI->visible = engine.isDebuging();
    if (auto cam = engine.getMainCamera()) {
        cam->cameraType = (engine.isDebuging() && engine.usrSettings.freeCameraEnabled)
            ? CameraType::FREECAM
            : CameraType::FIRST_PERSON;
    }
}

void GameUI::toggleMouseUnlock() {
    if (currentScreen != MenuScreen::IN_GAME) return;
    const bool unlock = !engine.isMouseUnlocked();
    engine.setMouseUnlocked(unlock);
    engine.setMouseCursorVisible(unlock);
}

void GameUI::update(float deltaTime) {
    const float safeDt = std::max(deltaTime, 1e-5f);
    const float instFps = 1.0f / safeDt;
    smoothedFps = smoothedFps * 0.9f + instFps * 0.1f;

    if (!devUI || !devUI->visible) return;
    hudUpdateAccum += safeDt;
    if (hudUpdateAccum < 0.15f) return;
    hudUpdateAccum = 0.0f;

    if (devFpsText) {
        std::ostringstream oss;
        oss << "FPS: " << static_cast<int>(std::round(smoothedFps))
            << " (" << formatFloat(safeDt * 1000.0f, 1) << " ms)";
        devFpsText->text->setString(oss.str());
    }

    if (devPosText && engine.getMainCamera()) {
        const Vector3& p = engine.getMainCamera()->position;
        std::ostringstream oss;
        oss << "Pos: " << formatFloat(p.x, 1) << ", " << formatFloat(p.y, 1) << ", " << formatFloat(p.z, 1);
        devPosText->text->setString(oss.str());
    }

    if (devChunksText && engine.currentDimension && engine.currentDimension->chunkManager) {
        devChunksText->text->setString("Chunks: " + std::to_string(engine.currentDimension->chunkManager->getVisibleChunks().size()));
    }

    if (devLightsText) {
        devLightsText->text->setString("Lights: " + std::to_string(engine.getRenderer().getActiveLightCount()) +
                                       " / " + std::to_string(LightManager::MAX_GPU_LIGHTS));
    }

    if (devPhysicsText && engine.currentDimension && engine.currentDimension->physics) {
        const auto* phys = engine.currentDimension->physics;
        devPhysicsText->text->setString(
            "Physics: " + std::to_string(phys->getActiveBodyCount()) + " active / " +
            std::to_string(phys->getSleepingBodyCount()) + " sleep"
        );
    }

    if (devMemoryText) {
        const size_t memMB = engine.getMemoryUsageBytes() / (1024 * 1024);
        const size_t stackKB = engine.getAvailableStackSpace() / 1024;
        devMemoryText->text->setString("Mem: " + std::to_string(memMB) + " MB  |  Stack: " + std::to_string(stackKB) + " KB");
    }
}
