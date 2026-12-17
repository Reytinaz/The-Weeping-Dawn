#include "targetArch.hpp"
#include "engine.hpp"
#include "glad.h"
#include "sstream"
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
		Engine* engine = (Engine*)refData;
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
			engine->window->close();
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

	Vector3 localCorners[8] = {
		Vector3(-0.5f, -0.5f, -0.5f),
		Vector3(0.5f, -0.5f, -0.5f),
		Vector3(0.5f, -0.5f,  0.5f),
		Vector3(-0.5f, -0.5f,  0.5f),
		Vector3(-0.5f,  0.5f, -0.5f),
		Vector3(0.5f,  0.5f, -0.5f),
		Vector3(0.5f,  0.5f,  0.5f),
		Vector3(-0.5f,  0.5f,  0.5f)
	};

	Vector3 worldCorners[8];
	for (int i = 0; i < 8; ++i) {
		worldCorners[i] = transform * localCorners[i];
	}

	int edges[12][2] = {
		{0,1}, {1,2}, {2,3}, {3,0},
		{4,5}, {5,6}, {6,7}, {7,4},
		{0,4}, {1,5}, {2,6}, {3,7}
	};

	GLboolean depthTestEnabled;
	glGetBooleanv(GL_DEPTH_TEST, &depthTestEnabled);
	GLint prevProgram;
	glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
	GLint prevViewport[4];
	glGetIntegerv(GL_VIEWPORT, prevViewport);

	glUseProgram(0);

	glMatrixMode(GL_PROJECTION);
	glPushMatrix();
	glLoadMatrixf(proj.ptr());

	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadMatrixf(view.ptr());

	glDisable(GL_DEPTH_TEST);

	glBegin(GL_LINES);
	glColor3f(1.0f, 0.0f, 0.0f);
	for (auto& edge : edges) {
		glVertex3f(worldCorners[edge[0]].x, worldCorners[edge[0]].y, worldCorners[edge[0]].z);
		glVertex3f(worldCorners[edge[1]].x, worldCorners[edge[1]].y, worldCorners[edge[1]].z);
	}
	glEnd();

	glPointSize(5.0f);
	glBegin(GL_POINTS);
	glColor3f(1.0f, 1.0f, 0.0f);

	Vector3 centerFromMatrix = transform * Vector3(0, 0, 0);
	glVertex3f(centerFromMatrix.x, centerFromMatrix.y, centerFromMatrix.z);
	glEnd();

	if (depthTestEnabled) glEnable(GL_DEPTH_TEST);
	else glDisable(GL_DEPTH_TEST);

	glPopMatrix();
	glMatrixMode(GL_PROJECTION);
	glPopMatrix();
	glMatrixMode(GL_MODELVIEW);

	if (prevProgram) glUseProgram(prevProgram);
}

void Engine::initVariables() {
	this->window = nullptr;
	this->contSettings.depthBits = 24;
	this->contSettings.sRgbCapable = false;
	this->contSettings.stencilBits = 8;
	this->contSettings.antiAliasingLevel = 2;
	this->contSettings.majorVersion = 3;
	this->contSettings.minorVersion = 3;
	this->usrSettings = userSettings();
	this->renderer = new Renderer(vidMode.getDesktopMode().size.x, vidMode.getDesktopMode().size.y);
	this->renderer->camera = std::make_shared<Camera>();
	std::filesystem::current_path(getExecutablePath());
}

void Engine::initWindow() {
	sf::Vector2u winSize;

	#ifdef _WIN32
		RECT workArea;
		SystemParametersInfo(SPI_GETWORKAREA, 0, &workArea, 0);
		winSize = sf::Vector2u(workArea.right - workArea.left, workArea.bottom - workArea.top);
		sf::Vector2i winPos(workArea.left, workArea.top);
	#else
		winSize = sf::Vector2u(vidMode.getDesktopMode().size.x, vidMode.getDesktopMode().size.y);
	#endif

	window = new sf::RenderWindow(sf::VideoMode(winSize), "The Weeping Dawn",
		sf::Style::Default,
		sf::State::Windowed,
		contSettings);
	window->setFramerateLimit(60);
	window->setVerticalSyncEnabled(true);
	if (!window->setActive(true))
		std::cout << "Failed to activate the Window" << std::endl;

	#ifdef _WIN32
		HWND hwnd = window->getNativeHandle();
		LONG style = GetWindowLong(hwnd, GWL_STYLE);
		style &= ~(WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
		SetWindowLong(hwnd, GWL_STYLE, style);

		SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
			SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

		HMENU sysMenu = GetSystemMenu(hwnd, FALSE);
		RemoveMenu(sysMenu, SC_MAXIMIZE, MF_BYCOMMAND);
		SetWindowSubclass(hwnd, SubclassProc, SubclassId, (DWORD_PTR)this);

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
		window->setSize(sf::Vector2u(clientRect.right - clientRect.left,
			clientRect.bottom - clientRect.top));
	#endif
}

void Engine::initOpenGL() const {
	std::cout << "=== GLAD INIT ===" << std::endl;
	if (!window->setActive(true)) {
		std::cout << "Failed to activate OpenGL context!" << std::endl;
	}
	if (!gladLoadGLLoader((GLADloadproc)sf::Context::getFunction)) {
		std::cout << "GLAD initialization FAILED!" << std::endl;
		return;
	}
	std::cout << "GLAD initialized successfully" << std::endl;
	const char* version = (const char*)glGetString(GL_VERSION);
	if (version) {
		std::cout << "OpenGL Version: " << version << std::endl;
	}
	else {
		std::cout << "OpenGL Version: NULL (glGetString failed)" << std::endl;
	}
	if (!renderer->init()) {
		std::cerr << "Failed to initialize renderer" << std::endl;
	}
}

Engine::Engine() {
	initVariables();
	initWindow();
	initOpenGL();
}

Engine::~Engine() {
	if (ownedChunkManager) {
		ownedChunkManager->shutdown();
	}
	worldManagment.flushPendingSaves();
	for (auto& t : threads) {
		if (t.joinable()) t.join();
	}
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

void Engine::update() {
	mousePos = sf::Mouse::getPosition(*window);
	mouseWorldPos = window->mapPixelToCoords(mousePos);
	deltaTime = clock.restart().asSeconds();
	inWindow = window->hasFocus();
	if (currentDimension && currentDimension->chunkManager && currentDimension->physics) {
		currentDimension->chunkManager->update(renderer->camera->position, usrSettings.view_distance);
		currentDimension->physics->update(deltaTime);
	}
	if (character) {
		character->update(deltaTime);
		inMenu = false;
	} else inMenu = true;
	if (renderer->camera) renderer->camera->updateVectorsFromView();
	renderer->setDebug(debugEnabled);
}

void Engine::render() {
	window->clear();
	renderer->clear();
	auto objects = scene.collect3DObjects();
	auto lights = scene.collectLights();
	renderer->render(objects, lights, usrSettings.view_distance, usrSettings.gamma);
	if (currentDimension) currentDimension->renderSkybox(renderer->camera);
	if (debugEnabled) {
		for (auto& obj : objects) {
			renderBoundingBox(obj, *renderer->camera);
		}
	}
	window->pushGLStates();
	window->resetGLStates();
	scene.renderInterface(*window);
	if (debugEnabled && usrSettings.showHieararchy) renderHierarchy();
	window->popGLStates();
	window->display();
}

void Engine::logic() {
	while (const std::optional event = window->pollEvent()) {
		if (event->is<sf::Event::Closed>()) {
			window->close();
		}
		if (!paused) {
			if (renderer->camera->cameraType == CameraType::FIRST_PERSON) {
				if (inWindow && character) {
					if (!mouseUnlocked) {
						const sf::Vector2i& mousePos = sf::Mouse::getPosition();
						const sf::Vector2i center(window->getSize().x / 2, window->getSize().y / 2);
						const sf::Vector2i& delta = mousePos - center;

						float sensitivity = usrSettings.mouse_sensivity * 0.025f;
						const float maxPitch = 1.5f;
						renderer->camera->rotation.x += delta.y * sensitivity * (usrSettings.invert_y ? -1 : 1);
						renderer->camera->rotation.x = std::max(-maxPitch, std::min(maxPitch, renderer->camera->rotation.x));
						renderer->camera->rotation.y -= delta.x * sensitivity;

						sf::Mouse::setPosition(center, *this->window);
					}
					renderer->camera->position = character->position + character->cameraOffset;
					character->rotation.y = renderer->camera->rotation.y;
				}
				if (this->inWindow && this->character) {
					if (event->is<sf::Event::KeyPressed>()) {
						switch (event->getIf<sf::Event::KeyPressed>()->code) {
						case sf::Keyboard::Key::W: character->handleInput(CharacterInput::FORWARD, false); break;
						case sf::Keyboard::Key::S: character->handleInput(CharacterInput::BACKWARD, false); break;
						case sf::Keyboard::Key::A:character->handleInput(CharacterInput::LEFT, false); break;
						case sf::Keyboard::Key::D: character->handleInput(CharacterInput::RIGHT, false); break;
						case sf::Keyboard::Key::Space: character->handleInput(CharacterInput::JUMP, false); break;
						case sf::Keyboard::Key::LShift: character->handleInput(CharacterInput::RUN, false); break;
						case sf::Keyboard::Key::LControl: character->handleInput(CharacterInput::CROUCH, false); break;
						}
					}
					if (event->is<sf::Event::KeyReleased>()) {
						switch (event->getIf<sf::Event::KeyReleased>()->code) {
						case sf::Keyboard::Key::W: character->handleInput(CharacterInput::FORWARD, true); break;
						case sf::Keyboard::Key::S: character->handleInput(CharacterInput::BACKWARD, true); break;
						case sf::Keyboard::Key::A:character->handleInput(CharacterInput::LEFT, true); break;
						case sf::Keyboard::Key::D: character->handleInput(CharacterInput::RIGHT, true); break;
						case sf::Keyboard::Key::Space: character->handleInput(CharacterInput::JUMP, true); break;
						case sf::Keyboard::Key::LShift: character->handleInput(CharacterInput::RUN, true); break;
						case sf::Keyboard::Key::LControl: character->handleInput(CharacterInput::CROUCH, true); break;
						}
					}
				}
			}
			
			else if (renderer->camera->cameraType == CameraType::FREECAM) {
				character->handleInput(CharacterInput::FORWARD, true);
				character->handleInput(CharacterInput::BACKWARD, true);
				character->handleInput(CharacterInput::LEFT, true);
				character->handleInput(CharacterInput::RIGHT, true);
				character->handleInput(CharacterInput::JUMP, true);
				character->handleInput(CharacterInput::RUN, true);
				character->handleInput(CharacterInput::CROUCH, true);

				if (!mouseUnlocked) {
					const sf::Vector2i& mousePos = sf::Mouse::getPosition();
					const sf::Vector2i center(window->getSize().x / 2, window->getSize().y / 2);
					const sf::Vector2i& delta = mousePos - center;
					float sensitivity = usrSettings.mouse_sensivity * 0.01f;
					const float maxPitch = 1.5f;
					renderer->camera->rotation.x += delta.y * sensitivity * (usrSettings.invert_y ? -1 : 1);
					renderer->camera->rotation.x = std::max(-maxPitch, std::min(maxPitch, renderer->camera->rotation.x));
					renderer->camera->rotation.y -= delta.x * sensitivity;
					sf::Mouse::setPosition(center, *this->window);
				}

				float speed = 5.0f * deltaTime;
				Vector3 moveDir(0, 0, 0);
				if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::W)) moveDir += renderer->camera->forward();
				if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::S)) moveDir -= renderer->camera->forward();
				if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::A)) moveDir += renderer->camera->right();
				if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::D)) moveDir -= renderer->camera->right();
				moveDir.y = 0;
				if (moveDir.length() > 0) {
					moveDir = moveDir.normalized() * speed;
				}
				renderer->camera->position = renderer->camera->position + moveDir;
			}
		}

		if (event->is<sf::Event::KeyReleased>()) {
			for (auto& e : keyBinds) {
				if (event->getIf<sf::Event::KeyReleased>()->code == e.key) e.func(*this);
			}
		}

		if (event->is<sf::Event::MouseButtonReleased>()) {
			sf::Vector2f mousePos = window->mapPixelToCoords(sf::Mouse::getPosition(*window));
			std::function<void(std::shared_ptr<Instance>)> traverse = [&](std::shared_ptr<Instance> node) {
				if (!node) return;
				if (auto btn = std::dynamic_pointer_cast<Button>(node)) {
					if (btn->isVisible() && btn->contains(mousePos, *window)) {
						btn->onClick(*this, btn);
					}
				}
				auto childrenCopy = node->children;
				for (auto& child : childrenCopy) {
					if (child) {
						traverse(child);
					}
				}
			};
			traverse(scene.interface);
		}
		std::function<void(std::shared_ptr<Instance>)> traverse = [&](std::shared_ptr<Instance> node) {
			if (!node) return;
			if (auto btn = std::dynamic_pointer_cast<Button>(node)) {
				if (btn->isVisible() && btn->contains(sf::Vector2f(static_cast<float>(mousePos.x), static_cast<float>(mousePos.y)), *window)) {
					if (sf::Mouse::isButtonPressed(sf::Mouse::Button::Left)) {
						btn->shape->setFillColor(btn->pressedColor);
					}
					else {
						btn->shape->setFillColor(btn->hoverColor);
					}
				}
				else {
					btn->shape->setFillColor(btn->normalColor);
				}
			}
			auto childrenCopy = node->children;
			for (auto& child : childrenCopy) traverse(child);
		};
		traverse(scene.interface);
		/*
		// Text Box 2
		if (this->clickedOnText) {
			if (event->is<sf::Event::TextEntered>()) {
				if (event->getIf<sf::Event::TextEntered>()->unicode < 128) {
					if (event->getIf<sf::Event::TextEntered>()->unicode == 8) { // Backspace
						if (!this->selectedText->text.getString().isEmpty()) {
							this->selectedText->text.setString(this->selectedText->text.getString().substring(0, this->selectedText->text.getString().getSize() - 1));
						}
					}
					else if (event->getIf<sf::Event::TextEntered>()->unicode < 128 && event->getIf<sf::Event::TextEntered>()->unicode != 13) {
						this->selectedText->text.setString(this->selectedText->text.getString() + static_cast<char>(event->getIf<sf::Event::TextEntered>()->unicode));
					}
				}
			}
		}
		*/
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
		remove_if(keyBinds.begin(), keyBinds.end(),
			[&](const keyBindData& s) { return s.key == key; }),
		keyBinds.end());
}

sf::Font Engine::loadFont(const std::string& path) {
	return sf::Font(path);
}

sf::Texture Engine::createTexture(const std::string& path) {
	return sf::Texture(path);
}
void Engine::setCharacter(std::shared_ptr<Character> char1) {
	character = char1;
}
void Engine::setCharacter() {
	character.reset();
}

void Engine::setMouseCursorGrabbed(bool value) {
	window->setMouseCursorGrabbed(value);
}

void Engine::setMouseUnlocked(bool value) {
	mouseUnlocked = value;
}

void Engine::setMouseCursorVisible(bool value) {
	window->setMouseCursorVisible(value);
}

void Engine::spawnCharacter() {
	if (currentDimension) {
		auto player = scene.workspace->addChild<Character>("Player");
		player->position = currentDimension->spawnPoint;
		player->scale = Vector3(0.5f, 1.25f, 0.5f);
		player->m_params.walkSpeed = 4.0f;
		player->m_params.runSpeed = 6.0f;
		player->m_params.jumpForce = 9.0f;
		player->restitution = 0.1f;
		player->friction = 0.1f;
		player->visible = false;
		player->useGravity = true;
		player->isStatic = false;
		player->canRaycast = false;
		player->mass = 1.0f;
		player->m_camera = renderer->camera;
		setCharacter(player);
		pushObj3D(player);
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
	const float panelWidth = 260.0f;
	const float startX = std::max(10.0f, static_cast<float>(winSize.x) - panelWidth + 10.0f);
	float startY = 10.0f;
	const float lineHeight = 22.0f;
	const float indent = 16.0f;

	static sf::Font font;
	static bool fontAttempted = false;
	static bool fontLoaded = false;
	if (!fontAttempted) {
		fontAttempted = true;
		fontLoaded = font.openFromFile("assets/fonts/tuffy.ttf");
	}

	sf::RectangleShape background(sf::Vector2f(panelWidth, static_cast<float>(winSize.y)));
	background.setFillColor(sf::Color(240, 240, 240, 210));
	background.setPosition(sf::Vector2f(startX - 10.0f, 0.0f));
	window->draw(background);

	if (!fontLoaded) return;

	sf::Text title(font, L"Hierarchy", 20);
	title.setFillColor(sf::Color::Yellow);
	title.setPosition(sf::Vector2f(startX, startY));
	title.setOutlineThickness(1.f);
	window->draw(title);
	startY += lineHeight + 5.0f;

	std::function<void(std::shared_ptr<Instance>, int depth)> drawNode =
		[&](std::shared_ptr<Instance> node, int depth) {
		if (!node || startY > static_cast<float>(winSize.y)) return;
		std::stringstream ss;
		ss << (node->children.empty() ? "  " : "> ") << node->name
			<< " (" << node->className << ")";

		sf::Text text(font, ss.str(), 18);
		text.setFillColor(sf::Color(50, 50, 50));
		text.setPosition(sf::Vector2f(startX + depth * indent, startY));
		startY += lineHeight;
		window->draw(text);

		for (auto& child : node->children) {
			drawNode(child, depth + 1);
		}
	};
	drawNode(scene.interface, 0);
	drawNode(scene.workspace, 0);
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

	ownedPhysics = std::make_unique<Physics>();
	dimension->chunkManager = &cm;
	dimension->physics = ownedPhysics.get();
	dimension->skybox = std::make_shared<Skybox>();
	dimension->skybox->thisDim = dimension;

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
	auto perlinNoise = std::make_shared<PerlinNoise>(seed);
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

	std::cout << "World loaded successfuly!" << std::endl;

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
	namespace fs = std::filesystem;
	std::map<std::string, std::string> files;
	fs::create_directory("assets/data/worlds");
	for (const auto& entry : fs::directory_iterator("assets/data/worlds")) {
		if (entry.is_regular_file() && entry.path().extension() == ".json") {
			files.insert({ entry.path().stem().string(), entry.path().string()});
		}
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
		int stackVar;
		ULONG_PTR currentStackPtr = reinterpret_cast<ULONG_PTR>(&stackVar);

		size_t remainingSpace = currentStackPtr - lowLimit;

		if (currentStackPtr < lowLimit || currentStackPtr > highLimit) {
			std::cout << "Warning: Stack pointer is outside the expected limits" << std::endl;
		}

		return remainingSpace;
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
std::shared_ptr<Camera>& Engine::getMainCamera() {
	return renderer->camera;
}
Renderer& Engine::getRenderer() {
	return *renderer;
}
void Engine::exit() {
	window->close();
}
const bool Engine::isRunning() const {
	return window->isOpen();
}
const bool Engine::isDebuging() const {
	return debugEnabled;
}
float Engine::degToRad(float degrees) {
	return static_cast<float>(degrees * M_PI / 180.0f);
}
float Engine::radToDeg(float radians) {
	return static_cast<float>(radians * 180.0f / M_PI);
}
void Engine::setDebugMode(bool b) {
	debugEnabled = b;
}