#ifndef GAME_UI_HPP
#define GAME_UI_HPP

#include "engine.hpp"
#include "UIWidgets.hpp"
#include <memory>
#include <string>
#include <vector>

enum class MenuScreen {
    MAIN,
    WORLDS,
    SETTINGS,
    PAUSE,
    IN_GAME
};

class GameUI {
public:
    GameUI(Engine& engine, const sf::Font& font);
    ~GameUI() = default;

    GameUI(const GameUI&) = delete;
    GameUI& operator=(const GameUI&) = delete;

    void init();
    void showScreen(MenuScreen screen);
    MenuScreen getCurrentScreen() const { return currentScreen; }

    void refreshWorldsList();
    void syncSettingsControls();
    void handleEscape();
    void toggleDebug();
    void toggleMouseUnlock();
    void update(float deltaTime);

private:
    Engine& engine;
    const sf::Font& font;

    MenuScreen currentScreen = MenuScreen::MAIN;
    MenuScreen settingsReturnScreen = MenuScreen::MAIN;

    // Shared backdrop
    std::shared_ptr<Image> backgroundImage;
    std::shared_ptr<Frame> menuScrim;

    // Screen root containers
    std::shared_ptr<Container> menuUI;
    std::shared_ptr<Container> worldsUI;
    std::shared_ptr<Container> settingsUI;
    std::shared_ptr<Container> pauseUI;
    std::shared_ptr<Container> devUI;

    // Worlds screen state & widgets
    std::shared_ptr<Frame> worldsListContainer;
    std::shared_ptr<Text> worldsCountText;
    std::shared_ptr<Text> worldsPageText;
    std::shared_ptr<Button> worldsPrevBtn;
    std::shared_ptr<Button> worldsNextBtn;
    std::shared_ptr<Text> selectedWorldNameText;
    std::shared_ptr<Text> selectedWorldMetaText;
    std::shared_ptr<Button> playSelectedBtn;
    std::shared_ptr<Button> deleteWorldBtn;
    std::shared_ptr<TextInput> newWorldNameInput;
    std::shared_ptr<TextInput> newWorldSeedInput;
    std::shared_ptr<Text> worldsStatusText;
    std::vector<WorldInfo> cachedWorlds;
    int worldsPage = 0;
    static constexpr int kWorldsPerPage = 6;
    bool deleteArmed = false;
    std::string activeWorldDisplayName;

    // Settings screen widgets
    std::shared_ptr<Slider> viewDistSlider;
    std::shared_ptr<Text> viewDistValueText;
    std::shared_ptr<Slider> fovSlider;
    std::shared_ptr<Text> fovValueText;
    std::shared_ptr<Slider> gammaSlider;
    std::shared_ptr<Text> gammaValueText;
    std::shared_ptr<Button> shadowsQualityBtn;
    std::shared_ptr<Toggle> vsyncToggle;
    std::shared_ptr<Button> cloudsQualityBtn;
    std::shared_ptr<Button> giQualityBtn;
    std::shared_ptr<Button> antiAliasingBtn;
    std::shared_ptr<Button> fpsLimitBtn;
    std::shared_ptr<Slider> sensSlider;
    std::shared_ptr<Text> sensValueText;
    std::shared_ptr<Toggle> invertYToggle;
    std::shared_ptr<Toggle> freeCamToggle;
    std::shared_ptr<Toggle> hierarchyToggle;
    std::shared_ptr<Toggle> wireframeToggle;
    std::shared_ptr<Text> settingsStatusText;

    // Pause screen widgets
    std::shared_ptr<Text> pauseWorldText;

    // Dev HUD widgets
    std::shared_ptr<Text> devFpsText;
    std::shared_ptr<Text> devPosText;
    std::shared_ptr<Text> devChunksText;
    std::shared_ptr<Text> devLightsText;
    std::shared_ptr<Text> devPhysicsText;
    std::shared_ptr<Text> devMemoryText;
    float smoothedFps = 60.0f;
    float hudUpdateAccum = 0.0f;

    void buildBackdrop();
    void buildMainMenu();
    void buildWorldsMenu();
    void buildSettingsMenu();
    void buildPauseMenu();
    void buildDevHUD();

    void rebuildWorldsPage();
    void updateSelectedWorldCard();
    void launchSelectedWorld();
    void createWorldFromInputs();
    void setWorldsStatus(const std::string& msg, bool isError);
    void applyAndFormatSettings();
};

#endif
