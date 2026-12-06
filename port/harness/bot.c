// The test harness's player (--bot): walks a dungeon floor by floor, to every
// item it can see, then to the stairs, attacking whatever stands in its way;
// now and then turns the leader in place (Y, the DS's Rotate Mode) beside
// another Pokémon. Long unattended runs, for bugs that take hours to show
// (GPU Drawing's sprites). Harness only: never in the 3DS build.
#include "global.h"
#include "port_game.h"
#include "structs/str_dungeon.h"
#include "structs/map.h"
#include "structs/dungeon_entity.h"
#include "constants/direction.h"
#include "dungeon_map_access.h"
#include "dungeon_util.h"
#include "dungeon_range.h"
#include "dungeon_pos_data.h"
#include "run_dungeon.h"
#include "items.h"
#include "port_cheats.h"
#include "constants/item.h"

void Backend_Log(const char *fmt, ...);
uint64_t Port_FrameCount(void);
extern uint8_t gPortFieldControl;

#define MAP_W 56
#define MAP_H 32

enum {
    K_A = 1 << 0, K_B = 1 << 1, K_RIGHT = 1 << 4, K_LEFT = 1 << 5, K_UP = 1 << 6, K_DOWN = 1 << 7,
    K_R = 1 << 8, K_Y = 1 << 10,
};

static u32 sFrame;
static u8 sVisited[MAP_H][MAP_W]; // item tiles already gone to (this floor)
static Dungeon *sDungeonSeen;
static s32 sFloorSeen = -1;
static s16 sLastX = -1, sLastY = -1;
static u32 sStill;           // frames the leader hasn't moved while it should
static u32 sRotateUntil;     // turning in place (Y held) until this frame
static u32 sNextRotate = 1200;
static u32 sFloors, sItems;

static u16 DirKeys(int d)
{
    const DungeonPos *o = &gAdjacentTileOffsets[d];
    return (o->x > 0 ? K_RIGHT : o->x < 0 ? K_LEFT : 0) | (o->y > 0 ? K_DOWN : o->y < 0 ? K_UP : 0);
}

static int IsItem(const Tile *t)
{
    return t->object != NULL && GetEntityType(t->object) == ENTITY_ITEM;
}

static int IsEnemy(Entity *e)
{
    return e != NULL && GetEntityType(e) == ENTITY_MONSTER && GetEntInfo(e)->isNotTeamMember;
}

// The first step (a direction) of the shortest way from the leader to the
// nearest tile `want` takes, or -1; *goal: where it is
static int sCross = CROSSABLE_TERRAIN_REGULAR; // (a Mobile Scarf: through walls)
static s16 sDist[MAP_H][MAP_W];
static s8 sFirst[MAP_H][MAP_W];

static int PathTo(int lx, int ly, int (*want)(int x, int y), int *gx, int *gy)
{
    static u16 queue[MAP_W * MAP_H];
    int head = 0, tail = 0;
    memset(sDist, 0xFF, sizeof(sDist));
    sDist[ly][lx] = 0;
    sFirst[ly][lx] = -1;
    queue[tail++] = (u16)(ly * MAP_W + lx);
    while (head < tail) {
        int x = queue[head] % MAP_W, y = queue[head] / MAP_W;
        head++;
        if ((x != lx || y != ly) && want(x, y)) {
            *gx = x;
            *gy = y;
            return sFirst[y][x];
        }
        const Tile *t = GetTile(x, y);
        for (int d = 0; d < NUM_DIRECTIONS; d++) {
            if (!(t->walkableNeighborFlags[sCross] & (1 << d)))
                continue;
            int nx = x + gAdjacentTileOffsets[d].x, ny = y + gAdjacentTileOffsets[d].y;
            if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H || sDist[ny][nx] >= 0)
                continue;
            const Tile *n = GetTile(nx, ny);
            // (enemies: through them, attacking on the way; not past them diagonally)
            sDist[ny][nx] = sDist[y][x] + 1 + (IsEnemy(n->monster) ? 4 : 0);
            sFirst[ny][nx] = (x == lx && y == ly) ? d : sFirst[y][x];
            queue[tail++] = (u16)(ny * MAP_W + nx);
        }
    }
    return -1;
}

static int WantItem(int x, int y)
{
    return !sVisited[y][x] && IsItem(GetTile(x, y));
}

static int WantStairs(int x, int y)
{
    return (GetTile(x, y)->terrainFlags & TERRAIN_TYPE_STAIRS) != 0;
}

static int WantEnemy(int x, int y)
{
    return IsEnemy(GetTile(x, y)->monster);
}

static int NextToMonster(int lx, int ly)
{
    for (int d = 0; d < NUM_DIRECTIONS; d++) {
        const Tile *t = GetTile(lx + gAdjacentTileOffsets[d].x, ly + gAdjacentTileOffsets[d].y);
        if (t->monster != NULL && GetEntityType(t->monster) == ENTITY_MONSTER)
            return 1;
    }
    return 0;
}

uint32_t Bot_Seed(void);

uint16_t Bot_Keys(uint16_t keys)
{
    static uint16_t sKeys;
    static u32 sLastPoll = 0xFFFFFFFF;
    u32 now = (u32)Port_FrameCount();
    if (now == sLastPoll)
        return sKeys; // (once a frame)
    sLastPoll = now;
    sFrame++;
    sKeys = keys;
    if (gDungeon == NULL) {
        sDungeonSeen = NULL; // (outside: the --press keys only)
        return sKeys;
    }
    if (sDungeonSeen != gDungeon) { // a new dungeon: the toolbox emptied
        sDungeonSeen = gDungeon;
        for (int i = 0; i < INVENTORY_SIZE; i++)
            gTeamInventoryRef->teamItems[i].flags = 0;
        Backend_Log("bot: in a dungeon: toolbox emptied");
        sFloorSeen = -1;
    }
    if (gDungeon->unk644.dungeonLocation.floor != sFloorSeen) {
        sFloorSeen = gDungeon->unk644.dungeonLocation.floor;
        memset(sVisited, 0, sizeof(sVisited));
        sFloors++;
        Backend_Log("bot: floor %d (floors %lu, items gone to %lu)", sFloorSeen, (unsigned long)sFloors, (unsigned long)sItems);
    }
    Entity *leader = GetLeader();
    if (leader == NULL || !EntityIsValid(leader)) {
        sKeys |= (sFrame % 40) < 2 ? K_A : 0;
        return sKeys;
    }
    sCross = PortCheats_HeldItem(leader, ITEM_MOBILE_SCARF) ? CROSSABLE_TERRAIN_WALL : CROSSABLE_TERRAIN_REGULAR;
    int lx = leader->pos.x, ly = leader->pos.y;
    if (lx < 0 || ly < 0 || lx >= MAP_W || ly >= MAP_H)
        return sKeys;
    const Tile *here = GetTile(lx, ly);
    if (IsItem(here) && !sVisited[ly][lx]) {
        sVisited[ly][lx] = 1;
        sItems++;
    }
    int free = gPortFieldControl != 0;
    if (lx != sLastX || ly != sLastY) {
        sLastX = (s16)lx;
        sLastY = (s16)ly;
        sStill = 0;
    } else {
        sStill++;
    }

    // Turning in place beside another Pokémon (Y held, a direction a few frames each)
    if (sFrame < sRotateUntil) {
        sKeys |= K_Y;
        if ((sFrame / 6) % 2 == 0)
            sKeys |= DirKeys((int)(sFrame / 12) % NUM_DIRECTIONS);
        return sKeys;
    }
    if (free && sFrame >= sNextRotate && NextToMonster(lx, ly)) {
        u32 seed = Bot_Seed(); // (--bot-seed: nonzero, turning more often and longer)
        sRotateUntil = sFrame + (seed ? 300 : 180);
        sNextRotate = sFrame + (seed ? 200 + (sFrame * seed) % 400 : 900 + (sFrame * 7919u) % 1200);
        Backend_Log("bot: turning in place (Y) beside a Pokémon");
        sKeys |= K_Y;
        return sKeys;
    }

    if (!free) {
        // A message, a menu, a cutscene: on the stairs, Proceed (A); else
        // read on (A), leaving menus (B) when A doesn't change anything
        if (here->terrainFlags & TERRAIN_TYPE_STAIRS) {
            int items = 0, gx, gy;
            items = PathTo(lx, ly, WantItem, &gx, &gy) >= 0;
            sKeys |= (sFrame % 20) < 2 ? (items ? K_B : K_A) : 0;
        } else if (sStill > 600 && (sFrame % 60) < 2) {
            sKeys |= K_B;
        } else {
            sKeys |= (sFrame % 16) < 2 ? K_A : 0;
        }
        return sKeys;
    }

    int gx = -1, gy = -1;
    int d = PathTo(lx, ly, WantItem, &gx, &gy);
    if (d < 0)
        d = PathTo(lx, ly, WantStairs, &gx, &gy);
    if (d < 0)
        d = PathTo(lx, ly, WantEnemy, &gx, &gy);
    if (d < 0) {
        if (here->terrainFlags & TERRAIN_TYPE_STAIRS) // (standing on them: the menu again)
            sKeys |= (sFrame % 60) < 2 ? K_B : 0; // (B in the field: the stairs' menu? no: does nothing)
        sKeys |= (sFrame % 30) < 2 ? K_A : 0;
        return sKeys;
    }
    const Tile *next = GetTile(lx + gAdjacentTileOffsets[d].x, ly + gAdjacentTileOffsets[d].y);
    if (IsEnemy(next->monster)) {
        // face it (Y + the direction: turning only), then attack
        if (leader->axObj.info.monster != NULL && GetEntInfo(leader)->action.direction != d)
            sKeys |= K_Y | ((sFrame % 4) < 2 ? DirKeys(d) : 0);
        else
            sKeys |= (sFrame % 8) < 2 ? K_A : 0;
        return sKeys;
    }
    sKeys |= DirKeys(d);
    if (d & 1)
        sKeys |= K_R; // (diagonals: R held, so a half-pressed one doesn't go straight)
    if (sStill > 240 && (sFrame % 30) < 2)
        sKeys = (uint16_t)((sKeys & ~0xF0) | K_A); // (not moving: something in the way)
    return sKeys;
}
