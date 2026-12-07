// The picture's size and the wide view (shared by the port core and the
// patched game code, so plain C with stdint only).
//
// Main Screen Settings > Size: DS, a 256x192 picture; Fit, 320x240 (the
// bottom screen's size); 3DS, 400x240 (the top screen's; Fit while the game
// is on the bottom screen). Most of the game draws its 240x160 picture in the
// middle of it, with a black border. Dungeon floors and ground maps use the
// wide view: the game draws more of the world around the same spot, the GBA
// screen's (0,0) at screen (WIDE_OX, 0), the camera keeping the player near
// the screen's middle (SCREEN_H / 2 lines down).
#ifndef PORT_VIEW_H
#define PORT_VIEW_H

#include <stdint.h>

#define SCREEN_W_MAX 400
#define SCREEN_H_MAX 240
// The current size (DS, Fit or 3DS; 256x192 in GBA size), kept up to date by
// Port_UpdateScreenSize() (port/core/options.c) whenever the settings change.
extern int gPortScreenW, gPortScreenH;
void Port_UpdateScreenSize(void);
#define SCREEN_W gPortScreenW
#define SCREEN_H gPortScreenH
#define WIDE_OX ((SCREEN_W - 240) / 2) // screen x of GBA x 0 in the wide view
#define NARROW_OX WIDE_OX               // and in the narrow (GBA-sized) view
#define NARROW_OY ((SCREEN_H - 160) / 2)

// The sprites' y, whole (OAM keeps 8 bits, too few for 240 lines): written
// with OAM by the game (sprite.c); used for an entry while its low 8 bits
// still match the entry's y.
extern int16_t gPortOamY[128];

// Window 1's edges in screen x (wide view) for lines where the game worked
// them out from positions past the GBA screen's edges, which WIN1H cannot
// hold (window_buffer.c: the dim outside a room on dark floors). Used for a
// line while `valid` and its WIN1H is still `reg`; lo > hi: inverted (the
// window is x >= lo or x < hi).
struct PortWinX
{
    uint16_t reg;
    uint8_t valid;
    int16_t lo, hi;
};
extern struct PortWinX gPortWin1X[SCREEN_H_MAX];

// Wide view: on while a dungeon floor or a ground map is shown (set by the
// game patches; read when a frame starts).
extern uint8_t gPortWideView;

// The framed view's border in the picture's own colour (near its top left)
// instead of black: set by the game while a white screen shows (the opening
// warning and Nintendo screens), so it covers the whole drawing size.
extern uint8_t gPortBorderFill;

// The title screen in the wide view (set by the game every frame it shows
// it, like gPortWideView): its sea carried on to the sides (past the GBA's
// sea band) and down to the screen's bottom (frame.c: ListTitleSea on the
// GPU, ExtendTitleSea when drawn by the CPU).
extern uint8_t gPortTitleView;

// The title's main menu in the wide view (set by the game every frame it
// shows it, like gPortWideView): its picture (BG2 and BG3) not drawn; behind
// everything instead, a menu background bundled with the port (Makefile:
// build/menu_bgs, tools/menu_bgs.py) at the drawing size: picture
// gPortMenuPicIndex, at brightness gPortMenuPicLevel (0-31, as the game's
// palette fades). Port_MenuPicCount: how many there are (0: none, the
// game's own pictures as on the GBA); Port_MenuPicPick: one at random.
extern uint8_t gPortMenuPic, gPortMenuPicIndex, gPortMenuPicLevel;
int Port_MenuPicCount(void);
int Port_MenuPicPick(void);

// Backgrounds drawn by the game for the wide view, instead of from VRAM: a
// 64x64-entry map (512x512 pixels, wrapping) and its scroll, in GBA screen
// coordinates (the pixel at GBA screen (0,0) is map pixel (scrollX, scrollY)).
#define PORT_WIDE_BLACK 0xFFFF // map entry drawn opaque black
struct PortWideBg
{
    uint16_t *map;  // NULL: the background is drawn from VRAM as usual
    int32_t scrollX, scrollY;
};
extern struct PortWideBg gPortWideBg[4];

// Stereoscopic 3D (GPU Drawing, the 3D slider up: gpulist.c Stereo_Quads):
// in a dungeon, the floor's cells each at a depth of their own, walls nearer
// than the floor, water and lava a little further. Set by the game every
// dungeon frame (dungeon_vram.c); `on` counts down each frame (frame.c). The grid's
// cells are STEREO_CELL pixels of the floor's map; cell (cx0 + c, cy0 + r)'s
// depth is depth[r][c]; map pixel (0, 0) is at the list's (originX,
// originY[bg]) for each of the floor's backgrounds (bgs: bit n, BG n).
#define STEREO_CELL 24
#define STEREO_COLS 20
#define STEREO_ROWS 13
enum { STEREO_FLOOR, STEREO_WALL, STEREO_LOW };
// Each layer's depth (Game Options > Graphics Options > 3D Settings): in
// half pixels each eye's picture moves at the slider's top, out of the screen
// (positive) or into it (negative)
enum { STEREO_LAYER_FLOOR, STEREO_LAYER_WALL, STEREO_LAYER_LOW, STEREO_LAYER_SPRITE, STEREO_LAYER_UI, STEREO_LAYERS };
#define STEREO_LAYER_MAX 10
typedef struct {
    uint8_t on;
    uint8_t bgs;
    int16_t originX, originY[4];
    int16_t cx0, cy0;
    uint8_t depth[STEREO_ROWS][STEREO_COLS];
    int8_t layer[STEREO_LAYERS]; // (STEREO_LAYER_*)
} PortStereoMap;
extern PortStereoMap gPortStereo;

// Backgrounds drawn from VRAM as a GBA-sized picture repeated over the wide
// screen, one copy centred (full-screen move effects), while unscrolled.
extern uint8_t gPortTileBg[4];

// Wide view: BG0's top row (the dungeon's floor, level and HP) drawn this
// many lines lower (set by the game in dungeons; 0 elsewhere).
extern uint8_t gPortHudLines;
// ... then also drawn this many pixels further left, and its HP bar (BG0
// tiles from column 18) from gPortHudBar instead: 4bpp tiles of 8 rows, one
// pixel per HP, up to PORT_HUD_BAR_LEN pixels: as far as 8 pixels from the
// screen's right (the HP bar starts at x 152 in every wide size: DS 96, the
// game's own; Fit 160; 3DS 240). PORT_HUD_BAR_MAX: the most, for the storage.
extern uint8_t gPortHudLeft;
#define PORT_HUD_BAR_MAX 240
#define PORT_HUD_BAR_LEN (SCREEN_W - 160 < 96 ? 96 : SCREEN_W - 160 > PORT_HUD_BAR_MAX ? PORT_HUD_BAR_MAX : SCREEN_W - 160)
extern uint32_t gPortHudBar[PORT_HUD_BAR_MAX];

// GPU Drawing's fades (docs/GPU.md): for each palette entry as it is in
// palette memory, the colour it was made from (its base) and the fade that
// made it: each channel base * mul / 256 + add (add: 0-255, on the 8-bit
// scale; mul 256 and add 0: no fade). Kept by the game's palette buffer
// (bg_palette_buffer.c) and copied when the buffer is (value: the colour then;
// an entry whose palette memory differs was written some other way).
typedef struct {
    uint16_t mul;
    uint8_t add[3];
    uint8_t pad[3]; // (8 bytes: the game's code makes every structure's size a multiple of 4)
} PortPalFade;
_Static_assert(sizeof(PortPalFade) == 8, "PortPalFade: the game's size and the core's must match");
extern uint16_t gPortPalBase[512], gPortPalValue[512];
extern PortPalFade gPortPalFade[512];

#endif
