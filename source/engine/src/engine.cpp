#include "targetArch.hpp"
#include "engine.hpp"
#include "gameUI.hpp"
#include "glad.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#ifdef _WIN32
	#include <basetsd.h>
	#include <processthreadsapi.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifdef _WIN32
	LRESULT CALLBACK Engine::SubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
		UINT_PTR subclassId, DWORD_PTR refData) {
		Engine* engine = reinterpret_cast<Engine*>(refData);
		switch (msg) {
		case WM_SYSCOMMAND:
			if (wParam == SC_RESTORE || wParam == SC_MINIMIZE)
				return 0;
			break;
		case WM_NCLBUTTONDOWN:
			if (wParam == HTCAPTION)
				return 0;
			break;
		case WM_SIZING:
			return TRUE;
		case WM_CLOSE:
			if (engine && engine->window) engine->window->close();
			return 0;
		}
		return DefSubclassProc(hwnd, msg, wParam, lParam);
	}
#endif

static void renderBoundingBox(const std::shared_ptr<Object3D>& obj, const Camera& camera) {
	if (!obj) return;

	Matrix4 view = camera.getViewMatrix();
	Matrix4 proj = camera.getProjectionMatrix();
	Matrix4 transform = obj->getTransform();

	// Match Physics::extractOBB (colliders follow Object3D::scale; modelScale is visual-only).
	const Vector3 bMin(-0.5f, -0.5f, -0.5f);
	const Vector3 bMax(0.5f, 0.5f, 0.5f);

	Vector3 localCorners[8] = {
		Vector3(bMin.x, bMin.y, bMin.z),
		Vector3(bMax.x, bMin.y, bMin.z),
		Vector3(bMax.x, bMin.y, bMax.z),
		Vector3(bMin.x, bMin.y, bMax.z),
		Vector3(bMin.x, bMax.y, bMin.z),
		Vector3(bMax.x, bMax.y, bMin.z),
		Vector3(bMax.x, bMax.y, bMax.z),
		Vector3(bMin.x, bMax.y, bMax.z)
	};

	Vector3 worldCorners[8];
	for (int i = 0; i < 8; ++i) {
		worldCorners[i] = transform * localCorners[i];
	}

	static constexpr int edges[12][2] = {
		{0,1}, {1,2}, {2,3}, {3,0},
		{4,5}, {5,6}, {6,7}, {7,4},
		{0,4}, {1,5}, {2,6}, {3,7}
	};

	GLboolean depthTestEnabled = GL_TRUE;
	glGetBooleanv(GL_DEPTH_TEST, &depthTestEnabled);
	GLint prevProgram = 0;
	glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);

	glUseProgram(0);
	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadMatrixf(proj.ptr());

	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadMatrixf(view.ptr());

	glDisable(GL_DEPTH_TEST);

	glBegin(GL_LINES);
	if (obj->isStatic) glColor3f(0.35f, 0.75f, 1.0f);
	else if (obj->isSleeping) glColor3f(0.45f, 0.95f, 0.55f);
	else glColor3f(1.0f, 0.35f, 0.25f);
	for (const auto& edge : edges) {
		glVertex3f(worldCorners[edge[0]].x, worldCorners[edge[0]].y, worldCorners[edge[0]].z);
		glVertex3f(worldCorners[edge[1]].x, worldCorners[edge[1]].y, worldCorners[edge[1]].z);
	}
	glEnd();

	glPointSize(5.0f);
	glBegin(GL_POINTS);
	glColor3f(1.0f, 0.9f, 0.25f);
	Vector3 centerFromMatrix = transform * Vector3(0.0f, 0.0f, 0.0f);
	glVertex3f(centerFromMatrix.x, centerFromMatrix.y, centerFromMatrix.z);
	glEnd();

	if (depthTestEnabled) glEnable(GL_DEPTH_TEST);
	else glDisable(GL_DEPTH_TEST);

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);

	if (prevProgram) glUseProgram(static_cast<GLuint>(prevProgram));
}

void Engine::initVariables() {
	std::error_code ec;
	std::filesystem::current_path(getExecutablePath(), ec);

	window = nullptr;
	contSettings.depthBits = 24;
	contSettings.sRgbCapable = false;
	contSettings.stencilBits = 8;
	contSettings.antiAliasingLevel = 2;
	contSettings.majorVersion = 3;
	contSettings.minorVersion = 3;

	usrSettings.resetDefaults();
	usrSettings.load();

	const auto desktop = sf::VideoMode::getDesktopMode();
	renderer = new Renderer(static_cast<int>(desktop.size.x), static_cast<int>(desktop.size.y));
	renderer->camera = std::make_shared<Camera>();
}

void Engine::initWindow() {
	sf::Vector2u winSize;

	#ifdef _WIN32
		RECT workArea{};
		SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);
		winSize = sf::Vector2u(
			static_cast<unsigned int>(std::max<LONG>(640, workArea.right - workArea.left)),
			static_cast<unsigned int>(std::max<LONG>(480, workArea.bottom - workArea.top))
		);
	#else
		winSize = sf::VideoMode::getDesktopMode().size;
	#endif

	window = new sf::RenderWindow(sf::VideoMode(winSize), "The Weeping Dawn",
		sf::Style::Default,
		sf::State::Windowed,
		contSettings);

	if (!window->setActive(true)) {
		std::cout << "Failed to activate the Window" << std::endl;
	}

	#ifdef _WIN32
		HWND hwnd = window->getNativeHandle();
		LONG style = GetWindowLong(hwnd, GWL_STYLE);
		style &= ~(WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
		SetWindowLong(hwnd, GWL_STYLE, style);

		SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
			SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

		HMENU sysMenu = GetSystemMenu(hwnd, FALSE);
		RemoveMenu(sysMenu, SC_MAXIMIZE, MF_BYCOMMAND);
		SetWindowSubclass(hwnd, SubclassProc, SubclassId, reinterpret_cast<DWORD_PTR>(this));

		int clientW = workArea.right - workArea.left;
		int clientH = workArea.bottom - workArea.top;

		RECT rc = { 0, 0, clientW, clientH };
		AdjustWindowRect(&rc, style, FALSE);
		int fullW = rc.right - rc.left;
		int fullH = rc.bottom - rc.top;
		int posX = workArea.left + rc.left;
		int posY = workArea.top + rc.top;

		SetWindowPos(hwnd, HWND_TOP, posX, posY, fullW, fullH, SWP_NOZORDER);
		RECT clientRect;
		GetClientRect(hwnd, &clientRect);
		sf::Vector2u actualSize(
			static_cast<unsigned int>(std::max<LONG>(1, clientRect.right - clientRect.left)),
			static_cast<unsigned int>(std::max<LONG>(1, clientRect.bottom - clientRect.top))
		);
		window->setSize(actualSize);
		window->setView(sf::View(sf::FloatRect(sf::Vector2f(0.f, 0.f), static_cast<sf::Vector2f>(actualSize))));
	#endif
}

void Engine::initOpenGL() const {
	std::cout << "=== GLAD INIT ===" << std::endl;
	if (!window->setActive(true)) {
		std::cout << "Failed to activate OpenGL context!" << std::endl;
	}
	if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(sf::Context::getFunction))) {
		std::cout << "GLAD initialization FAILED!" << std::endl;
		return;
	}
	std::cout << "GLAD initialized successfully" << std::endl;
	const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
	std::cout << "OpenGL Version: " << (version ? version : "NULL") << std::endl;
	if (!renderer->init()) {
		std::cerr << "Failed to initialize renderer" << std::endl;
	}
}

void Engine::initUI() {
	uiFont = loadFont("assets/fonts/tuffy.ttf");
	ownedUI = std::make_unique<GameUI>(*this, uiFont);
	ownedUI->init();

	bindKey(sf::Keyboard::Key::F5, [](Engine& eng) {
		if (eng.ownedUI) eng.ownedUI->toggleDebug();
	});
	bindKey(sf::Keyboard::Key::Z, [](Engine& eng) {
		if (eng.ownedUI) eng.ownedUI->toggleMouseUnlock();
	});
	bindKey(sf::Keyboard::Key::Escape, [](Engine& eng) {
		if (eng.ownedUI) eng.ownedUI->handleEscape();
	});
}

Engine::Engine() {
	initVariables();
	initWindow();
	initOpenGL();
	applySettings();
	initUI();
}

Engine::~Engine() {
	if (ownedChunkManager) {
		ownedChunkManager->shutdown();
	}
	worldManagment.flushPendingSaves();
	for (auto& t : threads) {
		if (t.joinable()) t.join();
	}
	ownedUI.reset();
	if (scene.workspace) {
		scene.workspace->removeAll();
	}
	if (scene.interface) {
		scene.interface->removeAll();
	}
	character.reset();
	if (currentDimension) {
		currentDimension->chunkManager = nullptr;
		currentDimension->physics = nullptr;
	}
	dimensions.clear();
	currentDimension.reset();
	ownedChunkManager.reset();
	ownedPhysics.reset();
	modelCache.clear();
	delete renderer;
	renderer = nullptr;
	uiFont = sf::Font{};
	#ifdef _WIN32
		if (window) {
			HWND hwnd = window->getNativeHandle();
			RemoveWindowSubclass(hwnd, SubclassProc, SubclassId);
			delete window;
		}
	#else
		delete window;
	#endif
	window = nullptr;
}

void Engine::applySettings() {
	usrSettings.clamp();
	if (window) {
		window->setVerticalSyncEnabled(usrSettings.vsync);
		window->setFramerateLimit(usrSettings.vsync ? 0u : static_cast<unsigned int>(usrSettings.fpsLimit));
		const sf::Vector2u sz = window->getSize();
		if (renderer && sz.x > 0 && sz.y > 0) {
			renderer->setSize(static_cast<int>(sz.x), static_cast<int>(sz.y));
		}
	}
	if (renderer) {
		renderer->setShadowsQuality(usrSettings.shadowsQuality);
		if (renderer->camera) {
			renderer->camera->fov = degToRad(usrSettings.fov);
			if (debugEnabled && usrSettings.freeCameraEnabled) {
				renderer->camera->cameraType = CameraType::FREECAM;
			}
			else if (renderer->camera->cameraType == CameraType::FREECAM && !usrSettings.freeCameraEnabled) {
				renderer->camera->cameraType = CameraType::FIRST_PERSON;
			}
		}
	}
	if (currentDimension && currentDimension->skybox) {
		currentDimension->skybox->cloudQuality = usrSettings.cloudsQuality;
	}
	for (auto& [dimName, dim] : dimensions) {
		(void)dimName;
		if (dim && dim->skybox) {
			dim->skybox->cloudQuality = usrSettings.cloudsQuality;
		}
	}
}

void Engine::returnToMenu(bool saveCurrentWorld) {
	if (saveCurrentWorld && !currentWorldPath.empty() && !dimensions.empty()) {
		worldManagment.save(currentWorldPath, dimensions);
	}
	worldManagment.flushPendingSaves();
	clearWorld();
	if (ownedChunkManager) {
		ownedChunkManager->shutdown();
	}
	if (currentDimension) {
		currentDimension->chunkManager = nullptr;
		currentDimension->physics = nullptr;
	}
	currentDimension.reset();
	if (renderer) {
		renderer->setChunkManager(nullptr);
		renderer->setCurrentDimension(nullptr);
		if (renderer->camera) {
			renderer->camera->cameraType = CameraType::FIRST_PERSON;
		}
	}
	ownedChunkManager.reset();
	ownedPhysics.reset();
	dimensions.clear();
	currentWorldPath.clear();
	worldManagment.clearCache();

	paused = false;
	inMenu = true;
	debugEnabled = false;
	setMouseUnlocked(true);
	setMouseCursorVisible(true);
	setMouseCursorGrabbed(false);
}

void Engine::update() {
	if (!window || !renderer) return;
	mousePos = sf::Mouse::getPosition(*window);
	mouseWorldPos = window->mapPixelToCoords(mousePos);
	deltaTime = std::clamp(clock.restart().asSeconds(), 1e-5f, 0.1f);
	inWindow = window->hasFocus();

	if (currentDimension && currentDimension->chunkManager) {
		currentDimension->chunkManager->update(renderer->camera->position, usrSettings.view_distance);
	}

	if (!paused) {
		if (character) {
			character->update(deltaTime);
		}
		if (currentDimension && currentDimension->physics) {
			currentDimension->physics->update(deltaTime);
		}
	}
	else if (character) {
		character->resetInput();
	}

	inMenu = (character == nullptr);
	if (renderer->camera) {
		if (character && !paused && renderer->camera->cameraType == CameraType::FIRST_PERSON) {
			renderer->camera->position = character->position + character->cameraOffset;
		}
		renderer->camera->updateVectorsFromView();
	}
	renderer->setDebug(debugEnabled);
}

void Engine::render() {
	if (!window || !renderer) return;
	window->clear();
	renderer->clear();
	if (currentDimension) {
		if (currentDimension->skybox) {
			currentDimension->skybox->updateDayNightCycle(0.01f);
			currentDimension->skybox->updateClouds(0.01f);
		}
		auto objects = scene.collect3DObjects();
		auto lights = scene.collectLights();
		renderer->render(objects, lights, usrSettings.view_distance, usrSettings.gamma);
		currentDimension->renderSkybox(renderer->camera);
		if (debugEnabled) {
			for (const auto& obj : objects) {
				renderBoundingBox(obj, *renderer->camera);
			}
		}
	}
	window->pushGLStates();
	window->resetGLStates();
	scene.renderInterface(*window);
	if (debugEnabled && usrSettings.showHieararchy && !inMenu) {
		renderHierarchy();
	}
	window->popGLStates();
	window->display();
}

void Engine::updateCameraAndLook() {
	if (!window || !renderer || !renderer->camera) return;
	if (paused || inMenu || !inWindow) {
		mouseLookInitialized = false;
		return;
	}

	auto applyMouseLook = [&](float scaleFactor) {
		if (mouseUnlocked) {
			mouseLookInitialized = false;
			return;
		}
		const sf::Vector2u sz = window->getSize();
		if (sz.x < 4 || sz.y < 4) return;
		const sf::Vector2i center(static_cast<int>(sz.x / 2), static_cast<int>(sz.y / 2));

		if (!mouseLookInitialized) {
			sf::Mouse::setPosition(center, *window);
			mouseLookInitialized = true;
			return;
		}

		const sf::Vector2i currentMouse = sf::Mouse::getPosition(*window);
		const sf::Vector2i delta = currentMouse - center;
		if (delta.x != 0 || delta.y != 0) {
			const float sensitivity = usrSettings.mouse_sensivity * scaleFactor;
			constexpr float maxPitch = 1.5f;
			renderer->camera->rotation.x += static_cast<float>(delta.y) * sensitivity * (usrSettings.invert_y ? -1.0f : 1.0f);
			renderer->camera->rotation.x = std::clamp(renderer->camera->rotation.x, -maxPitch, maxPitch);
			renderer->camera->rotation.y -= static_cast<float>(delta.x) * sensitivity;
			sf::Mouse::setPosition(center, *window);
		}
	};

	if (renderer->camera->cameraType == CameraType::FIRST_PERSON) {
		if (character) {
			applyMouseLook(0.008f);
			renderer->camera->position = character->position + character->cameraOffset;
			character->rotation.y = renderer->camera->rotation.y;
		}
	}
	else if (renderer->camera->cameraType == CameraType::FREECAM) {
		if (character) {
			character->resetInput();
		}
		applyMouseLook(0.008f);

		float speed = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ? 24.0f : 8.0f;
		Vector3 moveDir(0.0f, 0.0f, 0.0f);
		if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::W)) moveDir += renderer->camera->forward();
		if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::S)) moveDir -= renderer->camera->forward();
		if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::A)) moveDir += renderer->camera->right();
		if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::D)) moveDir -= renderer->camera->right();
		if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::Space)) moveDir.y += 1.0f;
		if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl)) moveDir.y -= 1.0f;
		if (moveDir.lengthSquared() > 1e-6f) {
			renderer->camera->position += moveDir.normalized() * (speed * deltaTime);
		}
	}
}

void Engine::logic() {
	if (!window || !renderer) return;

	while (const std::optional event = window->pollEvent()) {
		if (event->is<sf::Event::Closed>()) {
			window->close();
			return;
		}

		if (const auto* resized = event->getIf<sf::Event::Resized>()) {
			if (resized->size.x > 0 && resized->size.y > 0) {
				window->setView(sf::View(sf::FloatRect(
					sf::Vector2f(0.0f, 0.0f),
					sf::Vector2f(static_cast<float>(resized->size.x), static_cast<float>(resized->size.y))
				)));
				renderer->setSize(static_cast<int>(resized->size.x), static_cast<int>(resized->size.y));
			}
			continue;
		}

		if (event->is<sf::Event::FocusLost>()) {
			mouseLookInitialized = false;
			if (character) character->resetInput();
		}

		const bool uiActive = inMenu || paused || mouseUnlocked;
		const bool isKeyEvent = event->is<sf::Event::KeyPressed>() || event->is<sf::Event::KeyReleased>() || event->is<sf::Event::TextEntered>();
		bool consumedByUI = false;
		if (uiActive || (isKeyEvent && scene.hasFocusedInput())) {
			consumedByUI = scene.handleInterfaceEvent(*event, *window, *this);
		}

		const bool textFocused = scene.hasFocusedInput();

		if (!paused && !inMenu && !textFocused && inWindow && character &&
			renderer->camera->cameraType == CameraType::FIRST_PERSON) {
			if (const auto* kp = event->getIf<sf::Event::KeyPressed>()) {
				switch (kp->code) {
				case sf::Keyboard::Key::W: character->handleInput(CharacterInput::FORWARD, false); break;
				case sf::Keyboard::Key::S: character->handleInput(CharacterInput::BACKWARD, false); break;
				case sf::Keyboard::Key::A: character->handleInput(CharacterInput::LEFT, false); break;
				case sf::Keyboard::Key::D: character->handleInput(CharacterInput::RIGHT, false); break;
				case sf::Keyboard::Key::Space: character->handleInput(CharacterInput::JUMP, false); break;
				case sf::Keyboard::Key::LShift: character->handleInput(CharacterInput::RUN, false); break;
				case sf::Keyboard::Key::LControl: character->handleInput(CharacterInput::CROUCH, false); break;
				default: break;
				}
			}
			else if (const auto* kr = event->getIf<sf::Event::KeyReleased>()) {
				switch (kr->code) {
				case sf::Keyboard::Key::W: character->handleInput(CharacterInput::FORWARD, true); break;
				case sf::Keyboard::Key::S: character->handleInput(CharacterInput::BACKWARD, true); break;
				case sf::Keyboard::Key::A: character->handleInput(CharacterInput::LEFT, true); break;
				case sf::Keyboard::Key::D: character->handleInput(CharacterInput::RIGHT, true); break;
				case sf::Keyboard::Key::Space: character->handleInput(CharacterInput::JUMP, true); break;
				case sf::Keyboard::Key::LShift: character->handleInput(CharacterInput::RUN, true); break;
				case sf::Keyboard::Key::LControl: character->handleInput(CharacterInput::CROUCH, true); break;
				default: break;
				}
			}
		}

		if (const auto* kr = event->getIf<sf::Event::KeyReleased>()) {
			if (!consumedByUI && !textFocused) {
				auto bindsCopy = keyBinds;
				for (const auto& e : bindsCopy) {
					if (kr->code == e.key && e.func) {
						e.func(*this);
					}
				}
			}
		}
	}

	updateCameraAndLook();

	if (inMenu || paused || mouseUnlocked) {
		scene.updateInterfaceHover(mouseWorldPos, *window);
	}
	if (ownedUI) {
		ownedUI->update(deltaTime);
	}
}

std::filesystem::path Engine::getExecutablePath() {
	#ifdef _WIN32
		wchar_t buffer[MAX_PATH];
		GetModuleFileNameW(NULL, buffer, MAX_PATH);
		return std::filesystem::path(buffer).parent_path();
	#elif __linux__
		return std::filesystem::canonical("/proc/self/exe").parent_path();
	#elif __APPLE__
		char path[PATH_MAX];
		uint32_t size = sizeof(path);
		if (_NSGetExecutablePath(path, &size) == 0) {
			return std::filesystem::path(path).parent_path();
		}
	#endif
	return std::filesystem::current_path();
}

void Engine::createThread(const std::function<void(Engine& engine)>& func) {
	threads.emplace_back([this, func] { func(*this); });
}

void Engine::bindKey(const sf::Keyboard::Key& key, const std::function<void(Engine& engine)>& func) {
	keyBinds.push_back({ key, func });
}

void Engine::unbindKey(const sf::Keyboard::Key& key) {
	keyBinds.erase(
		std::remove_if(keyBinds.begin(), keyBinds.end(),
			[&](const keyBindData& s) { return s.key == key; }),
		keyBinds.end());
}

sf::Font Engine::loadFont(const std::string& path) {
	sf::Font font;
	if (!font.openFromFile(path)) {
		std::cerr << "Failed to load font: " << path << std::endl;
	}
	return font;
}

sf::Texture Engine::createTexture(const std::string& path) {
	sf::Texture tex;
	if (!tex.loadFromFile(path)) {
		std::cerr << "Failed to load texture: " << path << std::endl;
	}
	return tex;
}

void Engine::setCharacter(std::shared_ptr<Character> char1) {
	character = std::move(char1);
}

void Engine::setCharacter() {
	character.reset();
}

void Engine::setMouseCursorGrabbed(bool value) {
	if (window) window->setMouseCursorGrabbed(value);
}

void Engine::setMouseUnlocked(bool value) {
	if (mouseUnlocked != value) {
		mouseUnlocked = value;
		mouseLookInitialized = false;
	}
}

void Engine::setMouseCursorVisible(bool value) {
	if (window) window->setMouseCursorVisible(value);
}

void Engine::spawnCharacter() {
	if (currentDimension) {
		auto player = scene.workspace->addChild<Character>("Player");
		player->position = currentDimension->spawnPoint;
		player->scale = Vector3(0.5f, 1.25f, 0.5f);
		player->m_params.walkSpeed = 4.0f;
		player->m_params.runSpeed = 6.0f;
		player->m_params.jumpForce = 9.0f;
		player->restitution = 0.0f;
		player->friction = 0.1f;
		player->lockRotation = true;
		player->visible = false;
		player->useGravity = true;
		player->isStatic = false;
		player->canRaycast = false;
		player->mass = 1.0f;
		player->m_camera = renderer->camera;
		setCharacter(player);
		pushObj3D(player, false);
		inMenu = false;
	}
}

static bool tryGetInstanceWorldPos(const std::shared_ptr<Instance>& inst, Vector3& outPos) {
	if (!inst) return false;
	if (auto obj3d = std::dynamic_pointer_cast<Object3D>(inst)) {
		outPos = obj3d->getWorldPosition();
		return true;
	}
	if (auto srcLight = std::dynamic_pointer_cast<SourceLight>(inst)) {
		outPos = srcLight->getWorldPosition();
		return true;
	}
	for (const auto& child : inst->children) {
		if (tryGetInstanceWorldPos(child, outPos)) return true;
	}
	return false;
}

void Engine::saveToChunk(std::shared_ptr<Instance> obj) {
	if (!obj || !currentDimension || !currentDimension->chunkManager) return;
	if (scene.interface && obj->isDescendantOf(scene.interface)) return;

	std::shared_ptr<Instance> rootObj = obj;
	while (auto p = rootObj->getParent()) {
		if (p == scene.workspace || p == scene.root) break;
		rootObj = p;
	}
	if (std::dynamic_pointer_cast<Character>(rootObj)) return;

	Vector3 pos(0.0f, 0.0f, 0.0f);
	if (!tryGetInstanceWorldPos(rootObj, pos)) return;

	auto chunk = currentDimension->chunkManager->getChunkAt(pos.x, pos.z);
	if (!chunk) return;

	if (std::find(chunk->objects.begin(), chunk->objects.end(), rootObj) == chunk->objects.end()) {
		chunk->objects.push_back(rootObj);
	}
	chunk->dirty = true;
	if (!currentWorldPath.empty()) {
		worldManagment.saveChunk(currentWorldPath, currentDimension->name, chunk);
	}
}

void Engine::prepareObject3D(std::shared_ptr<Object3D> obj) {
	if (!obj) return;

	if (obj->type == ObjectType::CUSTOM && obj->vertices.empty() && !obj->modelPath.empty()) {
		auto templateObj = getModel(obj->modelPath);
		if (!templateObj) {
			return;
		}
		obj->vertices = templateObj->vertices;
		obj->normals = templateObj->normals;
		obj->texCoords = templateObj->texCoords;
		obj->indices = templateObj->indices;
		obj->minBound = templateObj->minBound;
		obj->maxBound = templateObj->maxBound;
		if (!obj->diffuseTexture && templateObj->diffuseTexture) {
			obj->diffuseTexture = templateObj->diffuseTexture;
		}
		if (!obj->normalTexture && templateObj->normalTexture) {
			obj->normalTexture = templateObj->normalTexture;
		}
	}

	if (!obj->diffuseTexture && !obj->diffuseTexturePath.empty()) {
		obj->setDiffuseTexture(obj->diffuseTexturePath);
	}
	if (!obj->normalTexture && !obj->normalTexturePath.empty()) {
		obj->setNormalTexture(obj->normalTexturePath);
	}

	if (!obj->initialized) {
		if (!obj->vertices.empty()) {
			bool hasCustomScale = std::abs(obj->modelScale.x - 1.0f) > 1e-5f ||
				std::abs(obj->modelScale.y - 1.0f) > 1e-5f ||
				std::abs(obj->modelScale.z - 1.0f) > 1e-5f;
			if (hasCustomScale) {
				obj->applyModelScale();
			}
			else {
				obj->computeBounds();
				obj->setupBuffers();
			}
		}
		else {
			obj->initOpenGL();
		}
	}

	if (currentDimension && currentDimension->physics) {
		currentDimension->physics->addObject(obj);
		if (auto ch = std::dynamic_pointer_cast<Character>(obj)) {
			ch->physics = currentDimension->physics;
			ch->chunkManager = currentDimension->chunkManager;
		}
	}
}

void Engine::registerInstance(std::shared_ptr<Instance> instance, bool save) {
	if (!instance) return;
	instance->forEachDescendant([this](const std::shared_ptr<Instance>& node) {
		if (auto obj = std::dynamic_pointer_cast<Object3D>(node)) {
			prepareObject3D(obj);
		}
	}, true);
	if (save) {
		saveToChunk(instance);
	}
}

void Engine::unregisterInstance(std::shared_ptr<Instance> instance) {
	if (!instance) return;
	instance->forEachDescendant([this](const std::shared_ptr<Instance>& node) {
		if (auto obj = std::dynamic_pointer_cast<Object3D>(node)) {
			if (currentDimension && currentDimension->physics) {
				currentDimension->physics->removeObject(obj);
			}
		}
	}, true);
	instance->detachFromParent();
}

void Engine::pushObj3D(std::shared_ptr<Object3D> obj, bool save) {
	registerInstance(obj, save);
}

void Engine::renderHierarchy() {
	if (!window) return;
	const sf::Vector2u winSize = window->getSize();
	const float panelWidth = 280.0f;
	const float startX = std::max(10.0f, static_cast<float>(winSize.x) - panelWidth + 12.0f);
	float startY = 12.0f;
	const float lineHeight = 19.0f;
	const float indent = 14.0f;

	static sf::Font font;
	static bool fontAttempted = false;
	static bool fontLoaded = false;
	if (!fontAttempted) {
		fontAttempted = true;
		fontLoaded = font.openFromFile("assets/fonts/tuffy.ttf");
	}

	sf::RectangleShape background(sf::Vector2f(panelWidth, static_cast<float>(winSize.y)));
	background.setFillColor(sf::Color(16, 15, 24, 218));
	background.setOutlineColor(sf::Color(78, 70, 102, 220));
	background.setOutlineThickness(1.0f);
	background.setPosition(sf::Vector2f(startX - 12.0f, 0.0f));
	window->draw(background);

	if (!fontLoaded) return;

	sf::Text title(font, "SCENE HIERARCHY", 15);
	title.setFillColor(sf::Color(198, 162, 252));
	title.setPosition(sf::Vector2f(startX, startY));
	window->draw(title);
	startY += lineHeight + 8.0f;

	std::function<void(std::shared_ptr<Instance>, int depth)> drawNode =
		[&](std::shared_ptr<Instance> node, int depth) {
		if (!node || startY > static_cast<float>(winSize.y) - lineHeight) return;
		std::ostringstream ss;
		ss << (node->children.empty() ? "  " : "> ") << node->name
			<< " [" << node->className << "]";

		sf::Text text(font, ss.str(), 14);
		text.setFillColor(node->visible ? sf::Color(228, 224, 234) : sf::Color(126, 120, 140));
		text.setPosition(sf::Vector2f(startX + static_cast<float>(depth) * indent, startY));
		startY += lineHeight;
		window->draw(text);

		for (const auto& child : node->children) {
			drawNode(child, depth + 1);
		}
	};
	drawNode(scene.workspace, 0);
	drawNode(scene.interface, 0);
}

void Engine::loadDimension(const std::string& name, unsigned int seed, std::shared_ptr<PerlinNoise> perlinNoise, ChunkManager& cm) {
	auto it = dimensions.find(name);
	if (it == dimensions.end()) {
		std::cerr << "Dimension '" << name << "' not found!" << std::endl;
		return;
	}
	clearWorld();
	if (currentDimension) {
		currentDimension->chunkManager = nullptr;
		currentDimension->physics = nullptr;
	}

	auto& dimension = it->second;
	dimension->setSeed(seed);

	ownedPhysics = std::make_unique<Physics>();
	dimension->chunkManager = &cm;
	dimension->physics = ownedPhysics.get();
	dimension->skybox = std::make_shared<Skybox>();
	dimension->skybox->thisDim = dimension;
	dimension->skybox->cloudQuality = usrSettings.cloudsQuality;

	dimension->chunkManager->engine = this;
	dimension->chunkManager->thisDim = dimension;
	dimension->chunkManager->seed = seed;
	dimension->chunkManager->noise = perlinNoise;
	dimension->chunkManager->setNoiseParams(
		dimension->noiseParams[0],
		static_cast<int>(dimension->noiseParams[1]),
		dimension->noiseParams[2]
	);
	dimension->physics->setChunkManager(dimension->chunkManager);

	if (dimension->skybox) {
		dimension->skybox->renderer = renderer;
		dimension->skybox->load(dimension->skyboxFaces, dimension->celestialBodies);
	}

	renderer->setChunkManager(dimension->chunkManager);
	renderer->setCurrentDimension(&*dimension);
	currentDimension = dimension;
}

bool Engine::loadWorld(const std::string& filename) {
	worldManagment.flushPendingSaves();
	clearWorld();
	if (ownedChunkManager) {
		ownedChunkManager->shutdown();
	}
	if (currentDimension) {
		currentDimension->chunkManager = nullptr;
		currentDimension->physics = nullptr;
	}
	currentDimension.reset();
	if (renderer) {
		renderer->setChunkManager(nullptr);
		renderer->setCurrentDimension(nullptr);
	}
	ownedChunkManager.reset();
	ownedPhysics.reset();
	dimensions.clear();
	worldManagment.clearCache();

	int seed = worldManagment.getWorldSeed(filename);
	auto perlinNoise = std::make_shared<PerlinNoise>(static_cast<unsigned int>(seed));
	auto chunkManager = std::make_unique<ChunkManager>(32, 1.0f, 20.0f, 0.5f);
	std::map<std::string, std::shared_ptr<Dimension>> loadedDims;

	if (!worldManagment.load(filename, loadedDims, perlinNoise, *chunkManager)) {
		std::cerr << "Failed to load world: " << filename << std::endl;
		return false;
	}

	ownedChunkManager = std::move(chunkManager);
	dimensions = loadedDims;
	currentWorldPath = filename;
	currentSeed = seed;

	if (!dimensions.empty()) {
		loadDimension(dimensions.begin()->first, static_cast<unsigned int>(seed), perlinNoise, *ownedChunkManager);
	}

	std::cout << "World loaded successfully!" << std::endl;
	return true;
}

void Engine::clearWorld() {
	character.reset();
	if (scene.workspace) {
		scene.workspace->removeAll();
	}
	if (currentDimension) {
		if (currentDimension->chunkManager) {
			currentDimension->chunkManager->clear();
		}
		if (currentDimension->physics) {
			currentDimension->physics->clear();
		}
	}
}

void Engine::clearDimension(const Dimension& dimension) {
	if (dimension.physics) {
		dimension.physics->clear();
	}
}

std::map<std::string, std::string> Engine::getWorldsList() const {
	std::map<std::string, std::string> files;
	for (const auto& info : worldManagment.listWorlds("assets/data/worlds")) {
		files.emplace(info.id, info.path);
	}
	return files;
}

std::shared_ptr<Object3D> Engine::getModel(const std::string& path) {
	auto it = modelCache.find(path);
	if (it != modelCache.end()) {
		return it->second;
	}
	auto model = std::make_shared<Object3D>("model", ObjectType::CUSTOM);
	if (model->loadOBJ(path)) {
		modelCache[path] = model;
		return model;
	}
	modelCache[path] = nullptr;
	return nullptr;
}

size_t Engine::getAvailableStackSpace() {
	#ifdef _WIN32
		ULONG_PTR lowLimit, highLimit;
		GetCurrentThreadStackLimits(&lowLimit, &highLimit);
		int stackVar = 0;
		ULONG_PTR currentStackPtr = reinterpret_cast<ULONG_PTR>(&stackVar);
		if (currentStackPtr < lowLimit || currentStackPtr > highLimit) {
			return 0;
		}
		return currentStackPtr - lowLimit;
	#else
		return 0;
	#endif
}

size_t Engine::getMemoryUsageBytes() const {
	#ifdef _WIN32
		PROCESS_MEMORY_COUNTERS pmc;
		if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
			return pmc.WorkingSetSize;
		}
		return 0;
	#else
		return 0;
	#endif
}

const float Engine::getDeltaTime() const {
	return deltaTime;
}

sf::Vector2u Engine::getWindowSize() const {
	return window ? window->getSize() : sf::Vector2u(1280, 720);
}

std::shared_ptr<Camera>& Engine::getMainCamera() {
	return renderer->camera;
}

Renderer& Engine::getRenderer() {
	return *renderer;
}

void Engine::exit() {
	if (window) window->close();
}

bool Engine::isInGame() const {
	if (ownedUI) {
		return ownedUI->getCurrentScreen() == MenuScreen::IN_GAME;
	}
	return !inMenu && !paused;
}

const bool Engine::isRunning() const {
	return window && window->isOpen();
}

const bool Engine::isDebuging() const {
	return debugEnabled;
}

float Engine::degToRad(float degrees) const {
	return static_cast<float>(degrees * M_PI / 180.0);
}

float Engine::radToDeg(float radians) const {
	return static_cast<float>(radians * 180.0 / M_PI);
}

void Engine::setDebugMode(bool b) {
	debugEnabled = b;
}