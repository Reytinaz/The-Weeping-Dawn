#ifndef ENGINE_H
#define ENGINE_H

#include "physics.hpp"
#include "sceneManager.hpp"
#include "renderer.hpp"
#include "worldManager.hpp"
#include "dimensionManager.hpp"
#include "audioManager.hpp"
#include "settings.hpp"
#include <functional>
#include <thread>
#include <map>
#include <memory>

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include "windows.h"
	#include "commctrl.h"
	#include "psapi.h"
#endif

struct keyBindData {
	sf::Keyboard::Key key;
	std::function<void(Engine&)> func;
};

class GameUI;

class Engine {
private:
	sf::RenderWindow* window = nullptr;
	sf::VideoMode vidMode;
	sf::ContextSettings contSettings;
	sf::Vector2i mousePos;
	sf::Vector2f mouseWorldPos;
	Renderer* renderer = nullptr;

	#ifdef _WIN32
		static LRESULT CALLBACK SubclassProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
		static const UINT_PTR SubclassId = 1;
	#endif

	bool inWindow = false;
	bool mouseUnlocked = true;
	bool mouseLookInitialized = false;
	bool debugEnabled = false;

	std::vector<keyBindData> keyBinds;
	std::shared_ptr<Character> character;
	std::vector<std::thread> threads;
	sf::Clock clock;
	float deltaTime = 1.0f / 60.0f;
	int currentSeed = 12345;
	std::unordered_map<std::string, std::shared_ptr<Object3D>> modelCache;
	std::unique_ptr<ChunkManager> ownedChunkManager;
	std::unique_ptr<Physics> ownedPhysics;
	std::unique_ptr<AudioManager> ownedAudioManager;
	sf::Font uiFont;
	std::unique_ptr<GameUI> ownedUI;

	void initVariables();
	void initWindow();
	void initOpenGL() const;
	void initUI();
	void prepareObject3D(std::shared_ptr<Object3D> obj);
	void updateCameraAndLook();

public:
	Engine();
	~Engine();

	Engine(const Engine&) = delete;
	Engine& operator=(const Engine&) = delete;

	std::string username;
	userSettings usrSettings;
	SceneManager scene;
	WorldManager worldManagment;
	std::map<std::string, std::shared_ptr<Dimension>> dimensions;
	std::shared_ptr<Dimension> currentDimension;
	std::string currentWorldPath = "";
	std::vector<std::shared_ptr<Object3D>> globalIgnoreList;
	std::string selectedWorld = "";

	bool inMenu = true;
	bool paused = false;

	void update();
	void render();
	void logic();

	std::filesystem::path getExecutablePath();

	void bindKey(const sf::Keyboard::Key&, const std::function<void(Engine& engine)>& func);
	void unbindKey(const sf::Keyboard::Key&);

	sf::Font loadFont(const std::string&);
	sf::Texture createTexture(const std::string&);
	void createThread(const std::function<void(Engine& engine)>& func);
	void setCharacter(std::shared_ptr<Character> character);
	void setCharacter();
	std::shared_ptr<Character> getCharacter() const { return character; }

	void setMouseCursorGrabbed(bool value);
	void setMouseUnlocked(bool value);
	bool isMouseUnlocked() const { return mouseUnlocked; }
	void setMouseCursorVisible(bool value);
	void applySettings();
	void returnToMenu(bool saveCurrentWorld = true);

	void registerInstance(std::shared_ptr<Instance> instance, bool save = true);
	void unregisterInstance(std::shared_ptr<Instance> instance);
	void pushObj3D(std::shared_ptr<Object3D> obj, bool save = true);
	void renderHierarchy();
	bool loadWorld(const std::string& filename);
	void clearWorld();
	void clearDimension(const Dimension& dimension);
	void loadDimension(const std::string& name, unsigned int seed, std::shared_ptr<PerlinNoise> perlinNoise, ChunkManager& cm);
	void spawnCharacter();
	void saveToChunk(std::shared_ptr<Instance> obj);
	std::map<std::string, std::string> getWorldsList() const;
	std::shared_ptr<Object3D> getModel(const std::string& path);

	size_t getAvailableStackSpace();
	size_t getMemoryUsageBytes() const;
	const float getDeltaTime() const;
	sf::Vector2u getWindowSize() const;
	std::shared_ptr<Camera>& getMainCamera();
	Renderer& getRenderer();
	AudioManager& getAudioManager();
	ParticleSystem& getParticleSystem();
	GameUI* getUI() const { return ownedUI.get(); }
	const sf::Font& getUIFont() const { return uiFont; }
	bool isInGame() const;
	const bool isRunning() const;
	const bool isDebuging() const;
	float degToRad(float degrees) const;
	float radToDeg(float radians) const;
	void setDebugMode(bool b);
	void exit();
};

#endif