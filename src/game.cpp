#include "game.hpp"

#include <algorithm>
#include <cmath>

namespace arena {
namespace {

constexpr float positionLimitX = arenaHalfWidth - fighterRadius;
constexpr float positionLimitZ = arenaHalfDepth - fighterRadius;
constexpr float playerSpeed = 4.5f;
constexpr float guardSpeed = 2.0f;
constexpr float enemySpeed = 2.7f;
constexpr float parryDuration = 0.15f;
constexpr float parryRearmTime = 0.35f;
constexpr float attackBufferDuration = 0.12f;

struct AttackProfile {
    float windup;
    float active;
    float recovery;
    float reach;
    float facingThreshold;
    float lungeSpeed;
    float impulse;
    float stun;
    int damage;

    float duration() const { return windup + active + recovery; }
};

constexpr AttackProfile light{0.12f, 0.09f, 0.24f, 1.88f, 0.30f, 1.7f, 3.0f, 0.23f, 1};
constexpr AttackProfile counter{0.18f, 0.12f, 0.34f, 2.32f, 0.15f, 4.8f, 17.0f, 0.98f, 3};
constexpr AttackProfile jab{0.58f, 0.11f, 0.24f, 1.98f, 0.42f, 1.0f, 4.2f, 0.36f, 1};
constexpr AttackProfile rush{0.78f, 0.14f, 0.30f, 2.0f, 0.67f, 10.0f, 8.6f, 0.64f, 2};

const AttackProfile* profileFor(Action action) {
    switch (action) {
    case Action::Light: return &light;
    case Action::Counter: return &counter;
    case Action::EnemyJab: return &jab;
    case Action::EnemyRush: return &rush;
    default: return nullptr;
    }
}

Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.z + b.z}; }
Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.z - b.z}; }
Vec2 operator*(Vec2 a, float scale) { return {a.x * scale, a.z * scale}; }

float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.z * b.z; }
float lengthSquared(Vec2 a) { return dot(a, a); }

Vec2 normalized(Vec2 value, Vec2 fallback) {
    const float squared = lengthSquared(value);
    return squared > 0.000001f ? value * (1.0f / std::sqrt(squared)) : fallback;
}

Vec2 clampToArena(Vec2 position) {
    return {
        std::clamp(position.x, -positionLimitX, positionLimitX),
        std::clamp(position.z, -positionLimitZ, positionLimitZ)
    };
}

void separateFighters(Fighter& player, Fighter& enemy) {
    constexpr float minimumDistance = 2.0f * fighterRadius;
    for (int pass = 0; pass < 2; ++pass) {
        const Vec2 separation = enemy.position - player.position;
        const float distance = std::sqrt(lengthSquared(separation));
        if (distance >= minimumDistance) {
            return;
        }
        const Vec2 direction = normalized(separation, player.facing);
        const Vec2 correction = direction * ((minimumDistance - distance) * 0.5f);
        player.position = clampToArena(player.position - correction);
        enemy.position = clampToArena(enemy.position + correction);
    }
}

float remaining(float timer, float dt) {
    return std::max(0.0f, timer - dt);
}

void startAction(Fighter& fighter, Action action, float duration = 0.0f) {
    fighter.action = action;
    fighter.actionTime = 0.0f;
    fighter.actionDuration = duration;
}

bool inActiveWindow(const Fighter& fighter, const AttackProfile& attack) {
    return fighter.actionTime >= attack.windup &&
           fighter.actionTime < attack.windup + attack.active;
}

} // namespace

AttackWindow attackWindow(Action action) {
    const AttackProfile* attack = profileFor(action);
    return attack ? AttackWindow{attack->windup, attack->active, attack->reach} : AttackWindow{};
}

Game::Game() {
    reset();
}

void Game::reset() {
    player = {};
    player.position = {0.0f, 2.1f};
    player.facing = {0.0f, -1.0f};
    player.hp = playerMaxHp;
    enemy = {};
    enemy.position = {0.0f, -1.5f};
    enemy.hp = enemyMaxHp;

    playerState = {};
    enemyState = {};
    outcome = Outcome::Fighting;
    time = 0.0f;
    guardWindow = guardCooldown = lightBuffer = counterBuffer = 0.0f;
    enemyCooldown = 0.30f;
    enemyAttacks = 0;
    emit(EventKind::None, {});
}

void Game::step(const Input& input, float dt) {
    if (!(dt > 0.0f)) {
        return;
    }
    dt = std::min(dt, 0.05f);
    time += dt;
    advance(player, playerState, dt);
    advance(enemy, enemyState, dt);
    advanceImpulse(player, playerState, dt);
    advanceImpulse(enemy, enemyState, dt);

    if (outcome != Outcome::Fighting) {
        return;
    }

    updatePlayer(input, dt);
    updateEnemy(dt);
    separateFighters(player, enemy);
    resolveAttack(player, playerState, enemy, enemyState, false);
    resolveAttack(enemy, enemyState, player, playerState, true);

    if (enemy.hp <= 0) {
        outcome = Outcome::PlayerWon;
    } else if (player.hp <= 0) {
        outcome = Outcome::PlayerLost;
    }
}

void Game::advance(Fighter& fighter, CombatState& state, float dt) {
    fighter.hitFlash = remaining(fighter.hitFlash, dt);
    fighter.bounceFlash = remaining(fighter.bounceFlash, dt);
    fighter.actionTime += dt;

    if (fighter.actionDuration > 0.0f && fighter.actionTime >= fighter.actionDuration) {
        state = {};
        startAction(fighter, Action::Idle);
    }
}

void Game::updatePlayer(const Input& input, float dt) {
    lightBuffer = input.lightPressed ? attackBufferDuration : remaining(lightBuffer, dt);
    counterBuffer = input.counterPressed && player.charged
        ? attackBufferDuration : remaining(counterBuffer, dt);
    guardWindow = remaining(guardWindow, dt);
    guardCooldown = remaining(guardCooldown, dt);

    if (const AttackProfile* attack = profileFor(player.action)) {
        if (inActiveWindow(player, *attack)) {
            player.position = clampToArena(player.position + player.facing * (attack->lungeSpeed * dt));
        }
        return;
    }
    if (player.action == Action::Stagger) {
        return;
    }

    const bool guarding = input.guardDown || input.guardPressed;
    const Vec2 towardOpponent = normalized(enemy.position - player.position, player.facing);
    const Vec2 movement = normalized(input.move, {});
    const bool moving = lengthSquared(movement) > 0.0f;
    player.facing = guarding || !moving ? towardOpponent : movement;

    if (counterBuffer > 0.0f && player.charged) {
        player.facing = moving ? movement : towardOpponent;
        player.charged = false;
        guardWindow = counterBuffer = lightBuffer = 0.0f;
        playerState = {};
        startAction(player, Action::Counter, counter.duration());
        return;
    }

    if (guarding) {
        if (player.action != Action::Guard) {
            startAction(player, Action::Guard);
        }
        if (input.guardPressed && guardCooldown == 0.0f) {
            guardWindow = parryDuration;
            guardCooldown = parryRearmTime;
        }
        player.position = clampToArena(player.position + movement * (guardSpeed * dt));
        return;
    }

    guardWindow = 0.0f;
    if (player.action == Action::Guard) {
        startAction(player, Action::Idle);
    }
    if (lightBuffer > 0.0f) {
        lightBuffer = 0.0f;
        playerState = {};
        startAction(player, Action::Light, light.duration());
    } else {
        player.position = clampToArena(player.position + movement * (playerSpeed * dt));
    }
}

void Game::updateEnemy(float dt) {
    if (const AttackProfile* attack = profileFor(enemy.action)) {
        if (inActiveWindow(enemy, *attack)) {
            enemy.position = clampToArena(enemy.position + enemy.facing * (attack->lungeSpeed * dt));
        }
        return;
    }
    if (enemy.action == Action::Stagger) {
        return;
    }

    enemyCooldown = remaining(enemyCooldown, dt);
    const Vec2 toPlayer = player.position - enemy.position;
    const float distance = std::sqrt(lengthSquared(toPlayer));
    enemy.facing = normalized(toPlayer, enemy.facing);

    const bool useRush = (enemyAttacks + 1) % 3 == 0;
    const float attackDistance = useRush ? 2.8f : 1.65f;
    if (distance <= attackDistance && enemyCooldown == 0.0f) {
        ++enemyAttacks;
        enemyCooldown = 0.32f;
        enemyState = {};
        startAction(enemy, useRush ? Action::EnemyRush : Action::EnemyJab,
                    useRush ? rush.duration() : jab.duration());
    } else if (distance > 1.42f) {
        const float moveDistance = std::min(enemySpeed * dt, distance - 1.42f);
        enemy.position = clampToArena(enemy.position + enemy.facing * moveDistance);
    }
}

void Game::resolveAttack(Fighter& attacker, CombatState& attackerState,
                         Fighter& defender, CombatState& defenderState, bool defenderIsPlayer) {
    const AttackProfile* attack = profileFor(attacker.action);
    if (!attack || attackerState.attackConnected || attacker.hp <= 0 ||
        defender.hp <= 0 || !inActiveWindow(attacker, *attack)) {
        return;
    }

    const Vec2 difference = defender.position - attacker.position;
    const Vec2 hitDirection = normalized(difference, attacker.facing);
    if (lengthSquared(difference) > attack->reach * attack->reach ||
        dot(attacker.facing, hitDirection) < attack->facingThreshold) {
        return;
    }
    attackerState.attackConnected = true;

    const bool frontGuard = defenderIsPlayer && defender.action == Action::Guard &&
                            dot(defender.facing, hitDirection * -1.0f) >= 0.15f;
    if (frontGuard) {
        if (guardWindow > 0.0f) {
            guardWindow = 0.0f;
            defender.charged = true;
            attackerState = {};
            startAction(attacker, Action::Stagger, 0.62f);
            attacker.hitFlash = 0.12f;
            emit(EventKind::Parry, defender.position);
        } else {
            if (attacker.action == Action::EnemyRush) {
                defender.hp = std::max(0, defender.hp - 1);
                defender.hitFlash = 0.12f;
            }
            defenderState.impulse = hitDirection * 2.4f;
            emit(EventKind::Block, defender.position);
        }
        return;
    }

    const bool launched = attacker.action == Action::Counter;
    defender.hp = std::max(0, defender.hp - attack->damage);
    defender.hitFlash = 0.20f;
    defenderState = {};
    defenderState.impulse = (launched ? attacker.facing : hitDirection) * attack->impulse;
    defenderState.launchMomentum = launched;
    defenderState.canBounce = launched;
    startAction(defender, Action::Stagger, attack->stun);
    emit(launched ? EventKind::Counter : EventKind::Hit, defender.position);
}

void Game::advanceImpulse(Fighter& fighter, CombatState& state, float dt) {
    if (lengthSquared(state.impulse) < 0.36f) {
        state.impulse = {};
        return;
    }

    const Vec2 start = fighter.position;
    const Vec2 delta = state.impulse * dt;
    const Vec2 target = start + delta;
    float travel = 1.0f;
    bool contacted = false;
    bool northWall = false;
    const auto stopAt = [&](float fraction, bool north) {
        if (fraction <= travel) {
            travel = std::max(0.0f, fraction);
            contacted = true;
            northWall = north;
        }
    };

    if (target.x < -positionLimitX) {
        stopAt((-positionLimitX - start.x) / delta.x, false);
    } else if (target.x > positionLimitX) {
        stopAt((positionLimitX - start.x) / delta.x, false);
    }
    if (target.z < -positionLimitZ) {
        stopAt((-positionLimitZ - start.z) / delta.z, true);
    } else if (target.z > positionLimitZ) {
        stopAt((positionLimitZ - start.z) / delta.z, false);
    }

    fighter.position = clampToArena(start + delta * travel);
    if (contacted) {
        if (northWall && state.canBounce) {
            state.canBounce = false;
            state.impulse = {state.impulse.x * 0.78f, -state.impulse.z * 0.72f};
            fighter.bounceFlash = 0.38f;
            fighter.actionDuration = std::max(fighter.actionDuration, fighter.actionTime + 0.35f);
            emit(EventKind::Bounce, {fighter.position.x, -arenaHalfDepth});
        } else {
            if (state.launchMomentum) {
                fighter.bounceFlash = 0.20f;
                emit(EventKind::WallImpact, fighter.position);
            }
            state.impulse = {};
            state.canBounce = false;
            state.launchMomentum = false;
        }
    }

    const float drag = state.launchMomentum ? 1.65f : 7.0f;
    state.impulse = state.impulse * std::exp(-drag * dt);
}

void Game::emit(EventKind kind, Vec2 position) {
    ++event.serial;
    event.kind = kind;
    event.position = position;
}

} // namespace arena
