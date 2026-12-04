#include "game.hpp"
#include "platform.hpp"
#include "renderer.hpp"

#include <GL/gl.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <string>

namespace {

constexpr float fixedStep = 1.0f / 60.0f;
constexpr wchar_t title[] = L"\u53cd\u51b2\u64c2\u53f0 | Reflection Arena";

arena::Input keyboard(arena::Platform& platform) {
    arena::Input input;
    input.move.x = static_cast<float>(platform.down('D') || platform.down(VK_RIGHT)) -
                   static_cast<float>(platform.down('A') || platform.down(VK_LEFT));
    input.move.z = static_cast<float>(platform.down('S') || platform.down(VK_DOWN)) -
                   static_cast<float>(platform.down('W') || platform.down(VK_UP));
    input.lightPressed = platform.takePressed('J');
    input.guardDown = platform.down('K');
    input.guardPressed = platform.takePressed('K');
    input.counterPressed = platform.takePressed('L');
    return input;
}

bool verifyCombat(arena::Game* preview = nullptr) {
    using namespace arena;
    Game game;
    Input input;
    input.move = {1, 0};
    for (int i = 0; i < 12; ++i) game.step(input,fixedStep);
    if (game.player.position.x <= 0.6f) {
        std::cerr << "FAIL: player movement\n";
        return false;
    }

    game.reset();
    game.enemy.position = {0.0f,0.65f};
    input = {};
    input.lightPressed = true;
    game.step(input,fixedStep);
    for (int i = 0; i < 17; ++i) game.step({},fixedStep);
    if (game.enemy.hp != enemyMaxHp-1) {
        std::cerr << "FAIL: one light attack should land exactly once\n";
        return false;
    }

    game.reset();
    input = {};
    input.guardDown = true;
    for (int i = 0; i < 110 && game.event.kind != EventKind::Block; ++i) game.step(input,fixedStep);
    if (game.event.kind != EventKind::Block || game.player.hp != playerMaxHp || game.player.charged) {
        std::cerr << "FAIL: held guard should block a jab without charging\n";
        return false;
    }

    game.reset();
    bool holdingGuard = false;
    for (int i = 0; i < 120 && !game.player.charged; ++i) {
        const auto timing = attackWindow(game.enemy.action);
        input = {};
        input.guardPressed = !holdingGuard && timing.active > 0.0f && timing.windup-game.enemy.actionTime < 0.065f;
        holdingGuard = holdingGuard || input.guardPressed;
        input.guardDown = holdingGuard;
        game.step(input,fixedStep);
    }
    if (!game.player.charged || game.event.kind != EventKind::Parry || game.player.hp != playerMaxHp) {
        std::cerr << "FAIL: timed guard should charge the counter\n";
        return false;
    }

    input = {};
    input.move = {0,-1};
    input.counterPressed = true;
    game.step(input,fixedStep);
    if (game.player.charged || game.player.action != Action::Counter) {
        std::cerr << "FAIL: recoil should consume one charge\n";
        return false;
    }

    unsigned collisions = 0;
    auto lastSerial = game.event.serial;
    float bouncePosition = 0.0f;
    for (int i = 0; i < 66; ++i) {
        game.step({},fixedStep);
        if (lastSerial != game.event.serial && game.event.kind == EventKind::Bounce) {
            ++collisions;
            bouncePosition = game.enemy.position.z;
            if (preview) *preview = game;
        }
        lastSerial = game.event.serial;
    }
    if (collisions != 1 || bouncePosition > -4.1f || game.enemy.position.z <= bouncePosition + 0.35f ||
        game.enemy.hp >= enemyMaxHp) {
        std::cerr << "FAIL: recoil hit should rebound once from the north wall\n";
        return false;
    }
    std::cout << "Combat checks passed: move, light hit, guard, parry, recoil hit, single wall rebound.\n";
    return true;
}

int reportError(const std::string& error, bool smoke) {
    std::cerr << error << '\n';
    if (!smoke) MessageBoxA(nullptr,error.c_str(),"Reflection Arena",MB_OK | MB_ICONERROR);
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    bool selfTest = false, smoke = false;
    std::string screenshot;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--self-test") selfTest = true;
        else if (arg == "--smoke-test") smoke = true;
        else if (arg == "--screenshot" && i+1 < argc) screenshot = argv[++i];
        else {
            std::cerr << "Usage: ReflectionArena [--self-test | --smoke-test [--screenshot path.bmp]]\n";
            return 2;
        }
    }
    if (!screenshot.empty() && !smoke) {
        std::cerr << "--screenshot requires --smoke-test.\n";
        return 2;
    }
    if (selfTest && !smoke) return verifyCombat() ? 0 : 1;

    arena::Game game;
    if (smoke && !verifyCombat(&game)) return 1;
    arena::Platform platform;
    if (!platform.open(title,1280,768,smoke)) return reportError(platform.error(),smoke);
    arena::Renderer renderer;
    if (!renderer.initialize(platform)) return reportError(renderer.error(),smoke);
    std::cout << "OpenGL " << glGetString(GL_VERSION) << " on " << glGetString(GL_RENDERER) << '\n';
    if (smoke) {
        renderer.frame(game,platform.width(),platform.height(),false,false);
        if (glGetError() != GL_NO_ERROR) return reportError("OpenGL draw failed.",true);
        if (!screenshot.empty() && !renderer.capture(screenshot,platform.width(),platform.height())) {
            return reportError(renderer.error(),true);
        }
        platform.present();
        std::cout << "OpenGL smoke test passed.\n";
        return 0;
    }

    using Clock = std::chrono::steady_clock;
    auto last = Clock::now();
    double accumulator = 0.0;
    bool atTitle = true;
    bool debug = false;
    while (platform.poll()) {
        if (platform.takePressed(VK_ESCAPE)) break;
        if (platform.takePressed(VK_F1)) debug = !debug;
        const bool enter = platform.takePressed(VK_RETURN);
        if (platform.takePressed('R') || (enter && (atTitle || game.outcome != arena::Outcome::Fighting))) {
            game.reset();
            atTitle = false;
            accumulator = 0.0;
            keyboard(platform);
        }

        const auto now = Clock::now();
        const double frameTime = std::min(std::chrono::duration<double>(now - last).count(),0.10);
        last = now;
        if (platform.width() <= 0 || platform.height() <= 0) {
            accumulator = 0.0;
            Sleep(16);
            continue;
        }
        if (!atTitle && game.outcome == arena::Outcome::Fighting) {
            accumulator += frameTime;
            while (accumulator >= fixedStep && game.outcome == arena::Outcome::Fighting) {
                game.step(keyboard(platform),fixedStep);
                accumulator -= fixedStep;
            }
        }
        renderer.frame(game,platform.width(),platform.height(),atTitle,debug);
        platform.present();
        Sleep(1);
    }
    return 0;
}
