#include "Character.hpp"
#include <algorithm>
#include <cmath>

Character::Character(const std::string& name)
    : Object3D(name)
    , m_state(CharacterState::IDLE)
    , cameraOffset(m_cameraOffset.current)
    , physics(nullptr)
    , chunkManager(nullptr) {
    scale = m_size.standing;
    color[0] = color[1] = color[2] = 1.0f;
    lockRotation = true;
    ignoreWallFriction = true;
    restitution = 0.0f;
}

void Character::update(float deltaTime) {
    const float dt = std::clamp(deltaTime, 0.0f, 0.1f);
    if (physics || chunkManager) {
        m_movement.isGrounded = checkGrounded();
    }

    if (m_movement.isGrounded) {
        m_coyoteTimer = m_params.coyoteTime;
    }
    else {
        m_coyoteTimer = std::max(0.0f, m_coyoteTimer - dt);
    }

    if (m_jumpBufferTimer > 0.0f) {
        m_jumpBufferTimer = std::max(0.0f, m_jumpBufferTimer - dt);
    }

    updateMovement(dt);
    updateState();
}

void Character::updateMovement(float deltaTime) {
    calculateTargetVelocity();
    smoothVelocity(deltaTime);

    velocity.x = -m_movement.velocity.x;
    velocity.z = -m_movement.velocity.z;

    if (m_movement.velocity.lengthSquared() > 1e-4f || m_jumpBufferTimer > 0.0f) {
        wakeUp();
    }

    if (m_jumpBufferTimer > 0.0f && m_coyoteTimer > 0.0f) {
        jump();
    }

    if (m_input.crouch) {
        crouch();
    }
    else {
        stand();
    }

    const Vector3 targetCamOffset = m_input.crouch ? m_cameraOffset.crouching : m_cameraOffset.firstPerson;
    const float blend = 1.0f - std::exp(-12.0f * deltaTime);
    m_cameraOffset.current += (targetCamOffset - m_cameraOffset.current) * blend;
    cameraOffset = m_cameraOffset.current;

    m_movement.currentSpeed = Vector3(velocity.x, 0.0f, velocity.z).length();
    m_movement.verticalVelocity = velocity.y;
}

void Character::calculateTargetVelocity() {
    if (!m_camera) return;

    float speed = m_input.run ? m_params.runSpeed : m_params.walkSpeed;
    if (m_input.crouch) {
        speed = m_params.crouchSpeed;
    }

    Vector3 cameraForward(std::sin(m_camera->rotation.y), 0.0f, std::cos(m_camera->rotation.y));
    Vector3 cameraRight(std::cos(m_camera->rotation.y), 0.0f, -std::sin(m_camera->rotation.y));

    cameraForward = cameraForward.normalized();
    cameraRight = cameraRight.normalized();

    Vector3 moveDir(0.0f, 0.0f, 0.0f);
    if (m_input.forward) moveDir += cameraForward;
    if (m_input.backward) moveDir -= cameraForward;
    if (m_input.left) moveDir += cameraRight;
    if (m_input.right) moveDir -= cameraRight;

    if (moveDir.lengthSquared() > 1e-6f) {
        moveDir = moveDir.normalized();
        m_movement.moveDirection = moveDir;
        m_movement.targetVelocity = moveDir * speed;
    }
    else {
        m_movement.moveDirection = Vector3(0.0f, 0.0f, 0.0f);
        m_movement.targetVelocity = Vector3(0.0f, 0.0f, 0.0f);
    }
}

void Character::smoothVelocity(float deltaTime) {
    float acceleration = m_movement.isGrounded
        ? m_params.acceleration
        : m_params.acceleration * m_params.airControl;

    float deceleration = m_movement.isGrounded
        ? m_params.deceleration
        : m_params.deceleration * m_params.airControl;

    Vector3 currentHorizontal(m_movement.velocity.x, 0.0f, m_movement.velocity.z);
    Vector3 targetHorizontal(m_movement.targetVelocity.x, 0.0f, m_movement.targetVelocity.z);

    if (targetHorizontal.lengthSquared() > 1e-6f) {
        Vector3 delta = targetHorizontal - currentHorizontal;
        float maxStep = acceleration * deltaTime;
        if (delta.lengthSquared() > maxStep * maxStep) {
            delta = delta.normalized() * maxStep;
        }
        currentHorizontal += delta;
    }
    else {
        float speed = currentHorizontal.length();
        if (speed > 0.0f) {
            currentHorizontal = currentHorizontal.normalized() *
                std::max(0.0f, speed - deceleration * deltaTime);
        }
    }

    m_movement.velocity.x = currentHorizontal.x;
    m_movement.velocity.z = currentHorizontal.z;
}

void Character::updateState() {
    CharacterState newState = m_state;

    if (!m_movement.isGrounded) {
        newState = (velocity.y > 0.1f) ? CharacterState::JUMPING : CharacterState::FALLING;
    }
    else if (m_input.crouch) {
        newState = CharacterState::CROUCHING;
    }
    else if (m_movement.currentSpeed > 0.1f) {
        newState = CharacterState::MOVING;
    }
    else {
        newState = CharacterState::IDLE;
    }

    if (newState != m_state) {
        setState(newState);
    }
}

void Character::setState(CharacterState newState) {
    m_state = newState;
}

void Character::handleInput(const CharacterInput& input, bool release) {
    if (!release) {
        switch (input) {
        case CharacterInput::JUMP:
            m_input.jump = true;
            m_jumpBufferTimer = m_params.jumpBufferTime;
            break;
        case CharacterInput::CROUCH: m_input.crouch = true; break;
        case CharacterInput::FORWARD: m_input.forward = true; break;
        case CharacterInput::BACKWARD: m_input.backward = true; break;
        case CharacterInput::LEFT: m_input.left = true; break;
        case CharacterInput::RIGHT: m_input.right = true; break;
        case CharacterInput::RUN: m_input.run = true; break;
        }
    }
    else {
        switch (input) {
        case CharacterInput::JUMP: m_input.jump = false; break;
        case CharacterInput::CROUCH: m_input.crouch = false; break;
        case CharacterInput::FORWARD: m_input.forward = false; break;
        case CharacterInput::BACKWARD: m_input.backward = false; break;
        case CharacterInput::LEFT: m_input.left = false; break;
        case CharacterInput::RIGHT: m_input.right = false; break;
        case CharacterInput::RUN: m_input.run = false; break;
        }
    }
}

void Character::resetInput() {
    m_input.forward = false;
    m_input.backward = false;
    m_input.left = false;
    m_input.right = false;
    m_input.jump = false;
    m_input.run = false;
    m_input.crouch = false;
    m_jumpBufferTimer = 0.0f;
}

std::string Character::characterStateToString() {
    switch (m_state) {
    case CharacterState::IDLE:      return "IDLE";
    case CharacterState::MOVING:    return "MOVING";
    case CharacterState::JUMPING:   return "JUMPING";
    case CharacterState::FALLING:   return "FALLING";
    case CharacterState::CROUCHING: return "CROUCHING";
    default: return "UNKNOWN";
    }
}

bool Character::checkGrounded() const {
    float bottomY = position.y - scale.y * 0.5f;
    if (physics) {
        Vector3 rayOrigin(position.x, bottomY + 0.1f, position.z);
        Vector3 rayDir(0.0f, -1.0f, 0.0f);
        float rayLength = 0.2f;
        Vector3 hitPoint;
        std::shared_ptr<Object3D> hitObj;
        if (physics->raycast(rayOrigin, rayDir, rayLength, hitPoint, hitObj)) {
            return true;
        }
    }
    if (chunkManager) {
        float terrainY = chunkManager->getFloorHeightAt(position.x, position.z, position.y);
        if (bottomY <= terrainY + 0.15f) {
            return true;
        }
    }
    return false;
}

void Character::updateSize() {
    switch (m_state) {
    case CharacterState::CROUCHING:
        scale = m_size.crouching;
        break;
    default:
        scale = m_size.standing;
        break;
    }
}

void Character::jump() {
    if (m_coyoteTimer > 0.0f || m_movement.isGrounded) {
        wakeUp();
        velocity.y = m_params.jumpForce * 0.5f;
        m_input.jump = false;
        m_jumpBufferTimer = 0.0f;
        m_coyoteTimer = 0.0f;
        m_movement.isGrounded = false;
        setState(CharacterState::JUMPING);
    }
}

void Character::crouch() {
    if (m_state != CharacterState::CROUCHING && m_movement.isGrounded) {
        setState(CharacterState::CROUCHING);
    }
}

void Character::stand() {
    if (m_state == CharacterState::CROUCHING) {
        setState(CharacterState::IDLE);
    }
}

void Character::applyForce(const Vector3& force) {
    if (isStatic) return;
    wakeUp();
    float safeMass = std::max(mass, 1e-4f);
    m_movement.velocity += (force / safeMass) * 0.1f;
}