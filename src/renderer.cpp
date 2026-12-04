#include "renderer.hpp"

#include "game.hpp"
#include "platform.hpp"

#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string_view>
#include <vector>

namespace arena {
namespace {

constexpr float pi = 3.14159265f;
constexpr GLenum vertexShader = 0x8B31, fragmentShader = 0x8B30;
constexpr GLenum compileStatus = 0x8B81, linkStatus = 0x8B82;
constexpr GLenum arrayBuffer = 0x8892, staticDraw = 0x88E4, streamDraw = 0x88E0;

#define ARENA_GL_FUNCTIONS(X) \
    X(CreateShader, GLuint, GLenum) \
    X(ShaderSource, void, GLuint, GLsizei, const char* const*, const GLint*) \
    X(CompileShader, void, GLuint) \
    X(GetShaderiv, void, GLuint, GLenum, GLint*) \
    X(GetShaderInfoLog, void, GLuint, GLsizei, GLsizei*, char*) \
    X(DeleteShader, void, GLuint) \
    X(CreateProgram, GLuint, void) \
    X(AttachShader, void, GLuint, GLuint) \
    X(LinkProgram, void, GLuint) \
    X(GetProgramiv, void, GLuint, GLenum, GLint*) \
    X(GetProgramInfoLog, void, GLuint, GLsizei, GLsizei*, char*) \
    X(UseProgram, void, GLuint) \
    X(DeleteProgram, void, GLuint) \
    X(GetUniformLocation, GLint, GLuint, const char*) \
    X(UniformMatrix4fv, void, GLint, GLsizei, GLboolean, const GLfloat*) \
    X(Uniform4f, void, GLint, GLfloat, GLfloat, GLfloat, GLfloat) \
    X(Uniform2f, void, GLint, GLfloat, GLfloat) \
    X(Uniform1f, void, GLint, GLfloat) \
    X(GenVertexArrays, void, GLsizei, GLuint*) \
    X(BindVertexArray, void, GLuint) \
    X(DeleteVertexArrays, void, GLsizei, const GLuint*) \
    X(GenBuffers, void, GLsizei, GLuint*) \
    X(BindBuffer, void, GLenum, GLuint) \
    X(BufferData, void, GLenum, std::ptrdiff_t, const void*, GLenum) \
    X(DeleteBuffers, void, GLsizei, const GLuint*) \
    X(EnableVertexAttribArray, void, GLuint) \
    X(VertexAttribPointer, void, GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)

struct Gl {
#define ARENA_GL_FIELD(name, type, ...) type (APIENTRY* name)(__VA_ARGS__) = nullptr;
    ARENA_GL_FUNCTIONS(ARENA_GL_FIELD)
#undef ARENA_GL_FIELD

    bool load(const Platform& platform, std::string& error) {
#define ARENA_GL_LOAD(name, type, ...) \
        name = reinterpret_cast<decltype(name)>(platform.glProc("gl" #name)); \
        if (!name) { error = "Missing OpenGL entry point: gl" #name; return false; }
        ARENA_GL_FUNCTIONS(ARENA_GL_LOAD)
#undef ARENA_GL_LOAD
        return true;
    }
};
#undef ARENA_GL_FUNCTIONS

struct V3 { float x, y, z; };
struct Color { float r, g, b, a = 1.0f; };
using Mat = std::array<float, 16>;

const Color ice{0.16f, 0.85f, 0.94f};
const Color ember{1.0f, 0.37f, 0.26f};
const Color amber{1.0f, 0.72f, 0.24f};
const Color ink{0.035f, 0.054f, 0.078f};
const Color line{0.17f, 0.25f, 0.32f};
const Color muted{0.55f, 0.65f, 0.72f};
const Color white{0.88f, 0.95f, 0.97f};

Color tinted(Color a, float multiplier, float alpha = 1.0f) {
    return {a.r * multiplier, a.g * multiplier, a.b * multiplier, alpha};
}

Mat identity() {
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

Mat operator*(const Mat& a, const Mat& b) {
    Mat result{};
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            for (int i = 0; i < 4; ++i) {
                result[column * 4 + row] += a[i * 4 + row] * b[column * 4 + i];
            }
        }
    }
    return result;
}

Mat shift(V3 v) {
    Mat out = identity();
    out[12] = v.x; out[13] = v.y; out[14] = v.z;
    return out;
}

Mat scale(V3 v) {
    Mat out = identity();
    out[0] = v.x; out[5] = v.y; out[10] = v.z;
    return out;
}

Mat yaw(float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    return {c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, 0, 0, 0, 1};
}

Mat pitch(float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    return {1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, 0, 0, 0, 1};
}

V3 cross(V3 a, V3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

V3 normal(V3 v) {
    const float n = std::sqrt(dot(v, v));
    return {v.x / n, v.y / n, v.z / n};
}

Mat lookAt(V3 eye, V3 target) {
    const V3 f = normal({target.x - eye.x, target.y - eye.y, target.z - eye.z});
    const V3 s = normal(cross(f, {0, 1, 0}));
    const V3 u = cross(s, f);
    return {s.x, u.x, -f.x, 0, s.y, u.y, -f.y, 0, s.z, u.z, -f.z, 0,
            -dot(s, eye), -dot(u, eye), dot(f, eye), 1};
}

Mat perspective(float aspect) {
    const float f = 1.0f / std::tan(21.0f * pi / 180.0f);
    constexpr float nearZ = 0.1f, farZ = 65.0f;
    return {f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (farZ + nearZ) / (nearZ - farZ), -1,
            0, 0, 2.0f * farZ * nearZ / (nearZ - farZ), 0};
}

struct Vertex { V3 pos, n; };
struct UiVertex { float x, y; Color color; };
struct Mesh { GLuint vao{}, vbo{}; GLsizei count{}; };

std::vector<Vertex> cubeVertices() {
    constexpr float h = 0.5f;
    const V3 a{-h,-h,-h}, b{h,-h,-h}, c{h,h,-h}, d{-h,h,-h};
    const V3 e{-h,-h,h}, f{h,-h,h}, g{h,h,h}, j{-h,h,h};
    std::vector<Vertex> out;
    const auto face = [&](V3 v0, V3 v1, V3 v2, V3 v3, V3 n) {
        for (const auto v : {v0, v1, v2, v0, v2, v3}) out.push_back({v, n});
    };
    face(e, f, g, j, {0,0,1}); face(b, a, d, c, {0,0,-1});
    face(f, b, c, g, {1,0,0}); face(a, e, j, d, {-1,0,0});
    face(j, g, c, d, {0,1,0}); face(a, b, f, e, {0,-1,0});
    return out;
}

std::vector<Vertex> circleVertices(float inner, float arc = 2.0f * pi) {
    std::vector<Vertex> out;
    constexpr int segments = 48;
    const auto point = [](float angle, float radius) {
        return Vertex{{std::sin(angle) * radius, 0, std::cos(angle) * radius}, {0, 1, 0}};
    };
    for (int i = 0; i < segments; ++i) {
        const float a = arc * (static_cast<float>(i) / segments - 0.5f);
        const float b = a + arc / segments;
        out.insert(out.end(), {point(a, inner), point(a, 1), point(b, 1),
                               point(a, inner), point(b, 1), point(b, inner)});
    }
    return out;
}

constexpr const char* sceneVertex = R"GLSL(#version 330 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, viewProjection;
out vec3 worldPosition, worldNormal;
void main() {
    vec4 p = model * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = normalize(mat3(transpose(inverse(model))) * normal);
    gl_Position = viewProjection * p;
})GLSL";

constexpr const char* sceneFragment = R"GLSL(#version 330 core
in vec3 worldPosition, worldNormal;
uniform vec4 base;
uniform float emission;
out vec4 color;
void main() {
    vec3 n = normalize(worldNormal);
    float key = max(dot(n, normalize(vec3(-0.5, 0.88, 0.6))), 0.0);
    float fill = max(dot(n, normalize(vec3(0.8, 0.35, -0.75))), 0.0);
    float edge = max(0.0, 1.0 - abs(worldPosition.z + 4.8) / 3.8);
    vec3 light = vec3(0.46, 0.53, 0.63) + key * vec3(0.62, 0.56, 0.50)
                   + fill * vec3(0.11, 0.20, 0.25);
    vec3 lit = base.rgb * light + vec3(0.015, 0.065, 0.095) * edge;
    color = vec4(mix(lit, base.rgb, emission), base.a);
})GLSL";

constexpr const char* uiVertex = R"GLSL(#version 330 core
layout(location=0) in vec2 position;
layout(location=1) in vec4 tint;
uniform vec2 viewport;
out vec4 vertexColor;
void main() {
    gl_Position = vec4(position.x * 2.0 / viewport.x - 1.0,
                       1.0 - position.y * 2.0 / viewport.y, 0.0, 1.0);
    vertexColor = tint;
})GLSL";

constexpr const char* uiFragment = R"GLSL(#version 330 core
in vec4 vertexColor;
out vec4 color;
void main() { color = vertexColor; }
)GLSL";

constexpr unsigned char glyphs[][7] = {
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31}, // 0 1 2
    {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,4,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14},
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14}, // A B C
    {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4}, {17,17,17,21,21,27,17}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    {0,0,0,31,0,0,0}, {0,0,4,0,0,4,0}, {1,1,2,4,8,16,16}, {0,0,0,0,0,0,4}
};

int glyphIndex(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'Z') return 10 + ch - 'A';
    switch (ch) {
    case '-': return 36;
    case ':': return 37;
    case '/': return 38;
    case '.': return 39;
    default: return -1;
    }
}

struct Canvas {
    std::vector<UiVertex> vertices;

    void rect(float x, float y, float w, float h, Color c) {
        if (w <= 0 || h <= 0) return;
        const UiVertex a{x, y, c}, b{x+w, y, c}, d{x, y+h, c}, e{x+w, y+h, c};
        vertices.insert(vertices.end(), {a, b, e, a, e, d});
    }

    void text(float x, float y, std::string_view value, float s, Color c) {
        for (const char ch : value) {
            const int index = glyphIndex(ch);
            if (index >= 0) {
                for (int row = 0; row < 7; ++row) {
                    for (int col = 0; col < 5; ++col) {
                        if (glyphs[index][row] & (16 >> col)) rect(x + col*s, y + row*s, s, s, c);
                    }
                }
            }
            x += 6 * s;
        }
    }

    void center(float x, float y, std::string_view value, float s, Color c) {
        text(x - (6 * value.size() - 1) * s * 0.5f, y, value, s, c);
    }
};

} // namespace

struct Renderer::Impl {
    Gl gl;
    Mesh cube, disk, ring, sector;
    GLuint scene{}, ui{}, uiVao{}, uiVbo{};
    GLint modelLoc{}, viewLoc{}, colorLoc{}, emissionLoc{}, viewportLoc{};
    std::string error;
    Canvas canvas;
    std::uint64_t previousEvent{};
    float eventTime{-20.0f};
    float lastTime{-1.0f};
    Vec2 lastPlayer{}, lastEnemy{};
    float walkPlayer{}, walkEnemy{};

    ~Impl() {
        for (const auto& mesh : {cube, disk, ring, sector}) {
            if (mesh.vbo) gl.DeleteBuffers(1, &mesh.vbo);
            if (mesh.vao) gl.DeleteVertexArrays(1, &mesh.vao);
        }
        if (uiVbo) gl.DeleteBuffers(1, &uiVbo);
        if (uiVao) gl.DeleteVertexArrays(1, &uiVao);
        if (scene) gl.DeleteProgram(scene);
        if (ui) gl.DeleteProgram(ui);
    }

    GLuint compile(GLenum type, const char* code) {
        const GLuint shader = gl.CreateShader(type);
        gl.ShaderSource(shader, 1, &code, nullptr);
        gl.CompileShader(shader);
        GLint ok = 0;
        gl.GetShaderiv(shader, compileStatus, &ok);
        if (ok) return shader;
        char log[2048]{};
        gl.GetShaderInfoLog(shader, sizeof(log), nullptr, log);
        error = std::string("Shader compile error: ") + log;
        gl.DeleteShader(shader);
        return 0;
    }

    GLuint program(const char* vertex, const char* fragment) {
        const GLuint vs = compile(vertexShader, vertex);
        if (!vs) return 0;
        const GLuint fs = compile(fragmentShader, fragment);
        if (!fs) { gl.DeleteShader(vs); return 0; }
        const GLuint value = gl.CreateProgram();
        gl.AttachShader(value, vs);
        gl.AttachShader(value, fs);
        gl.LinkProgram(value);
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);
        GLint ok = 0;
        gl.GetProgramiv(value, linkStatus, &ok);
        if (ok) return value;
        char log[2048]{};
        gl.GetProgramInfoLog(value, sizeof(log), nullptr, log);
        error = std::string("Shader link error: ") + log;
        gl.DeleteProgram(value);
        return 0;
    }

    Mesh upload(const std::vector<Vertex>& vertices) {
        Mesh mesh;
        mesh.count = static_cast<GLsizei>(vertices.size());
        gl.GenVertexArrays(1, &mesh.vao);
        gl.GenBuffers(1, &mesh.vbo);
        gl.BindVertexArray(mesh.vao);
        gl.BindBuffer(arrayBuffer, mesh.vbo);
        gl.BufferData(arrayBuffer, vertices.size() * sizeof(Vertex), vertices.data(), staticDraw);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
        gl.EnableVertexAttribArray(1);
        gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, n)));
        return mesh;
    }

    bool initialize(const Platform& platform) {
        if (!gl.load(platform, error)) return false;
        scene = program(sceneVertex, sceneFragment);
        if (!scene) return false;
        ui = program(uiVertex, uiFragment);
        if (!ui) return false;
        modelLoc = gl.GetUniformLocation(scene, "model");
        viewLoc = gl.GetUniformLocation(scene, "viewProjection");
        colorLoc = gl.GetUniformLocation(scene, "base");
        emissionLoc = gl.GetUniformLocation(scene, "emission");
        viewportLoc = gl.GetUniformLocation(ui, "viewport");
        cube = upload(cubeVertices());
        disk = upload(circleVertices(0));
        ring = upload(circleVertices(0.91f));
        sector = upload(circleVertices(0.85f, 1.55f));
        gl.GenVertexArrays(1, &uiVao);
        gl.GenBuffers(1, &uiVbo);
        gl.BindVertexArray(uiVao);
        gl.BindBuffer(arrayBuffer, uiVbo);
        gl.EnableVertexAttribArray(0);
        gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVertex), nullptr);
        gl.EnableVertexAttribArray(1);
        gl.VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(UiVertex), reinterpret_cast<void*>(offsetof(UiVertex, color)));
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        if (glGetError() == GL_NO_ERROR) return true;
        error = "OpenGL setup failed while uploading meshes or HUD buffers.";
        return false;
    }

    void draw(const Mesh& mesh, const Mat& model, Color color, float emission = 0.0f) {
        gl.UniformMatrix4fv(modelLoc, 1, GL_FALSE, model.data());
        gl.Uniform4f(colorLoc, color.r, color.g, color.b, color.a);
        gl.Uniform1f(emissionLoc, emission);
        gl.BindVertexArray(mesh.vao);
        glDrawArrays(GL_TRIANGLES, 0, mesh.count);
    }

    void box(V3 pos, V3 size, Color color, float emission = 0.0f) {
        draw(cube, shift(pos) * scale(size), color, emission);
    }

    void part(const Mat& root, V3 pos, V3 size, Color color, float emission = 0.0f) {
        draw(cube, root * shift(pos) * scale(size), color, emission);
    }

    void stage(float time) {
        const float w = arenaHalfWidth, d = arenaHalfDepth;
        const Color platform{0.12f, 0.17f, 0.23f};
        const Color seam{0.16f, 0.23f, 0.28f};
        box({0,-0.72f,0}, {2*w+0.2f,0.28f,2*d+0.3f}, {0.09f,0.13f,0.18f});
        box({0,-0.36f,0}, {2*w+0.54f,0.74f,2*d+0.53f}, platform);
        box({0,-0.19f,d+0.267f}, {2*w+0.35f,0.027f,0.012f}, tinted(ice,0.67f), 1);
        for (int i = -7; i <= 7; ++i) box({static_cast<float>(i),0.013f,0}, {0.013f,0.008f,2*d}, seam);
        for (int i = -4; i <= 4; ++i) box({0,0.014f,static_cast<float>(i)}, {2*w,0.008f,0.013f}, seam);
        draw(ring, shift({0,0.026f,0}) * scale({1.65f,1,1.65f}), {0.31f,0.42f,0.50f});
        box({0,0.032f,0}, {0.48f,0.01f,0.026f}, seam);
        box({0,0.033f,0}, {0.026f,0.01f,0.48f}, seam);

        for (const float side : {-1.0f, 1.0f}) {
            box({side*w,0.18f,0}, {0.22f,0.34f,2*d}, {0.23f,0.30f,0.37f});
            for (int i = -3; i <= 3; ++i) {
                box({side*(w-0.105f),0.37f,i*1.31f}, {0.16f,0.04f,0.45f}, tinted(amber,0.67f), 0.8f);
            }
        }
        box({0,0.13f,d}, {2*w,0.25f,0.22f}, {0.24f,0.32f,0.38f});
        box({0,0.30f,-d}, {2*w,0.58f,0.22f}, {0.10f,0.22f,0.29f});
        box({0,0.055f,-d+0.22f}, {2*w-0.9f,0.052f,0.075f}, ice, 0.95f);
        for (int i = -8; i <= 8; ++i) {
            const float x = i * 0.79f;
            const float light = 0.79f + 0.19f * std::sin(time * 3.0f + i * 0.48f);
            box({x,0.36f,-d+0.124f}, {0.63f,0.23f,0.034f}, tinted(ice,light), 0.85f);
            box({x,0.68f,-d}, {0.08f,0.14f,0.27f}, {0.31f,0.44f,0.49f});
        }
        for (const float x : {-w, w}) {
            for (const float z : {-d,d}) {
                box({x,0.21f,z}, {0.56f,0.72f,0.56f}, {0.22f,0.29f,0.35f});
                box({x,0.58f,z}, {0.45f,0.037f,0.45f}, z<0 ? ice : amber, 0.92f);
            }
        }
    }

    void fighter(const Fighter& f, Color theme, float time, float walk, bool debug) {
        const float x = f.position.x, z = f.position.z;
        const float angle = std::atan2(f.facing.x, f.facing.z);
        const float p = f.actionDuration > 0 ? std::clamp(f.actionTime / f.actionDuration, 0.0f, 1.0f) : 0.0f;
        const AttackWindow attack = attackWindow(f.action);
        const bool attacking = attack.active > 0.0f;
        const bool guard = f.action == Action::Guard;
        const bool hurt = f.action == Action::Stagger;
        const float walkAngle = std::sin(time * 14.0f) * 0.34f * walk;
        const float wind = attacking ? attack.windup / f.actionDuration : 0.28f;
        const float extend = attacking ? (p < wind ? -p / wind * 0.31f : std::max(0.0f, 1.0f - (p - wind) * 2.55f)) : 0;
        const Color dark{0.075f,0.105f,0.15f};
        const Color armor = f.hitFlash > 0.0f ? white : tinted(theme,0.83f);
        const Color metal{0.38f,0.48f,0.56f};

        draw(disk, shift({x+0.13f,0.031f,z+0.16f}) * scale({0.82f,1,0.60f}), {0.015f,0.028f,0.041f,0.63f}, 1);
        draw(ring, shift({x,0.041f,z}) * scale({0.70f,1,0.70f}), tinted(theme,0.76f), 1);
        if (f.charged) draw(ring, shift({x,0.046f,z}) * scale({0.92f,1,0.92f}), tinted(ice,0.87f), 1);
        if (attacking) {
            const bool enemyWarning = f.action == Action::EnemyJab || f.action == Action::EnemyRush;
            const bool imminent = f.actionTime >= attack.windup - 0.13f;
            const Color warning = enemyWarning ? (imminent ? white : amber) : theme;
            const Mat mark = shift({x,0.053f,z}) * yaw(angle) * scale({attack.reach,1,attack.reach});
            if (f.actionTime < attack.windup + attack.active) {
                draw(sector, mark, tinted(warning,0.90f, imminent ? 0.95f : 0.59f), 1);
            }
        }
        if (debug) {
            draw(ring, shift({x,0.063f,z}) * scale({fighterRadius,1,fighterRadius}), {1.0f,0.16f,0.73f}, 1);
            part(shift({x,0.068f,z}) * yaw(angle), {0,0,0.65f}, {0.035f,0.014f,1.3f}, white, 1);
        }

        const float bob = std::abs(walkAngle) * 0.10f + std::sin(time * 3.7f) * 0.018f;
        const Mat root = shift({x,bob,z}) * yaw(angle) * pitch(hurt ? -0.23f : 0.0f);
        const Mat torso = root * shift({0,1.15f,0}) * pitch(-extend * 0.18f + (guard ? -0.15f : 0));
        part(torso,{0,-0.28f,0},{0.58f,0.27f,0.44f},dark);
        part(torso,{0,0.08f,0},{0.83f,0.57f,0.48f},armor);
        part(torso,{0,0.12f,0.27f},{0.61f,0.27f,0.14f},dark);
        part(torso,{0,0.12f,0.354f},{0.28f,0.065f,0.026f},theme,1);
        part(torso,{0,0.52f,0.01f},{0.56f,0.35f,0.43f},metal);
        part(torso,{0,0.53f,0.247f},{0.48f,0.14f,0.044f},dark);
        part(torso,{0,0.53f,0.273f},{0.40f,0.049f,0.022f},theme,1);
        for (const float side : {-1.0f, 1.0f}) {
            const Mat leg = root * shift({0.22f*side,0.76f,0}) * pitch(walkAngle*side);
            part(leg,{0,-0.16f,0},{0.28f,0.34f,0.31f},metal);
            part(leg,{0,-0.43f,0.01f},{0.31f,0.32f,0.34f},dark);
            part(leg,{0,-0.66f,0.095f},{0.36f,0.18f,0.52f},armor);

            const float swing = side > 0 ? 1.08f * extend : 0.31f * extend;
            const Mat arm = torso * shift({0.54f*side,0.21f,guard ? 0.17f : 0.0f}) *
                            pitch(-0.15f - swing - (guard ? 0.95f : 0.0f) - walkAngle*side*0.55f);
            part(arm,{0,-0.015f,0},{0.34f,0.29f,0.46f},armor);
            part(arm,{0,-0.28f,0},{0.23f,0.34f,0.27f},dark);
            part(arm,{0,-0.53f,0.035f},{0.35f,0.23f,0.36f},metal);
            part(arm,{0,-0.53f,0.233f},{0.25f,0.071f,0.025f},theme,0.8f);
        }
        if (guard) {
            const Color shield = f.charged ? ice : tinted(theme,0.65f);
            part(root,{0,1.05f,0.66f},{0.80f,0.51f,0.028f},tinted(shield,1.0f,0.25f),1);
            part(root,{0,1.31f,0.68f},{0.88f,0.032f,0.06f},shield,1);
        }
    }

    void sparks(const Game& game, float age) {
        if (age < 0 || age > 0.57f || game.event.kind == EventKind::None) return;
        const auto kind = game.event.kind;
        const Color c = kind == EventKind::Parry || kind == EventKind::Counter || kind == EventKind::Bounce ? ice : amber;
        for (int i = 0; i < 15; ++i) {
            const float angle = i * 2.399963f + 0.12f * static_cast<float>(game.event.serial % 10);
            const float speed = 1.40f + static_cast<float>(i % 5) * 0.72f;
            const float height = 0.52f + (i % 4) * 0.16f + age * 2.5f - age * age * 5.5f;
            const float r = std::max(0.024f,0.104f - age*0.13f);
            box({game.event.position.x + std::cos(angle)*speed*age, height,
                 game.event.position.z + std::sin(angle)*speed*age}, {r,r,r}, tinted(c,1,1-age/0.58f), 1);
        }
    }

    void hud(const Game& game, float width, float height, bool title, bool debug, float age);
    void frame(const Game& game, int width, int height, bool title, bool debug);
};

void Renderer::Impl::hud(const Game& game, float width, float height, bool title, bool debug, float age) {
    canvas.vertices.clear();
    const float mid = width * 0.5f;

    const auto health = [&](float x, bool playerSide, std::string_view name, int hp, int maximum, Color color) {
        canvas.rect(x,28,316,71,{ink.r,ink.g,ink.b,0.96f});
        canvas.rect(x,28,316,1,line);
        canvas.rect(x + (playerSide ? 0 : 313),28,3,71,color);
        canvas.text(x+17,43,name,2.4f,white);
        canvas.text(x+259,46,std::to_string(hp) + "/" + std::to_string(maximum),1.75f,muted);
        const float cell = 282.0f / maximum;
        for (int i = 0; i < maximum; ++i) {
            const int slot = playerSide ? i : maximum - 1 - i;
            const float px = x + 17 + slot * cell;
            canvas.rect(px,72,cell-3,11,i<hp ? tinted(color,0.83f) : tinted(line,0.65f));
            if (i<hp) canvas.rect(px,72,cell-3,2,color);
        }
    };
    health(28,true,"PLAYER",game.player.hp,playerMaxHp,ice);
    health(width-344,false,"RIVAL",game.enemy.hp,enemyMaxHp,ember);
    canvas.center(mid,35,"REFLECTION ARENA",2.0f,white);
    const int seconds = static_cast<int>(game.time);
    const std::string elapsed = std::to_string(seconds / 60) + ":" +
        (seconds % 60 < 10 ? "0" : "") + std::to_string(seconds % 60);
    canvas.center(mid,59,elapsed,3.0f,muted);

    const float footer = height - 69.0f;
    canvas.rect(mid-439,footer,878,48,{ink.r,ink.g,ink.b,0.95f});
    canvas.rect(mid-439,footer,878,1,line);
    const auto key = [&](float x, std::string_view letters, std::string_view label, Color color) {
        const float keyWidth = 16 + static_cast<float>(letters.size()) * 12;
        canvas.rect(x,footer+12,keyWidth,23,tinted(color,0.22f));
        canvas.rect(x,footer+12,keyWidth,1,tinted(color,0.74f));
        canvas.center(x+keyWidth/2,footer+17,letters,1.55f,color);
        canvas.text(x+keyWidth+9,footer+17,label,1.55f,white);
    };
    key(mid-416,"WASD","MOVE",muted);
    key(mid-246,"J","STRIKE",muted);
    key(mid-113,"K","GUARD",game.player.action == Action::Guard ? ice : muted);
    key(mid+17,"L",game.player.charged ? "RECOIL READY" : "RECOIL",game.player.charged ? ice : muted);
    key(mid+212,"R","RESET",muted);
    key(mid+324,"F1","DEBUG",debug ? ice : muted);

    if (debug) canvas.text(29,109,"SIM 60 HZ / COLLISION DISPLAY",1.35f,amber);
    if (age < 1.20f && game.event.kind != EventKind::None) {
        std::string_view label;
        Color c = ice;
        switch (game.event.kind) {
        case EventKind::Parry: label="PERFECT GUARD"; break;
        case EventKind::Counter: label="RECOIL STRIKE"; break;
        case EventKind::Bounce: label="WALL REBOUND"; break;
        case EventKind::Block: label="GUARDED"; c=muted; break;
        case EventKind::WallImpact: label="WALL IMPACT"; c=amber; break;
        default: break;
        }
        if (!label.empty()) {
            canvas.rect(mid-121,108,242,32,{ink.r,ink.g,ink.b,0.93f});
            canvas.rect(mid-121,108,242,1,tinted(c,0.7f));
            canvas.center(mid,118,label,1.8f,c);
        }
    }

    if (title || game.outcome != Outcome::Fighting) {
        const float y = height * 0.5f - 119;
        const Color accent = game.outcome == Outcome::PlayerLost ? ember : ice;
        canvas.rect(0,0,width,height,{0.020f,0.030f,0.049f,0.48f});
        canvas.rect(mid-278,y,556,238,{ink.r,ink.g,ink.b,0.98f});
        canvas.rect(mid-278,y,556,2,accent);
        canvas.rect(mid-278,y+238,556,1,line);
        canvas.center(mid,y+28,title ? "TRAINING MATCH" : "MATCH COMPLETE",1.6f,accent);
        const std::string_view heading = title ? "REFLECTION ARENA" :
            (game.outcome == Outcome::PlayerWon ? "YOU WIN" : "YOU LOSE");
        canvas.center(mid,y+55,heading,4.4f,white);
        if (title) {
            canvas.center(mid,y+112,"HOLD K WHEN THE RIVAL WARNING FLASHES",1.6f,muted);
            canvas.center(mid,y+138,"THEN PRESS L TO HIT TOWARD THE CYAN WALL",1.6f,muted);
        } else {
            canvas.center(mid,y+120,"RETURN TO THE ARENA FOR ANOTHER ROUND",1.55f,muted);
        }
        canvas.rect(mid-103,y+174,206,34,tinted(accent,0.19f));
        canvas.rect(mid-103,y+174,206,1,accent);
        canvas.center(mid,y+185,title ? "ENTER / START" : "ENTER / REMATCH",1.7f,accent);
    }

    glDisable(GL_DEPTH_TEST);
    gl.UseProgram(ui);
    gl.Uniform2f(viewportLoc,width,height);
    gl.BindVertexArray(uiVao);
    gl.BindBuffer(arrayBuffer,uiVbo);
    gl.BufferData(arrayBuffer,canvas.vertices.size()*sizeof(UiVertex),canvas.vertices.data(),streamDraw);
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(canvas.vertices.size()));
}

void Renderer::Impl::frame(const Game& game, int width, int height, bool title, bool debug) {
    if (width <= 0 || height <= 0) return;
    if (game.time < lastTime) {
        walkPlayer = walkEnemy = 0.0f;
        lastTime = -1.0f;
        eventTime = -20.0f;
    }
    if (previousEvent != game.event.serial) {
        previousEvent = game.event.serial;
        eventTime = game.time;
    }
    const float age = game.time - eventTime;
    if (game.time > lastTime) {
        const float dt = game.time - lastTime;
        const auto movement = [dt](Vec2 prev, Vec2 now) {
            return std::clamp(std::hypot(now.x - prev.x, now.z - prev.z) / (dt * 3.5f),0.0f,1.0f);
        };
        walkPlayer += (movement(lastPlayer,game.player.position)-walkPlayer)*0.30f;
        walkEnemy += (movement(lastEnemy,game.enemy.position)-walkEnemy)*0.30f;
        lastPlayer = game.player.position;
        lastEnemy = game.enemy.position;
        lastTime = game.time;
    }

    glViewport(0,0,width,height);
    glClearColor(0.042f,0.064f,0.093f,1);
    glEnable(GL_DEPTH_TEST);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl.UseProgram(scene);
    const float aspect = static_cast<float>(width) / height;
    const float distance = std::max(1.0f, 1.56f / aspect);
    const Mat camera = perspective(aspect) * lookAt({0,12.5f*distance,14.5f*distance},{0,0.18f,0});
    gl.UniformMatrix4fv(viewLoc,1,GL_FALSE,camera.data());
    stage(game.time);
    fighter(game.enemy,ember,game.time,walkEnemy,debug);
    fighter(game.player,ice,game.time,walkPlayer,debug);
    sparks(game,age);
    const float unit = std::min(width / 1280.0f,height / 720.0f);
    hud(game,width/unit,height/unit,title,debug,age);
}

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {}
Renderer::~Renderer() = default;

bool Renderer::initialize(const Platform& platform) { return impl_->initialize(platform); }

void Renderer::frame(const Game& game, int width, int height, bool title, bool debug) {
    impl_->frame(game,width,height,title,debug);
}

bool Renderer::capture(const std::string& path, int width, int height) {
    const int stride = (width*3 + 3) & ~3;
    std::vector<unsigned char> pixels(static_cast<std::size_t>(stride) * height);
    glPixelStorei(GL_PACK_ALIGNMENT,4);
    glReadBuffer(GL_BACK);
    constexpr GLenum bgr = 0x80E0;
    glReadPixels(0,0,width,height,bgr,GL_UNSIGNED_BYTE,pixels.data());
    if (glGetError() != GL_NO_ERROR) {
        impl_->error = "Failed to read the OpenGL back buffer.";
        return false;
    }
    std::array<unsigned char,54> header{};
    const auto put32 = [&](int offset, std::uint32_t n) {
        for (int i=0;i<4;++i) header[offset+i] = static_cast<unsigned char>(n >> (i*8));
    };
    header[0]='B'; header[1]='M';
    put32(2,static_cast<std::uint32_t>(header.size() + pixels.size()));
    put32(10,static_cast<std::uint32_t>(header.size()));
    put32(14,40);
    put32(18,width);
    put32(22,height);
    header[26]=1; header[28]=24;
    put32(34,static_cast<std::uint32_t>(pixels.size()));
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(header.data()),static_cast<std::streamsize>(header.size()));
    out.write(reinterpret_cast<const char*>(pixels.data()),static_cast<std::streamsize>(pixels.size()));
    if (out) return true;
    impl_->error = "Could not write screenshot: " + path;
    return false;
}

const std::string& Renderer::error() const { return impl_->error; }

} // namespace arena
