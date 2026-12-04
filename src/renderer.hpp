#pragma once

#include <memory>
#include <string>

namespace arena {

class Platform;
class Game;

class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool initialize(const Platform& platform);
    void frame(const Game& game, int width, int height, bool title, bool debug);
    bool capture(const std::string& path, int width, int height);
    const std::string& error() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace arena
