/**
 * Loading screen animation. A ship cube at the bottom follows the enemy cubes drifting
 * down and fires shot cubes at them; an enemy hit enough times bursts into fragments
 * and another one comes in. Each cube is a real 3D cube: rotated, drawn in perspective,
 * its faces shaded with the game's colour ramps and its edges in the border colour, like
 * the game's own boxes. Palette indices, so the colour theme applies.
 *
 * It fills the playfield column. The slave draws each frame into buf and copies it to the
 * playfield layer with the game's own SCU DMA copy, at the start of a vertical blank (the
 * copy outruns the beam: no tearing). Both SH-2s share one bus: the slave keeps off the
 * B-bus itself and waits on a work-RAM counter bumped by the v-blank interrupt, not on
 * VDP2's status register (polling VDP2 from the slave froze the master on hardware).
 * Nothing syncs with SGL while the loading screen runs, so the slave can loop until
 * stopLoadingAnimation().
 */

#include "loading_anim.h"

#include <srl.hpp>
#include <srl_string.hpp>

#include "clrtbl.h"
#include "degutil.h"
#include "rand.h"
#include "screen.h"

namespace
{
constexpr int kW = LAYER_WIDTH;
constexpr int kH = LAYER_HEIGHT;
constexpr int kFocal = 400; ///< perspective: a point kFocal px behind the cube centre is drawn half size
constexpr int kEnemyNum = 4;
constexpr int kShotNum = 12;
constexpr int kFragNum = 40;
constexpr int kFragsPerBurst = 8;
constexpr int kShotInterval = 7; ///< frames between two shots

struct Cube
{
    int x, y;       ///< centre, 1/256 px
    int vx, vy;     ///< per frame, 1/256 px
    int size;       ///< half the edge, px (at most 20: keeps projection in 32 bits)
    int rx, ry, rz; ///< angles, 1024 a turn (sctbl)
    int drx, dry, drz;
    int fill, edge; ///< palette indices: tops of colour ramps
    int hp, life, flash;
    bool alive;
};

Cube ship;
Cube enemies[kEnemyNum];
Cube shots[kShotNum];
Cube frags[kFragNum];
unsigned int rnd;
int frameCount;

const int kFoeFill[] = {FOE_COLOR1, FOE_COLOR3, FOE_COLOR5, FOE_COLOR7};
const int kFoeEdge[] = {FOE_COLOR2, FOE_COLOR4, FOE_COLOR6, FOE_COLOR8};
const int kFragFill[] = {FRAG_COLOR1, FRAG_COLOR3, FRAG_COLOR5, FRAG_COLOR7, FRAG_COLOR9, FRAG_COLOR11};
const int kFragEdge[] = {FRAG_COLOR2, FRAG_COLOR4, FRAG_COLOR6, FRAG_COLOR8, FRAG_COLOR10, FRAG_COLOR12};

Canvas::Pixel *frame; ///< buf: the slave's only while the animation runs
volatile bool stopRequested;
volatile uint32_t vblanks; ///< bumped by the master's v-blank interrupt

/** @brief A rectangle, inclusive: what this frame drew, erased before the next one. */
struct Rect
{
    int x0, y0, x1, y1;
};
Rect drawn;

int randN(int n)
{
    return (int)((nextRandInt(&rnd) >> 16) % (unsigned)n);
}

int sinT(int a) { return sctbl[a & (DIV - 1)]; }
int cosT(int a) { return sctbl[(a + DIV / 4) & (DIV - 1)]; }

void grow(Rect &r, int x, int y)
{
    if (x < r.x0) r.x0 = x;
    if (x > r.x1) r.x1 = x;
    if (y < r.y0) r.y0 = y;
    if (y > r.y1) r.y1 = y;
}

constexpr Rect kEmpty = {kW, kH, -1, -1};

// --- Rasterising -------------------------------------------------------------------------

/** @brief Fills a convex quad, row by row, clipped to the frame. */
void fillQuad(const int *px, const int *py, Canvas::Pixel color)
{
    int top = py[0], bottom = py[0];
    for (int i = 1; i < 4; i++)
    {
        if (py[i] < top) top = py[i];
        if (py[i] > bottom) bottom = py[i];
    }
    if (top < 0) top = 0;
    if (bottom > kH - 1) bottom = kH - 1;
    for (int y = top; y <= bottom; y++)
    {
        int left = kW, right = -1;
        for (int i = 0; i < 4; i++)
        {
            const int a = i, b = (i + 1) & 3;
            if ((py[a] <= y && py[b] > y) || (py[b] <= y && py[a] > y))
            {
                const int x = px[a] + (y - py[a]) * (px[b] - px[a]) / (py[b] - py[a]);
                if (x < left) left = x;
                if (x > right) right = x;
            }
        }
        if (left < 0) left = 0;
        if (right > kW - 1) right = kW - 1;
        if (left <= right)
        {
            memset(frame + y * kW + left, color, right - left + 1);
        }
    }
}

/** @brief Draws a one-pixel line (Bresenham), clipped to the frame. */
void plotLine(int x0, int y0, int x1, int y1, Canvas::Pixel color)
{
    const int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    const int dy = y1 > y0 ? y0 - y1 : y1 - y0; // negative
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;)
    {
        if ((unsigned)x0 < (unsigned)kW && (unsigned)y0 < (unsigned)kH)
        {
            frame[y0 * kW + x0] = color;
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

// --- Cubes -------------------------------------------------------------------------------

const int8_t kCorner[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                              {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
// Each face clockwise on screen when seen from outside (x right, y down, z away).
const uint8_t kFace[6][4] = {{0, 1, 2, 3}, {5, 4, 7, 6}, {4, 0, 3, 7},
                             {1, 5, 6, 2}, {4, 5, 1, 0}, {3, 2, 6, 7}};
const int8_t kNormal[6][3] = {{0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}};

struct Rotation
{
    int sx, cx, sy, cy, sz, cz;

    /** @brief Rotates v (1/256 units) about x, then y, then z. */
    void Apply(int x, int y, int z, int out[3]) const
    {
        const int y1 = (y * cx - z * sx) >> 8;
        const int z1 = (y * sx + z * cx) >> 8;
        const int x2 = (x * cy + z1 * sy) >> 8;
        const int z2 = (-x * sy + z1 * cy) >> 8;
        out[0] = (x2 * cz - y1 * sz) >> 8;
        out[1] = (x2 * sz + y1 * cz) >> 8;
        out[2] = z2;
    }
};

/** @brief Draws a cube; rampDrop (0-2) steps its colours toward the background (fading). */
void drawCube(const Cube &c, int rampDrop)
{
    const Rotation r = {sinT(c.rx), cosT(c.rx), sinT(c.ry), cosT(c.ry), sinT(c.rz), cosT(c.rz)};
    int px[8], py[8];
    for (int i = 0; i < 8; i++)
    {
        int v[3];
        r.Apply(kCorner[i][0] * c.size * 256, kCorner[i][1] * c.size * 256, kCorner[i][2] * c.size * 256, v);
        const int denom = (kFocal << 8) + v[2];
        px[i] = (c.x + v[0] * (kFocal << 8) / denom) >> 8;
        py[i] = (c.y + v[1] * (kFocal << 8) / denom) >> 8;
        grow(drawn, px[i], py[i]);
    }

    const int fill = c.flash > 0 ? FOE_HIT_COLOR : c.fill;
    const int edge = c.edge - rampDrop;
    for (int f = 0; f < 6; f++)
    {
        const uint8_t *q = kFace[f];
        int fx[4], fy[4];
        for (int i = 0; i < 4; i++)
        {
            fx[i] = px[q[i]];
            fy[i] = py[q[i]];
        }
        if ((fx[1] - fx[0]) * (fy[2] - fy[0]) - (fy[1] - fy[0]) * (fx[2] - fx[0]) <= 0)
        {
            continue; // facing away
        }
        // Light from the top left, in front: the brightest ramp entry for faces facing it.
        int n[3];
        r.Apply(kNormal[f][0] * 256, kNormal[f][1] * 256, kNormal[f][2] * 256, n);
        const int light = -(n[0] + n[1] + n[2]);
        int shade = (light > 200 ? 0 : light > -60 ? 1 : 2) + rampDrop;
        if (shade > kColorRampSize - 1) shade = kColorRampSize - 1; // stay inside the ramp
        fillQuad(fx, fy, (Canvas::Pixel)(fill - shade));
        for (int i = 0; i < 4; i++)
        {
            plotLine(fx[i], fy[i], fx[(i + 1) & 3], fy[(i + 1) & 3], (Canvas::Pixel)edge);
        }
    }
}

// --- Scene -------------------------------------------------------------------------------

void spin(Cube &c, int speed)
{
    c.rx = randN(DIV);
    c.ry = randN(DIV);
    c.rz = randN(DIV);
    c.drx = randN(speed) + 2;
    c.dry = randN(speed) + 2;
    c.drz = randN(speed / 2 + 1) - speed / 4;
}

void spawnEnemy(Cube &e)
{
    const int kind = randN(4);
    e.alive = true;
    e.size = 8 + randN(6);
    e.x = (20 + randN(kW - 40)) << 8;
    e.y = -((e.size + randN(80)) << 8);
    e.vx = randN(97) - 48;
    e.vy = 80 + randN(140);
    e.fill = kFoeFill[kind];
    e.edge = kFoeEdge[kind];
    e.hp = 3 + randN(4);
    e.flash = 0;
    spin(e, 10);
}

void burst(const Cube &e)
{
    int made = 0;
    for (int i = 0; i < kFragNum && made < kFragsPerBurst; i++)
    {
        Cube &f = frags[i];
        if (f.alive) continue;
        const int kind = randN(6);
        f.alive = true;
        f.size = 2 + randN(4);
        f.x = e.x + ((randN(2 * e.size + 1) - e.size) << 8);
        f.y = e.y + ((randN(2 * e.size + 1) - e.size) << 8);
        f.vx = randN(1025) - 512;
        f.vy = randN(1025) - 640;
        f.fill = kFragFill[kind];
        f.edge = kFragEdge[kind];
        f.life = 30 + randN(25);
        f.flash = 0;
        spin(f, 40);
        made++;
    }
}

void initScene()
{
    ship = Cube{};
    ship.alive = true;
    ship.size = 7;
    ship.x = (kW / 2) << 8;
    ship.y = (kH - 34) << 8;
    ship.fill = SHIP_COLOR1;
    ship.edge = SHIP_COLOR2;
    spin(ship, 6);
    for (Cube &e : enemies) spawnEnemy(e);
    for (Cube &s : shots) s.alive = false;
    for (Cube &f : frags) f.alive = false;
    frameCount = 0;
}

void stepScene()
{
    frameCount++;

    // The ship drifts under the lowest enemy on screen and keeps firing.
    const Cube *target = nullptr;
    for (const Cube &e : enemies)
    {
        if (e.alive && e.y > 0 && (target == nullptr || e.y > target->y)) target = &e;
    }
    const int goal = target != nullptr ? target->x : (kW / 2) << 8;
    int dx = (goal - ship.x) / 12;
    if (dx > 3 << 8) dx = 3 << 8;
    if (dx < -(3 << 8)) dx = -(3 << 8);
    ship.x += dx;
    ship.rx += ship.drx;
    ship.ry += ship.dry;

    if (frameCount % kShotInterval == 0)
    {
        for (Cube &s : shots)
        {
            if (s.alive) continue;
            s = Cube{};
            s.alive = true;
            s.size = 3;
            s.x = ship.x;
            s.y = ship.y - ((ship.size + 4) << 8);
            s.vy = -(6 << 8);
            s.fill = SHOT_COLOR1;
            s.edge = SHOT_COLOR2;
            spin(s, 50);
            break;
        }
    }

    for (Cube &s : shots)
    {
        if (!s.alive) continue;
        s.y += s.vy;
        s.rx += s.drx;
        s.ry += s.dry;
        if (s.y < -(8 << 8))
        {
            s.alive = false;
            continue;
        }
        for (Cube &e : enemies)
        {
            const int reach = (e.size + 4) << 8;
            if (e.alive && e.y > 0 && s.x - e.x < reach && e.x - s.x < reach && s.y - e.y < reach && e.y - s.y < reach)
            {
                s.alive = false;
                e.flash = 3;
                if (--e.hp <= 0)
                {
                    burst(e);
                    spawnEnemy(e);
                }
                break;
            }
        }
    }

    for (Cube &e : enemies)
    {
        e.x += e.vx;
        e.y += e.vy;
        e.rx += e.drx;
        e.ry += e.dry;
        e.rz += e.drz;
        if (e.flash > 0) e.flash--;
        if (e.x < 12 << 8 || e.x > (kW - 12) << 8) e.vx = -e.vx;
        if (e.y > (kH + 24) << 8) spawnEnemy(e); // got through
    }

    for (Cube &f : frags)
    {
        if (!f.alive) continue;
        f.x += f.vx;
        f.y += f.vy;
        f.vy += 12; // falls
        f.rx += f.drx;
        f.ry += f.dry;
        f.rz += f.drz;
        if (--f.life <= 0) f.alive = false;
    }
}

void drawScene()
{
    for (const Cube &f : frags)
    {
        if (f.alive) drawCube(f, f.life < 10 ? 2 : f.life < 20 ? 1 : 0);
    }
    for (const Cube &e : enemies)
    {
        if (e.alive) drawCube(e, 0);
    }
    for (const Cube &s : shots)
    {
        if (s.alive) drawCube(s, 0);
    }
    drawCube(ship, 0);
}

// --- Frame loop --------------------------------------------------------------------------

/** @brief About 30 us without touching the bus (the loop runs from the cache). */
void idle()
{
    for (int i = 0; i < 300; i++)
    {
        __asm__ volatile("nop");
    }
}

/** @brief Reads the v-blank count the master's interrupt writes, past the slave cache. */
uint32_t vblankCount()
{
    return *reinterpret_cast<const volatile uint32_t *>(reinterpret_cast<uintptr_t>(&vblanks) | 0x20000000u);
}

void onVblank() { vblanks++; }

/** @brief Clips r to the frame. */
Rect clip(Rect r)
{
    if (r.x0 < 0) r.x0 = 0;
    if (r.y0 < 0) r.y0 = 0;
    if (r.x1 > kW - 1) r.x1 = kW - 1;
    if (r.y1 > kH - 1) r.y1 = kH - 1;
    return r;
}

void runAnimation()
{
    initScene();
    Rect previous = kEmpty;
    uint32_t shown = vblankCount();
    while (!readUncached(stopRequested))
    {
        // 30 fps: two scene steps a frame; half the copies of 60 fps on the shared bus.
        while (vblankCount() - shown < 2) idle();
        shown = vblankCount();
        startBufCopy(); // the frame drawn last time round
        waitBufCopy();  // buf is read: free to draw the next one

        for (int y = previous.y0; y <= previous.y1; y++) // erase the last frame's cubes
        {
            memset(frame + y * kW + previous.x0, 0, previous.x1 - previous.x0 + 1);
        }
        stepScene();
        stepScene();
        drawn = kEmpty;
        drawScene();
        previous = clip(drawn);
    }
}

class LoadingAnimTask : public SlaveTask
{
protected:
    void Do() override
    {
        purgeCpuCache(); // frame and rnd were set by the master
        runAnimation();
    }
};

LoadingAnimTask task;
bool running;
} // namespace

void startLoadingAnimation()
{
    if (running || !startBufCopy())
    {
        return; // before initSDL() or in tate (the playfield is then a VDP1 sprite)
    }
    waitBufCopy();
    frame = buf; // unused until the title or game starts, which stops the animation first
    memset(frame, 0, kW * kH);
    rnd = timeSeed();
    stopRequested = false;
    SRL::Core::OnVblank += onVblank;
    running = true;
    SRL::Slave::ExecuteOnSlave(task);
}

void stopLoadingAnimation()
{
    if (!running)
    {
        return;
    }
    stopRequested = true;
    while (!task.IsDone())
    {
    }
    running = false;
    SRL::Core::OnVblank -= onVblank;
    waitBufCopy();
    memset(frame, 0, kW * kH); // clear the playfield layer: the title draws its own
    startBufCopy();
    waitBufCopy();
}
