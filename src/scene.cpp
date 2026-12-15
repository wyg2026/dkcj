#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <queue>
#include <random>
#include <string>

namespace
{
// 0 below a, 1 above b, smooth in between.
float smooth01(float a, float b, float x)
{
    float t = (x - a) / (b - a);
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

uint32_t mixBits(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

float random01(uint32_t x)
{
    return (mixBits(x) & 0xFFFFFFu) / 16777215.0f;
}
} // namespace

float Scene::nodeHeight(int i, int j) const
{
    if (i < 0) i = 0;
    if (i > W) i = W;
    if (j < 0) j = 0;
    if (j > H) j = H;
    return nodeH[j * (W + 1) + i];
}

bool Scene::cellWalkable(int i, int j) const
{
    if (i < 0 || i >= W || j < 0 || j >= H) return false;
    return walk[j * W + i] != 0;
}

bool Scene::isWalkable(float x, float z) const
{
    if (x < 0.0f || z < 0.0f) return false;
    int i = (int)(x / cellSize);
    int j = (int)(z / cellSize);
    return cellWalkable(i, j);
}

float Scene::floorHeightAt(float x, float z) const
{
    float gx = x / cellSize;
    float gz = z / cellSize;
    if (gx < 0.0f) gx = 0.0f;
    if (gz < 0.0f) gz = 0.0f;
    if (gx > (float)W - 0.0001f) gx = (float)W - 0.0001f;
    if (gz > (float)H - 0.0001f) gz = (float)H - 0.0001f;

    int i = (int)gx;
    int j = (int)gz;
    float fx = gx - i;
    float fz = gz - j;

    float h00 = nodeHeight(i, j);
    float h10 = nodeHeight(i + 1, j);
    float h01 = nodeHeight(i, j + 1);
    float h11 = nodeHeight(i + 1, j + 1);

    float h0 = h00 * (1.0f - fx) + h10 * fx;
    float h1 = h01 * (1.0f - fx) + h11 * fx;
    return h0 * (1.0f - fz) + h1 * fz;
}

void Scene::generate(uint32_t newSeed)
{
    seed = newSeed;
    W = 19;
    H = 15;
    cellSize = 3.6f;
    wallHeight = 3.0f;

    generateLayout();
    computeHeights();
    chooseSpawn();
    chooseLamps();
    countFeatures();
    buildMesh();

    std::printf("[Scene] seed=%u cells=%zu walkable=%d reachable=%d corridors=%d turns=%d junctions=%d deadEnds=%d lamps=%zu verts=%zu\n",
                (unsigned)seed, walk.size(), (int)std::count(walk.begin(), walk.end(), (uint8_t)1),
                reachableCells, corridorCount, turnCount, junctionCount, deadEndCount,
                lamps.size(), verts.size());

    // ASCII dump of the layout, handy for checking connectivity and lamps.
    std::printf("[Map] legend: # wall, . floor, S spawn, L lamp, x dead lamp\n");
    for (int j = 0; j < H; ++j)
    {
        std::string line;
        for (int i = 0; i < W; ++i)
        {
            char c = cellWalkable(i, j) ? '.' : '#';
            if (cellWalkable(i, j) && (int)(spawnPos.x / cellSize) == i &&
                (int)(spawnPos.z / cellSize) == j) c = 'S';
            for (const Lamp& lamp : lamps)
            {
                int li = (int)(lamp.pos.x / cellSize);
                int lj = (int)(lamp.pos.z / cellSize);
                if (li == i && lj == j) c = lamp.alive ? 'L' : 'x';
            }
            line.push_back(c);
        }
        std::printf("%s\n", line.c_str());
    }
    std::fflush(stdout);
}

// Depth-first backtracker on a maze grid whose corridor cells are the odd
// coordinates. Cell (0,0) is a solid border, so the whole map is enclosed.
void Scene::generateLayout()
{
    std::mt19937 rng(seed);
    walk.assign((size_t)W * H, 0);
    auto at = [&](int i, int j) -> uint8_t& { return walk[j * W + i]; };

    std::vector<int> stack;
    int sx = 1;
    int sz = 1;
    at(sx, sz) = 1;
    stack.push_back(sz * W + sx);

    const int dx[4] = { 0, 0, 2, -2 };
    const int dz[4] = { 2, -2, 0, 0 };

    while (!stack.empty())
    {
        int cur = stack.back();
        int ci = cur % W;
        int cj = cur / W;

        int order[4] = { 0, 1, 2, 3 };
        std::shuffle(order, order + 4, rng);

        bool moved = false;
        for (int k = 0; k < 4; ++k)
        {
            int d = order[k];
            int ni = ci + dx[d];
            int nj = cj + dz[d];
            if (ni < 1 || ni > W - 2 || nj < 1 || nj > H - 2) continue;
            if (at(ni, nj)) continue;

            at((ci + ni) / 2, (cj + nj) / 2) = 1; // knock down the wall between
            at(ni, nj) = 1;
            stack.push_back(nj * W + ni);
            moved = true;
            break;
        }
        if (!moved) stack.pop_back();
    }

    // Open some walls so the maze also contains wider halls and dead ends
    // instead of one-cell-wide tunnels only. Removing walls never breaks
    // connectivity.
    std::uniform_real_distribution<float> uni(0.0f, 1.0f);
    for (int j = 1; j <= H - 2; ++j)
    {
        for (int i = 1; i <= W - 2; ++i)
        {
            if (at(i, j)) continue;
            bool iEven = (i % 2 == 0);
            bool jEven = (j % 2 == 0);
            if (iEven == jEven) continue; // not a wall between two corridor cells

            if (iEven)
            {
                if (at(i - 1, j) && at(i + 1, j) && uni(rng) < 0.22f) at(i, j) = 1;
            }
            else
            {
                if (at(i, j - 1) && at(i, j + 1) && uni(rng) < 0.22f) at(i, j) = 1;
            }
        }
    }
}

// Floor is a smooth height field: a flat plateau, a long downhill ramp, a
// lower flat plateau and a lateral uphill ramp. Bilinear interpolation keeps
// floors, walls and ceilings watertight because every quad shares node heights.
void Scene::computeHeights()
{
    nodeH.assign((size_t)(W + 1) * (H + 1), 0.0f);
    float phaseA = random01(seed + 1u) * 6.2831853f;
    float phaseB = random01(seed + 7u) * 6.2831853f;

    for (int j = 0; j <= H; ++j)
    {
        for (int i = 0; i <= W; ++i)
        {
            float downhill = -2.2f * smooth01(4.0f, 9.0f, (float)j);
            float uphill = 1.6f * smooth01(8.0f, 15.0f, (float)i) * smooth01(8.0f, 13.0f, (float)j);
            float ripple = 0.05f * std::sin(i * 0.83f + phaseA) * std::sin(j * 0.61f + phaseB);
            nodeH[j * (W + 1) + i] = downhill + uphill + ripple;
        }
    }
}

void Scene::chooseSpawn()
{
    glm::ivec2 best(1, 1);
    float bestScore = 1e30f;
    int bestOpen = 0;

    auto openCount = [&](int i, int j) {
        int n = 0;
        if (cellWalkable(i - 1, j)) ++n;
        if (cellWalkable(i + 1, j)) ++n;
        if (cellWalkable(i, j - 1)) ++n;
        if (cellWalkable(i, j + 1)) ++n;
        return n;
    };

    for (int j = 0; j < H; ++j)
    {
        for (int i = 0; i < W; ++i)
        {
            if (!cellWalkable(i, j)) continue;
            int open = openCount(i, j);
            if (open < 2) continue;
            float dx = (float)i - 3.0f;
            float dz = (float)j - 3.0f;
            float score = dx * dx + dz * dz;
            if (score < bestScore)
            {
                bestScore = score;
                best = glm::ivec2(i, j);
                bestOpen = open;
            }
        }
    }
    (void)bestOpen;

    spawnPos = glm::vec3((best.x + 0.5f) * cellSize, 0.0f, (best.y + 0.5f) * cellSize);
    spawnPos.y = floorHeightAt(spawnPos.x, spawnPos.z);

    spawnYaw = -90.0f;
    if (cellWalkable(best.x + 1, best.y)) spawnYaw = 0.0f;
    else if (cellWalkable(best.x - 1, best.y)) spawnYaw = 180.0f;
    else if (cellWalkable(best.x, best.y + 1)) spawnYaw = 90.0f;
    else if (cellWalkable(best.x, best.y - 1)) spawnYaw = -90.0f;
}

// Lamps start at the spawn cell and then fill the maze with a minimum spacing,
// so every stretch of corridor has a fixture overhead.
void Scene::chooseLamps()
{
    lamps.clear();

    std::vector<glm::ivec2> cells;
    cells.reserve(walk.size());
    for (int j = 0; j < H; ++j)
        for (int i = 0; i < W; ++i)
            if (cellWalkable(i, j)) cells.push_back(glm::ivec2(i, j));

    if (cells.empty()) return;

    int si = (int)(spawnPos.x / cellSize);
    int sj = (int)(spawnPos.z / cellSize);
    glm::ivec2 first(si, sj);
    int dirX = (int)std::round(std::cos(spawnYaw * 0.017453292f));
    int dirZ = (int)std::round(std::sin(spawnYaw * 0.017453292f));
    if (cellWalkable(si + dirX, sj + dirZ)) first = glm::ivec2(si + dirX, sj + dirZ);

    std::vector<glm::ivec2> chosen;
    chosen.push_back(first);

    const int maxLamps = 14;
    while ((int)chosen.size() < maxLamps)
    {
        int bestIdx = -1;
        float bestMin = -1.0f;
        for (int k = 0; k < (int)cells.size(); ++k)
        {
            float minD = 1e30f;
            for (const glm::ivec2& c : chosen)
            {
                float dx = (float)(cells[k].x - c.x);
                float dz = (float)(cells[k].y - c.y);
                minD = std::min(minD, dx * dx + dz * dz);
            }
            if (minD > bestMin) { bestMin = minD; bestIdx = k; }
        }
        if (bestMin < 10.0f) break; // at least ~10 m apart, leaving dark runs
        chosen.push_back(cells[bestIdx]);
    }

    std::mt19937 rng(seed * 1664525u + 1013904223u);
    std::uniform_real_distribution<float> uni(0.0f, 1.0f);

    for (int k = 0; k < (int)chosen.size(); ++k)
    {
        Lamp lamp;
        float cx = (chosen[k].x + 0.5f) * cellSize;
        float cz = (chosen[k].y + 0.5f) * cellSize;
        lamp.pos = glm::vec3(cx, floorHeightAt(cx, cz) + 2.82f, cz);

        float warm = uni(rng);
        lamp.color = (k == 2) ? glm::vec3(0.72f, 0.82f, 1.0f)
                              : glm::vec3(1.0f, 0.86f + 0.06f * warm, 0.68f + 0.10f * warm);
        lamp.baseIntensity = 1.10f + 0.40f * uni(rng);
        lamp.phase = uni(rng) * 6.2831853f;
        lamp.alive = true;
        lamp.dying = false;

        // Keep the first two lights healthy so the spawn never starts blind;
        // further down the maze some fixtures die or become unreliable.
        float roll = uni(rng);
        if (k > 1)
        {
            if (roll < 0.22f) lamp.alive = false;
            else if (roll < 0.46f) lamp.dying = true;
        }

        lamps.push_back(lamp);
    }

    // Guarantee at least two working point lights even if the rolls are cruel.
    if (lamps.size() > 0) { lamps[0].alive = true; lamps[0].dying = false; }
    if (lamps.size() > 1) { lamps[1].alive = true; }
    if (lamps.size() >= 4) lamps.back().alive = false;

    // One red emergency fixture at the farthest dead end. It is the only
    // saturated light in the maze, so the eye finds it before anything else.
    int ri = -1, rj = -1;
    float bestD = -1.0f;
    for (int j = 0; j < H; ++j)
    {
        for (int i = 0; i < W; ++i)
        {
            if (!cellWalkable(i, j)) continue;
            bool n = cellWalkable(i, j - 1);
            bool s = cellWalkable(i, j + 1);
            bool w = cellWalkable(i - 1, j);
            bool e = cellWalkable(i + 1, j);
            if ((int)n + (int)s + (int)w + (int)e != 1) continue;
            bool already = false;
            for (const Lamp& l : lamps)
                if ((int)(l.pos.x / cellSize) == i && (int)(l.pos.z / cellSize) == j) already = true;
            if (already) continue;
            float dx = (float)i - spawnPos.x / cellSize;
            float dz = (float)j - spawnPos.z / cellSize;
            float d = dx * dx + dz * dz;
            if (d > bestD) { bestD = d; ri = i; rj = j; }
        }
    }
    if (ri >= 0)
    {
        Lamp red;
        float cx = (ri + 0.5f) * cellSize;
        float cz = (rj + 0.5f) * cellSize;
        red.pos = glm::vec3(cx, floorHeightAt(cx, cz) + 2.82f, cz);
        red.color = glm::vec3(1.0f, 0.10f, 0.055f);
        red.baseIntensity = 0.62f;
        red.phase = uni(rng) * 6.2831853f;
        red.alive = true;
        red.dying = true;
        red.red = true;
        lamps.push_back(red);
    }
}

void Scene::countFeatures()
{
    corridorCount = 0;
    turnCount = 0;
    junctionCount = 0;
    deadEndCount = 0;

    // Maximal straight runs of at least three cells count as a corridor.
    for (int j = 0; j < H; ++j)
    {
        int run = 0;
        for (int i = 0; i <= W; ++i)
        {
            bool on = (i < W) && cellWalkable(i, j);
            if (on) ++run;
            else
            {
                if (run >= 3) ++corridorCount;
                run = 0;
            }
        }
    }
    for (int i = 0; i < W; ++i)
    {
        int run = 0;
        for (int j = 0; j <= H; ++j)
        {
            bool on = (j < H) && cellWalkable(i, j);
            if (on) ++run;
            else
            {
                if (run >= 3) ++corridorCount;
                run = 0;
            }
        }
    }

    for (int j = 0; j < H; ++j)
    {
        for (int i = 0; i < W; ++i)
        {
            if (!cellWalkable(i, j)) continue;
            bool n = cellWalkable(i, j - 1);
            bool s = cellWalkable(i, j + 1);
            bool w = cellWalkable(i - 1, j);
            bool e = cellWalkable(i + 1, j);
            int open = (int)n + (int)s + (int)w + (int)e;
            if (open == 1) ++deadEndCount;
            if (open >= 3) ++junctionCount;
            if (open == 2 && ((n && e) || (e && s) || (s && w) || (w && n))) ++turnCount;
        }
    }

    // Flood fill from the spawn cell; everything must be reachable.
    reachableCells = 0;
    int si = (int)(spawnPos.x / cellSize);
    int sj = (int)(spawnPos.z / cellSize);
    if (!cellWalkable(si, sj)) return;

    std::vector<uint8_t> seen((size_t)W * H, 0);
    std::queue<glm::ivec2> q;
    q.push(glm::ivec2(si, sj));
    seen[sj * W + si] = 1;
    const int dx[4] = { 1, -1, 0, 0 };
    const int dz[4] = { 0, 0, 1, -1 };

    while (!q.empty())
    {
        glm::ivec2 c = q.front();
        q.pop();
        ++reachableCells;
        for (int d = 0; d < 4; ++d)
        {
            int ni = c.x + dx[d];
            int nj = c.y + dz[d];
            if (!cellWalkable(ni, nj)) continue;
            if (seen[nj * W + ni]) continue;
            seen[nj * W + ni] = 1;
            q.push(glm::ivec2(ni, nj));
        }
    }
}

void Scene::buildMesh()
{
    verts.clear();
    verts.reserve(16000);

    auto quad = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                    const glm::vec3& n, const glm::vec2& ua, const glm::vec2& ub,
                    const glm::vec2& uc, const glm::vec2& ud, float mat) {
        verts.push_back({ a, n, ua, mat });
        verts.push_back({ b, n, ub, mat });
        verts.push_back({ c, n, uc, mat });
        verts.push_back({ a, n, ua, mat });
        verts.push_back({ c, n, uc, mat });
        verts.push_back({ d, n, ud, mat });
    };

    float cs = cellSize;
    float wh = wallHeight;

    for (int j = 0; j < H; ++j)
    {
        for (int i = 0; i < W; ++i)
        {
            if (!cellWalkable(i, j)) continue;

            float x0 = i * cs;
            float x1 = (i + 1) * cs;
            float z0 = j * cs;
            float z1 = (j + 1) * cs;
            float h00 = nodeHeight(i, j);
            float h10 = nodeHeight(i + 1, j);
            float h01 = nodeHeight(i, j + 1);
            float h11 = nodeHeight(i + 1, j + 1);

            glm::vec3 f00(x0, h00, z0), f10(x1, h10, z0), f11(x1, h11, z1), f01(x0, h01, z1);
            glm::vec3 up(0.0f, 1.0f, 0.0f);
            glm::vec2 t00(x0 / cs, z0 / cs), t10(x1 / cs, z0 / cs);
            glm::vec2 t11(x1 / cs, z1 / cs), t01(x0 / cs, z1 / cs);
            quad(f00, f10, f11, f01, up, t00, t10, t11, t01, 0.0f); // carpet

            glm::vec3 c00 = f00 + glm::vec3(0.0f, wh, 0.0f);
            glm::vec3 c10 = f10 + glm::vec3(0.0f, wh, 0.0f);
            glm::vec3 c11 = f11 + glm::vec3(0.0f, wh, 0.0f);
            glm::vec3 c01 = f01 + glm::vec3(0.0f, wh, 0.0f);
            glm::vec2 q00(x0 / 1.2f, z0 / 1.2f), q10(x1 / 1.2f, z0 / 1.2f);
            glm::vec2 q11(x1 / 1.2f, z1 / 1.2f), q01(x0 / 1.2f, z1 / 1.2f);
            quad(c00, c10, c11, c01, glm::vec3(0.0f, -1.0f, 0.0f), q00, q10, q11, q01, 2.0f); // ceiling

            // Four side walls, only where the neighbour is solid.
            if (!cellWalkable(i, j - 1)) // north, faces +z
            {
                glm::vec3 a(x0, h00, z0), b(x1, h10, z0);
                glm::vec3 c(x1, h10 + wh, z0), d(x0, h00 + wh, z0);
                glm::vec2 ua(0.0f, 0.0f), ub(cs / 3.0f, 0.0f), uc(cs / 3.0f, 1.0f), ud(0.0f, 1.0f);
                quad(a, b, c, d, glm::vec3(0.0f, 0.0f, 1.0f), ua, ub, uc, ud, 1.0f);

                glm::vec3 o(0.0f, 0.0f, 0.035f);
                glm::vec3 a2 = a + o, b2 = b + o;
                glm::vec3 c2 = glm::vec3(b2.x, b2.y + 0.16f, b2.z), d2 = glm::vec3(a2.x, a2.y + 0.16f, a2.z);
                glm::vec2 va(0.0f, 0.0f), vb(cs / 2.0f, 0.0f), vc(cs / 2.0f, 1.0f), vd(0.0f, 1.0f);
                quad(a2, b2, c2, d2, glm::vec3(0.0f, 0.0f, 1.0f), va, vb, vc, vd, 4.0f);
            }
            if (!cellWalkable(i, j + 1)) // south, faces -z
            {
                glm::vec3 a(x0, h01, z1), b(x1, h11, z1);
                glm::vec3 c(x1, h11 + wh, z1), d(x0, h01 + wh, z1);
                glm::vec2 ua(0.0f, 0.0f), ub(cs / 3.0f, 0.0f), uc(cs / 3.0f, 1.0f), ud(0.0f, 1.0f);
                quad(a, b, c, d, glm::vec3(0.0f, 0.0f, -1.0f), ua, ub, uc, ud, 1.0f);

                glm::vec3 o(0.0f, 0.0f, -0.035f);
                glm::vec3 a2 = a + o, b2 = b + o;
                glm::vec3 c2 = glm::vec3(b2.x, b2.y + 0.16f, b2.z), d2 = glm::vec3(a2.x, a2.y + 0.16f, a2.z);
                glm::vec2 va(0.0f, 0.0f), vb(cs / 2.0f, 0.0f), vc(cs / 2.0f, 1.0f), vd(0.0f, 1.0f);
                quad(a2, b2, c2, d2, glm::vec3(0.0f, 0.0f, -1.0f), va, vb, vc, vd, 4.0f);
            }
            if (!cellWalkable(i - 1, j)) // west, faces +x
            {
                glm::vec3 a(x0, h00, z0), b(x0, h01, z1);
                glm::vec3 c(x0, h01 + wh, z1), d(x0, h00 + wh, z0);
                glm::vec2 ua(0.0f, 0.0f), ub(cs / 3.0f, 0.0f), uc(cs / 3.0f, 1.0f), ud(0.0f, 1.0f);
                quad(a, b, c, d, glm::vec3(1.0f, 0.0f, 0.0f), ua, ub, uc, ud, 1.0f);

                glm::vec3 o(0.035f, 0.0f, 0.0f);
                glm::vec3 a2 = a + o, b2 = b + o;
                glm::vec3 c2 = glm::vec3(b2.x, b2.y + 0.16f, b2.z), d2 = glm::vec3(a2.x, a2.y + 0.16f, a2.z);
                glm::vec2 va(0.0f, 0.0f), vb(cs / 2.0f, 0.0f), vc(cs / 2.0f, 1.0f), vd(0.0f, 1.0f);
                quad(a2, b2, c2, d2, glm::vec3(1.0f, 0.0f, 0.0f), va, vb, vc, vd, 4.0f);
            }
            if (!cellWalkable(i + 1, j)) // east, faces -x
            {
                glm::vec3 a(x1, h10, z0), b(x1, h11, z1);
                glm::vec3 c(x1, h11 + wh, z1), d(x1, h10 + wh, z0);
                glm::vec2 ua(0.0f, 0.0f), ub(cs / 3.0f, 0.0f), uc(cs / 3.0f, 1.0f), ud(0.0f, 1.0f);
                quad(a, b, c, d, glm::vec3(-1.0f, 0.0f, 0.0f), ua, ub, uc, ud, 1.0f);

                glm::vec3 o(-0.035f, 0.0f, 0.0f);
                glm::vec3 a2 = a + o, b2 = b + o;
                glm::vec3 c2 = glm::vec3(b2.x, b2.y + 0.16f, b2.z), d2 = glm::vec3(a2.x, a2.y + 0.16f, a2.z);
                glm::vec2 va(0.0f, 0.0f), vb(cs / 2.0f, 0.0f), vc(cs / 2.0f, 1.0f), vd(0.0f, 1.0f);
                quad(a2, b2, c2, d2, glm::vec3(-1.0f, 0.0f, 0.0f), va, vb, vc, vd, 4.0f);
            }
        }
    }

    // A false maintenance door in each dead end. It is flush with the wall, so it
    // never blocks movement, but it gives the maze signs of a failed building.
    auto addDoor = [&](const glm::vec3& wallCenter, const glm::vec3& tangent, const glm::vec3& normal) {
        glm::vec3 up(0.0f, 1.0f, 0.0f);

        auto panel = [&](float u0, float u1, float v0, float v1, float offset, float mat) {
            glm::vec3 c = wallCenter + normal * offset;
            glm::vec3 a = c + tangent * u0 + up * v0;
            glm::vec3 b = c + tangent * u1 + up * v0;
            glm::vec3 d = c + tangent * u1 + up * v1;
            glm::vec3 e = c + tangent * u0 + up * v1;
            glm::vec2 ua(0.0f, 0.0f), ub(1.0f, 0.0f), uc(1.0f, 1.0f), ud(0.0f, 1.0f);
            quad(a, b, d, e, normal, ua, ub, uc, ud, mat);
        };

        panel(-0.53f, 0.53f, 0.015f, 2.10f, 0.012f, 6.0f); // dark door slab
        panel(-0.61f, -0.53f, 0.0f, 2.16f, 0.022f, 7.0f);  // frame, left
        panel(0.53f, 0.61f, 0.0f, 2.16f, 0.022f, 7.0f);    // frame, right
        panel(-0.61f, 0.61f, 2.10f, 2.16f, 0.022f, 7.0f);   // frame, top
        panel(0.35f, 0.47f, 0.94f, 1.00f, 0.030f, 7.0f);   // handle
        panel(-0.48f, 0.48f, 0.005f, 0.035f, 0.028f, 8.0f); // cold light leak
    };

    for (int j = 0; j < H; ++j)
    {
        for (int i = 0; i < W; ++i)
        {
            if (!cellWalkable(i, j)) continue;

            bool n = cellWalkable(i, j - 1);
            bool s = cellWalkable(i, j + 1);
            bool w = cellWalkable(i - 1, j);
            bool e = cellWalkable(i + 1, j);
            int open = (int)n + (int)s + (int)w + (int)e;
            if (open != 1) continue;

            float x0 = i * cs;
            float x1 = (i + 1) * cs;
            float z0 = j * cs;
            float z1 = (j + 1) * cs;
            float cx = (x0 + x1) * 0.5f;
            float cz = (z0 + z1) * 0.5f;
            float fy = floorHeightAt(cx, cz);

            glm::vec3 center;
            glm::vec3 tangent;
            glm::vec3 normal;
            if (n)
            {
                center = glm::vec3(cx, fy, z1);
                tangent = glm::vec3(1.0f, 0.0f, 0.0f);
                normal = glm::vec3(0.0f, 0.0f, -1.0f);
            }
            else if (s)
            {
                center = glm::vec3(cx, fy, z0);
                tangent = glm::vec3(1.0f, 0.0f, 0.0f);
                normal = glm::vec3(0.0f, 0.0f, 1.0f);
            }
            else if (w)
            {
                center = glm::vec3(x1, fy, cz);
                tangent = glm::vec3(0.0f, 0.0f, 1.0f);
                normal = glm::vec3(-1.0f, 0.0f, 0.0f);
            }
            else
            {
                center = glm::vec3(x0, fy, cz);
                tangent = glm::vec3(0.0f, 0.0f, 1.0f);
                normal = glm::vec3(1.0f, 0.0f, 0.0f);
            }
            addDoor(center, tangent, normal);
        }
    }

    // Fluorescent fixtures sit on the ceiling exactly where the point lights are.
    for (const Lamp& lamp : lamps)
    {
        float cx = lamp.pos.x;
        float cz = lamp.pos.z;
        float y = lamp.pos.y + 0.06f;
        float hx = 0.66f;
        float hz = 0.26f;
        glm::vec3 a(cx - hx, y, cz - hz);
        glm::vec3 b(cx + hx, y, cz - hz);
        glm::vec3 c(cx + hx, y, cz + hz);
        glm::vec3 d(cx - hx, y, cz + hz);
        glm::vec2 ua(0.0f, 0.0f), ub(1.0f, 0.0f), uc(1.0f, 1.0f), ud(0.0f, 1.0f);
        quad(a, b, c, d, glm::vec3(0.0f, -1.0f, 0.0f), ua, ub, uc, ud, lamp.alive ? (lamp.red ? 9.0f : 3.0f) : 5.0f);
    }
}
