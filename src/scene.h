#pragma once

#include <glm/glm.hpp>
#include <vector>
#include <cstdint>

// One vertex of the generated world. Material id selects the surface texture
// in the fragment shader.
struct Vertex
{
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec2 uv;
    float     mat;
};

// A fluorescent lamp placed on a ceiling tile. The point light in the shader
// uses exactly this position, so light and visible fixture always correspond.
struct Lamp
{
    glm::vec3 pos;           // world position of the light source
    glm::vec3 color;
    float     baseIntensity;
    float     phase;         // random phase so lamps never flicker in sync
    bool      alive;         // dead lamps keep their dark fixture but emit nothing
    bool      dying;         // dying lamps flicker much more
    bool      red = false;   // one failed emergency fixture at a dead end
};

// Random corridor layout plus the triangle soup generated from it.
struct Scene
{
    int   W = 19;
    int   H = 15;
    float cellSize = 3.6f;
    float wallHeight = 3.0f;
    uint32_t seed = 0;

    std::vector<uint8_t> walk;    // W * H, 1 = walkable cell
    std::vector<float>   nodeH;   // (W + 1) * (H + 1), floor height at grid nodes
    std::vector<Vertex>  verts;
    std::vector<Lamp>    lamps;

    glm::vec3 spawnPos{ 0.0f };
    float     spawnYaw = -90.0f;

    // Layout statistics, printed to the console and used by the report.
    int corridorCount = 0;
    int turnCount = 0;
    int junctionCount = 0;
    int deadEndCount = 0;
    int reachableCells = 0;

    void generate(uint32_t newSeed);
    void buildMesh();

    float floorHeightAt(float x, float z) const;
    bool  cellWalkable(int i, int j) const;
    bool  isWalkable(float x, float z) const;

private:
    void generateLayout();
    void computeHeights();
    void chooseSpawn();
    void chooseLamps();
    void countFeatures();
    float nodeHeight(int i, int j) const;
};
