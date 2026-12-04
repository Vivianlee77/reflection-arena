#pragma once

#include <cstdint>

namespace arena {

inline constexpr float arenaHalfWidth = 7.15f;
inline constexpr float arenaHalfDepth = 4.8f;
inline constexpr float fighterRadius = 0.48f;
inline constexpr int playerMaxHp = 6;
inline constexpr int enemyMaxHp = 9;

struct Vec2 {
    float x{};
    float z{};
};

enum class Action { Idle, Light, Counter, EnemyJab, EnemyRush, Guard, Stagger };
enum class Outcome { Fighting, PlayerWon, PlayerLost };
enum class EventKind { None, Hit, Block, Parry, Counter, Bounce, WallImpact };

struct AttackWindow {
    float windup{}, active{}, reach{};
};

AttackWindow attackWindow(Action action);

struct Input {
    Vec2 move{};
    bool lightPressed{};
    bool guardDown{};
    bool guardPressed{};
    bool counterPressed{};
};

struct Fighter {
    Vec2 position{};
    Vec2 facing{0.0f, 1.0f};
    int hp{};
    Action action{Action::Idle};
    float actionTime{};
    float actionDuration{};
    float hitFlash{};
    float bounceFlash{};
    bool charged{};
};

struct Event {
    std::uint64_t serial{};
    EventKind kind{EventKind::None};
    Vec2 position{};
};

class Game {
public:
    Fighter player;
    Fighter enemy;
    Event event;
    Outcome outcome{Outcome::Fighting};
    float time{};

    Game();
    void reset();
    void step(const Input& input, float dt);

private:
    struct CombatState {
        Vec2 impulse{};
        bool launchMomentum{};
        bool canBounce{};
        bool attackConnected{};
    };

    CombatState playerState;
    CombatState enemyState;
    float guardWindow{};
    float guardCooldown{};
    float lightBuffer{};
    float counterBuffer{};
    float enemyCooldown{};
    int enemyAttacks{};

    void updatePlayer(const Input& input, float dt);
    void updateEnemy(float dt);
    void advance(Fighter& fighter, CombatState& state, float dt);
    void advanceImpulse(Fighter& fighter, CombatState& state, float dt);
    void resolveAttack(Fighter& attacker, CombatState& attackerState,
                       Fighter& defender, CombatState& defenderState, bool defenderIsPlayer);
    void emit(EventKind kind, Vec2 position);
};

} // namespace arena
