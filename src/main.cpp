#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include "Shader.h"
#include "Camera.h"
#include "scene.h"
#include "texture.h"

namespace
{
const int   SCR_W = 1280;
const int   SCR_H = 800;
const float EYE_HEIGHT = 1.62f;
const float BODY_RADIUS = 0.34f;
const int   MAX_GPU_LIGHTS = 10;

GLFWwindow* gWindow = nullptr;
int         gWinW = SCR_W;
int         gWinH = SCR_H;

Camera gCamera;
Scene  gScene;
Textures gTex;
uint32_t gSeed = 0;

Shader* gSceneShader = nullptr;
Shader* gUiShader = nullptr;

unsigned gSceneVao = 0, gSceneVbo = 0;
unsigned gMapVao = 0, gMapVbo = 0;
int      gMapVertexCount = 0;
unsigned gMarkerVao = 0, gMarkerVbo = 0;

float gLastX = 0.0f, gLastY = 0.0f;
bool  gFirstMouse = true;
bool  gShowMap = true;

float gBobPhase = 0.0f;
float gBobWeight = 0.0f;
bool  gMoving = false;

float gFps = 0.0f;
float gFpsAccum = 0.0f;
int   gFpsFrames = 0;
float gTitleTimer = 0.0f;

const glm::vec3 FOG_COLOR(0.170f, 0.181f, 0.155f);
const float     FOG_DENSITY = 0.062f;
const glm::vec3 AMBIENT(0.150f, 0.155f, 0.135f);

struct UIVertex
{
    glm::vec3 pos;
    glm::vec4 color;
};

float hash01(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return (x & 0xFFFFFFu) / 16777215.0f;
}

std::string gExeDir;

// Shaders live next to the project; try working dir, exe dir and their
// parents so the program also runs straight from x64/Debug.
std::string findFile(const std::string& rel)
{
    namespace fs = std::filesystem;
    std::vector<std::string> candidates;
    candidates.push_back(rel);
    candidates.push_back("../" + rel);
    candidates.push_back("../../" + rel);
    candidates.push_back("../../../" + rel);
    candidates.push_back("../../../../" + rel);

    if (!gExeDir.empty())
    {
        fs::path dir = fs::path(gExeDir);
        for (int i = 0; i < 5; ++i)
        {
            candidates.push_back((dir / rel).string());
            dir = dir.parent_path();
        }
    }

    for (const std::string& c : candidates)
        if (fs::exists(c)) return c;
    return rel;
}

void uploadSceneMesh()
{
    glBindVertexArray(gSceneVao);
    glBindBuffer(GL_ARRAY_BUFFER, gSceneVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(gScene.verts.size() * sizeof(Vertex)),
                 gScene.verts.data(), GL_STATIC_DRAW);

    GLsizei stride = (GLsizei)sizeof(Vertex);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (const void*)12);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, (const void*)24);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, (const void*)32);

    glBindVertexArray(0);
}

void buildMapGeometry()
{
    std::vector<UIVertex> v;
    auto rect = [&](float x0, float y0, float x1, float y1, const glm::vec4& c) {
        v.push_back({ glm::vec3(x0, y0, 0.0f), c });
        v.push_back({ glm::vec3(x1, y0, 0.0f), c });
        v.push_back({ glm::vec3(x1, y1, 0.0f), c });
        v.push_back({ glm::vec3(x0, y0, 0.0f), c });
        v.push_back({ glm::vec3(x1, y1, 0.0f), c });
        v.push_back({ glm::vec3(x0, y1, 0.0f), c });
    };

    float W = (float)gScene.W;
    float H = (float)gScene.H;
    rect(-0.9f, -0.9f, W + 0.9f, H + 0.9f, glm::vec4(0.015f, 0.015f, 0.02f, 0.88f));

    glm::vec4 frame(0.70f, 0.64f, 0.46f, 0.92f);
    const float t = 0.10f;
    rect(-0.9f, -0.9f, W + 0.9f, -0.9f + t, frame);
    rect(-0.9f, H + 0.9f - t, W + 0.9f, H + 0.9f, frame);
    rect(-0.9f, -0.9f, -0.9f + t, H + 0.9f, frame);
    rect(W + 0.9f - t, -0.9f, W + 0.9f, H + 0.9f, frame);

    float cs = gScene.cellSize;
    for (int j = 0; j < gScene.H; ++j)
    {
        for (int i = 0; i < gScene.W; ++i)
        {
            if (!gScene.cellWalkable(i, j)) continue;
            float h = gScene.floorHeightAt((i + 0.5f) * cs, (j + 0.5f) * cs);
            float t01 = (h + 2.4f) / 4.2f;
            t01 = std::max(0.0f, std::min(1.0f, t01));
            glm::vec4 c = glm::vec4(0.42f + 0.38f * t01, 0.38f + 0.34f * t01, 0.26f + 0.26f * t01, 0.96f);
            rect((float)i + 0.06f, (float)j + 0.06f, (float)i + 0.94f, (float)j + 0.94f, c);
        }
    }

    gMapVertexCount = (int)v.size();
    glBindVertexArray(gMapVao);
    glBindBuffer(GL_ARRAY_BUFFER, gMapVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v.size() * sizeof(UIVertex)), v.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)12);
    glBindVertexArray(0);
}

void placeCameraAtSpawn()
{
    gCamera.Position = gScene.spawnPos + glm::vec3(0.0f, EYE_HEIGHT, 0.0f);
    gCamera.Yaw = gScene.spawnYaw;
    gCamera.Pitch = 0.0f;
    gCamera.ProcessMouseMovement(0.0f, 0.0f); // refresh Front/Right/Up
    gCamera.MovementSpeed = 3.0f;
    gCamera.Zoom = 58.0f;
    gBobPhase = 0.0f;
    gBobWeight = 0.0f;
}

void regenerateScene(uint32_t newSeed)
{
    gSeed = newSeed;
    gScene.generate(newSeed);
    uploadSceneMesh();
    buildMapGeometry();
    placeCameraAtSpawn();
    gFirstMouse = true;

    char title[256];
    std::snprintf(title, sizeof(title), "Backrooms | FPS -- | XYZ (%.1f, %.1f, %.1f) | seed %u",
                  gCamera.Position.x, gCamera.Position.y, gCamera.Position.z, (unsigned)gSeed);
    glfwSetWindowTitle(gWindow, title);

    std::printf("[Main] layout seed %u | corridors %d, turns %d, junctions %d, dead ends %d, lamps %zu\n",
                (unsigned)gSeed, gScene.corridorCount, gScene.turnCount, gScene.junctionCount,
                gScene.deadEndCount, gScene.lamps.size());
}

void framebufferSizeCallback(GLFWwindow*, int width, int height)
{
    if (width <= 0 || height <= 0) return;
    gWinW = width;
    gWinH = height;
    glViewport(0, 0, width, height);
}

void mouseCallback(GLFWwindow*, double xpos, double ypos)
{
    if (gFirstMouse)
    {
        gLastX = (float)xpos;
        gLastY = (float)ypos;
        gFirstMouse = false;
    }
    float dx = (float)xpos - gLastX;
    float dy = gLastY - (float)ypos;
    gLastX = (float)xpos;
    gLastY = (float)ypos;
    gCamera.ProcessMouseMovement(dx, dy);
}

void keyCallback(GLFWwindow* window, int key, int, int action, int)
{
    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_ESCAPE)
        glfwSetWindowShouldClose(window, GLFW_TRUE);
    else if (key == GLFW_KEY_R)
    {
        std::random_device rd;
        uint32_t next = (uint32_t)rd() ^ (uint32_t)std::time(nullptr);
        if (next == 0) next = 1;
        regenerateScene(next);
    }
    else if (key == GLFW_KEY_M)
        gShowMap = !gShowMap;
}

bool canStand(float x, float z)
{
    if (!gScene.isWalkable(x, z)) return false;
    for (int k = 0; k < 8; ++k)
    {
        float a = k * 0.7853981634f;
        float px = x + std::cos(a) * BODY_RADIUS;
        float pz = z + std::sin(a) * BODY_RADIUS;
        if (!gScene.isWalkable(px, pz)) return false;
    }
    return true;
}

void processInput(float dt)
{
    glm::vec3 forward(gCamera.Front.x, 0.0f, gCamera.Front.z);
    if (glm::length(forward) < 1e-4f) forward = glm::vec3(0.0f, 0.0f, -1.0f);
    forward = glm::normalize(forward);
    glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));

    glm::vec3 wish(0.0f);
    if (glfwGetKey(gWindow, GLFW_KEY_W) == GLFW_PRESS) wish += forward;
    if (glfwGetKey(gWindow, GLFW_KEY_S) == GLFW_PRESS) wish -= forward;
    if (glfwGetKey(gWindow, GLFW_KEY_D) == GLFW_PRESS) wish += right;
    if (glfwGetKey(gWindow, GLFW_KEY_A) == GLFW_PRESS) wish -= right;

    gMoving = glm::length(wish) > 1e-4f;
    if (gMoving) wish = glm::normalize(wish);

    float speed = 3.0f;
    if (glfwGetKey(gWindow, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
        glfwGetKey(gWindow, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS)
        speed = 5.0f;

    float dx = wish.x * speed * dt;
    float dz = wish.z * speed * dt;

    if (dx != 0.0f && canStand(gCamera.Position.x + dx, gCamera.Position.z))
        gCamera.Position.x += dx;
    if (dz != 0.0f && canStand(gCamera.Position.x, gCamera.Position.z + dz))
        gCamera.Position.z += dz;

    // Walk on the floor height field, never below it and never outside the map.
    float floorY = gScene.floorHeightAt(gCamera.Position.x, gCamera.Position.z);
    gCamera.Position.y = floorY + EYE_HEIGHT;

    if (gMoving)
    {
        gBobPhase += dt * speed * 2.4f;
        gBobWeight = std::min(1.0f, gBobWeight + dt * 6.0f);
    }
    else
    {
        gBobWeight = std::max(0.0f, gBobWeight - dt * 4.0f);
    }
    gCamera.Position.y += std::sin(gBobPhase) * 0.035f * gBobWeight;

    // Arrow keys are an alternative to the mouse for looking around.
    float turn = 0.0f;
    if (glfwGetKey(gWindow, GLFW_KEY_LEFT) == GLFW_PRESS) turn -= 1.0f;
    if (glfwGetKey(gWindow, GLFW_KEY_RIGHT) == GLFW_PRESS) turn += 1.0f;
    if (turn != 0.0f)
        gCamera.ProcessMouseMovement(turn * 900.0f * dt, 0.0f);

    float look = 0.0f;
    if (glfwGetKey(gWindow, GLFW_KEY_UP) == GLFW_PRESS) look += 1.0f;
    if (glfwGetKey(gWindow, GLFW_KEY_DOWN) == GLFW_PRESS) look -= 1.0f;
    if (look != 0.0f)
        gCamera.ProcessMouseMovement(0.0f, look * 600.0f * dt);
}

float lampFlicker(const Lamp& lamp, float t)
{
    float f = 1.0f;
    f += 0.055f * std::sin(t * 6.0f + lamp.phase) + 0.020f * std::sin(t * 19.0f + lamp.phase * 1.7f);

    float step = std::floor(t * (lamp.dying ? 2.4f : 4.5f));
    float roll = hash01((uint32_t)(step * 7919.0f) + (uint32_t)(lamp.phase * 1000.0f));
    if (lamp.dying)
    {
        if (roll > 0.52f) f *= 0.12f;
        else if (roll > 0.40f) f *= 0.38f;
    }
    else
    {
        if (roll > 0.92f) f *= 0.48f;
    }

    if (f < 0.04f) f = 0.04f;
    return f;
}

void renderScene(int fbw, int fbh)
{
    glm::mat4 projection = glm::perspective(glm::radians(gCamera.Zoom),
                                            (float)fbw / (float)fbh, 0.05f, 120.0f);
    glm::mat4 view = gCamera.GetViewMatrix();

    // A few millimetres of handheld drift: enough to make the room feel
    // occupied, too little to read as camera shake.
    float swayT = (float)glfwGetTime();
    view = glm::translate(view, glm::vec3(std::sin(swayT * 1.05f) * 0.007f,
                                          std::sin(swayT * 0.44f) * 0.004f, 0.0f));

    gSceneShader->use();
    gSceneShader->setMat4("uView", view);
    gSceneShader->setMat4("uProj", projection);
    gSceneShader->setVec3("uViewPos", gCamera.Position);
    gSceneShader->setVec3("uFogColor", FOG_COLOR);
    gSceneShader->setFloat("uFogDensity", FOG_DENSITY);
    gSceneShader->setVec3("uAmbient", AMBIENT);
    gSceneShader->setVec2("uResolution", (float)fbw, (float)fbh);
    gSceneShader->setFloat("uTime", (float)glfwGetTime());

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, gTex.wall);
    glUniform1i(glGetUniformLocation(gSceneShader->ID, "uWallTex"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, gTex.carpet);
    glUniform1i(glGetUniformLocation(gSceneShader->ID, "uCarpetTex"), 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, gTex.ceiling);
    glUniform1i(glGetUniformLocation(gSceneShader->ID, "uCeilTex"), 2);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, gTex.lamp);
    glUniform1i(glGetUniformLocation(gSceneShader->ID, "uLampTex"), 3);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, gTex.trim);
    glUniform1i(glGetUniformLocation(gSceneShader->ID, "uTrimTex"), 4);

    float time = (float)glfwGetTime();
    char name[64];

    std::vector<const Lamp*> active;
    active.reserve(gScene.lamps.size());
    for (const Lamp& lamp : gScene.lamps)
        if (lamp.alive) active.push_back(&lamp);

    auto dist2 = [&](const Lamp* l) {
        glm::vec3 d = l->pos - gCamera.Position;
        return d.x * d.x + d.y * d.y + d.z * d.z;
    };
    std::sort(active.begin(), active.end(), [&](const Lamp* a, const Lamp* b) {
        return dist2(a) < dist2(b);
    });

    int count = 0;
    for (size_t i = 0; i < active.size() && count < MAX_GPU_LIGHTS - 1; ++i)
    {
        const Lamp& lamp = *active[i];
        float intensity = lamp.baseIntensity * lampFlicker(lamp, time);
        std::snprintf(name, sizeof(name), "uLightPos[%d]", count);
        gSceneShader->setVec3(name, lamp.pos);
        std::snprintf(name, sizeof(name), "uLightColor[%d]", count);
        gSceneShader->setVec3(name, lamp.color);
        std::snprintf(name, sizeof(name), "uLightIntensity[%d]", count);
        gSceneShader->setFloat(name, intensity);
        ++count;
    }

    // Weak lamp carried by the player so unlit corners are still readable.
    glm::vec3 lampPos = gCamera.Position + gCamera.Front * 0.15f;
    std::snprintf(name, sizeof(name), "uLightPos[%d]", count);
    gSceneShader->setVec3(name, lampPos);
    std::snprintf(name, sizeof(name), "uLightColor[%d]", count);
    gSceneShader->setVec3(name, glm::vec3(0.80f, 0.78f, 0.70f));
    std::snprintf(name, sizeof(name), "uLightIntensity[%d]", count);
    gSceneShader->setFloat(name, 0.45f);
    ++count;

    gSceneShader->setInt("uLightCount", count);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(gSceneVao);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)gScene.verts.size());
    glBindVertexArray(0);
}

void renderMinimap(int fbw, int fbh)
{
    if (!gShowMap) return;

    int panelW = std::min(340, fbw / 4);
    float aspect = (float)gScene.H / (float)gScene.W;
    int panelH = (int)(panelW * aspect);
    float x0 = (float)(fbw - panelW - 18);
    float y0 = 18.0f;

    glm::mat4 projection = glm::ortho(0.0f, (float)fbw, (float)fbh, 0.0f, -1.0f, 1.0f);
    glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(x0, y0, 0.0f));
    model = glm::scale(model, glm::vec3((float)panelW / gScene.W, (float)panelH / gScene.H, 1.0f));
    glm::mat4 mvp = projection * model;

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    gUiShader->use();
    gUiShader->setMat4("uMVP", mvp);

    glBindVertexArray(gMapVao);
    glDrawArrays(GL_TRIANGLES, 0, gMapVertexCount);

    glm::vec2 p(gCamera.Position.x / gScene.cellSize, gCamera.Position.z / gScene.cellSize);
    glm::vec2 f(gCamera.Front.x, gCamera.Front.z);
    float len = std::sqrt(f.x * f.x + f.y * f.y);
    if (len < 1e-4f) { f = glm::vec2(0.0f, -1.0f); len = 1.0f; }
    f /= len;
    glm::vec2 side(-f.y, f.x);

    glm::vec4 markerColor(1.0f, 0.86f, 0.30f, 1.0f);
    UIVertex tri[3];
    tri[0] = { glm::vec3(p.x + f.x * 0.85f, p.y + f.y * 0.85f, 0.0f), markerColor };
    tri[1] = { glm::vec3(p.x - f.x * 0.55f + side.x * 0.45f, p.y - f.y * 0.55f + side.y * 0.45f, 0.0f), markerColor };
    tri[2] = { glm::vec3(p.x - f.x * 0.55f - side.x * 0.45f, p.y - f.y * 0.55f - side.y * 0.45f, 0.0f), markerColor };

    glBindVertexArray(gMarkerVao);
    glBindBuffer(GL_ARRAY_BUFFER, gMarkerVbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(tri), tri);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(0);
    glDisable(GL_BLEND);
}
} // namespace

int main(int argc, char** argv)
{
    std::freopen("dkcj_log.txt", "w", stdout);

    namespace fs = std::filesystem;
    if (argc > 0 && argv[0])
    {
        std::error_code ec;
        fs::path exePath = fs::absolute(fs::path(argv[0]), ec);
        if (!ec) gExeDir = exePath.parent_path().string();
    }

    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 4);

    gWindow = glfwCreateWindow(SCR_W, SCR_H, "Backrooms", nullptr, nullptr);
    if (!gWindow)
    {
        std::printf("Failed to create GLFW window\n");
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(gWindow);
    glfwSwapInterval(1);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        std::printf("Failed to initialize GLAD\n");
        glfwTerminate();
        return -1;
    }

    glfwSetFramebufferSizeCallback(gWindow, framebufferSizeCallback);
    glfwSetCursorPosCallback(gWindow, mouseCallback);
    glfwSetKeyCallback(gWindow, keyCallback);
    glfwSetInputMode(gWindow, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    glfwGetFramebufferSize(gWindow, &gWinW, &gWinH);
    glViewport(0, 0, gWinW, gWinH);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_MULTISAMPLE);
    glDisable(GL_CULL_FACE);

    std::printf("OpenGL %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    std::string vertPath = findFile("shaders/scene.vert");
    std::string fragPath = findFile("shaders/scene.frag");
    gSceneShader = new Shader(vertPath.c_str(), fragPath.c_str());
    gUiShader = new Shader(findFile("shaders/ui.vert").c_str(), findFile("shaders/ui.frag").c_str());

    gTex = createTextures();

    glGenVertexArrays(1, &gSceneVao);
    glGenBuffers(1, &gSceneVbo);
    glGenVertexArrays(1, &gMapVao);
    glGenBuffers(1, &gMapVbo);

    glGenVertexArrays(1, &gMarkerVao);
    glGenBuffers(1, &gMarkerVbo);
    glBindVertexArray(gMarkerVao);
    glBindBuffer(GL_ARRAY_BUFFER, gMarkerVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(UIVertex) * 3, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(UIVertex), (const void*)12);
    glBindVertexArray(0);

    std::random_device rd;
    uint32_t seed = (uint32_t)rd() ^ (uint32_t)std::time(nullptr);
    float poseX = 0.0f, poseZ = 0.0f, poseYaw = 0.0f;
    bool hasPose = false;
    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (arg == "--seed" && i + 1 < argc)
            seed = (uint32_t)std::strtoul(argv[i + 1], nullptr, 10);
        else if (arg == "--pose" && i + 3 < argc)
        {
            poseX = (float)std::atof(argv[i + 1]);
            poseZ = (float)std::atof(argv[i + 2]);
            poseYaw = (float)std::atof(argv[i + 3]);
            hasPose = true;
            i += 3;
        }
    }
    if (seed == 0) seed = 1;
    regenerateScene(seed);

    if (hasPose)
    {
        gCamera.Position.x = poseX;
        gCamera.Position.z = poseZ;
        gCamera.Position.y = gScene.floorHeightAt(poseX, poseZ) + EYE_HEIGHT;
        gCamera.Yaw = poseYaw;
        gCamera.Pitch = 0.0f;
        gCamera.ProcessMouseMovement(0.0f, 0.0f);
    }

    std::printf("Controls: WASD move, Shift sprint, mouse or arrow keys look, R new layout, M toggle map, Esc quit\n");
    std::printf("Carpet 1..%d, wall 1..%d, ceiling 1..%d, lamp 1..%d, trim 1..%d\n",
                gTex.carpet, gTex.wall, gTex.ceiling, gTex.lamp, gTex.trim);

    float lastFrame = (float)glfwGetTime();

    while (!glfwWindowShouldClose(gWindow))
    {
        float now = (float)glfwGetTime();
        float dt = now - lastFrame;
        lastFrame = now;
        if (dt < 0.0f) dt = 0.0f;
        if (dt > 0.05f) dt = 0.05f;

        glfwPollEvents();
        processInput(dt);

        glfwGetFramebufferSize(gWindow, &gWinW, &gWinH);
        if (gWinH <= 0) gWinH = 1;
        glViewport(0, 0, gWinW, gWinH);
        glClearColor(FOG_COLOR.r, FOG_COLOR.g, FOG_COLOR.b, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        renderScene(gWinW, gWinH);
        renderMinimap(gWinW, gWinH);

        glfwSwapBuffers(gWindow);

        gFpsAccum += dt;
        ++gFpsFrames;
        if (gFpsAccum >= 0.5f)
        {
            gFps = (float)gFpsFrames / gFpsAccum;
            gFpsAccum = 0.0f;
            gFpsFrames = 0;
        }

        gTitleTimer += dt;
        if (gTitleTimer >= 0.25f)
        {
            gTitleTimer = 0.0f;
            char title[256];
            std::snprintf(title, sizeof(title),
                          "Backrooms | FPS %.0f | XYZ (%.1f, %.1f, %.1f) | seed %u",
                          gFps, gCamera.Position.x, gCamera.Position.y, gCamera.Position.z,
                          (unsigned)gSeed);
            glfwSetWindowTitle(gWindow, title);
        }
    }

    delete gSceneShader;
    delete gUiShader;
    glfwTerminate();
    return 0;
}
