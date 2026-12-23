/*
 * mm2_extras.c - Mega Man 2's additions to the NESRecomp cycle host
 * (cyc_host_extras.h). Copied from NinjaGaiden1Recomp/src/ng1_extras.c (which grew from
 * Contra's and Ninja Gaiden II's). Notes below about the HUD, the lanterns, Ryu, the
 * train, the Waterfall and Bill/Lance still describe NG1, NG2 and Contra until
 * Mega Man 2 is measured (Phase 5). Phase 1 (notes.txt): MMC1 + CHR RAM, one scroll
 * write per frame (no HUD split), no sprite-0 hit.
 *
 * Presentation and observation only: nothing here changes what the emulated
 * machine does. Features are added one at a time, each with an Off setting.
 *
 *   Edge crop     config.ini [Game] OverscanTop/Bottom/Left/Right (default 8
 *                 each), --overscan T,B,L,R for one run. Menu: Picture.
 *
 *   No flicker    [Game] NoSpriteLimit (default 1): the NES draws at most 8
 *                 sprites per line and the game takes turns when more share
 *                 a line. This redraws the picture from the background and
 *                 every sprite in OAM, every frame (the mask comes from OAM,
 *                 never from comparing colours). [Game] SpriteOrder: where
 *                 two overlap, 0 the game's OAM order (it rotates every
 *                 frame), 1 (default) lower on screen in front, ties by X,
 *                 tile and attributes, never by slot.
 *
 *   Smooth motion [Game] PresentRate (0 = 60, or 120/180/240): extra
 *                 pictures between the NES's frames. Every scroll band (the
 *                 HUD, the playfield, each layer of the train) glides on its
 *                 own from its previous position to its current one (drawn
 *                 up to 1/60 s behind the game, like DD2 and Blades of
 *                 Steel). Steps above 8 px (a jump or a new screen) are not
 *                 glided; cinema scenes never are. The gap a band leaves at
 *                 its edge (at most 8 px) is under the edge crop.
 *                 [Game] CharGlide (default 1): characters glide too. Each
 *                 frame every sprite is matched to the same tile in the
 *                 previous frame, touching sprites are grouped into
 *                 characters, and a character glides only when 70% of its
 *                 matched pieces agree on one movement. Unsure ones stay
 *                 where the game put them on screen. 0: every sprite stays
 *                 where the game put it on screen.
 *                 Vertical scrolling glides the same way (Waterfall).
 *                 [Game] SteadyShots (default 1): Contra draws every
 *                 player shot only every other frame; a small sprite seen
 *                 blinking that way is drawn in the frames it is missing,
 *                 at its last position plus its own motion (see SteadyShot).
 *                 [Game] EmuThread (default 1): with PresentRate above 60,
 *                 the next NES frame runs on a second core while the
 *                 in-between pictures are shown (the engine's
 *                 present_from_snapshot, as Blades of Steel). Without it
 *                 (DD2 v1's way) the pacing log showed NG2's frames take
 *                 6.7 ms (median) to 10-12 ms, the pictures can only come
 *                 after that, and about a third of them were dropped:
 *                 180 gave ~110 pictures a second, unevenly spaced. With it,
 *                 in-between pictures read only what prepare() copied.
 *
 *   Screen shake  [Game] ScreenShake: 0 (default) holds the scenery still
 *                 when the game shakes it (the Act 1 boss: the playfield
 *                 jumps 4 px every other frame for ~1 s; sprites are not
 *                 shaken), 1 as the game. Sideways shakes only. The first
 *                 shaken frame shows (it is only known as a shake when the
 *                 next frame undoes it).
 *
 *   Picture size  [Game] PresentScale (default 4): the picture is always
 *                 drawn at this many times the NES size (constant, so the
 *                 window never changes size when features change).
 *
 *   --scroll-log FILE  One line per frame: the screen's scroll BANDS. A band
 *                      is a run of lines that continue one picture (same X,
 *                      next row); a new band starts at every mid-frame scroll
 *                      split: the HUD at the top, and the train stage's
 *                      layers if it has them. Each band is "line:x,y" (the
 *                      first line, its scroll X 0-511 and Y 0-479), or
 *                      "line:off" where the background is switched off.
 *                      Then sprites on screen and the busiest line's count.
 *   --oam-log FILE     The frame's 64 OAM entries (Y tile attr X, hex).
 *   --ppu-log FILE     Per frame: the 32 palette bytes (flashes, lightning),
 *                      a checksum of each 1 KB CHR window $0000-$1FFF as the
 *                      frame ended (which banks animate), and every line
 *                      where the background/sprite pattern table, 8x16
 *                      sprites or $2001 changed from the line above.
 *                      The scroll log also checks the redrawn picture: on
 *                      lines with 8 sprites or fewer, drawn in the game's
 *                      order, it must match the NES's own picture exactly
 *                      ("check" = mismatched pixels / lines compared). A
 *                      mismatch means the sprites' CHR changed mid-frame.
 */
#include "cyc_host_extras.h"
#include "cyc_core.h"
#include "cyc_render.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

enum {
    NES_W = 256,
    NES_H = 240,
    SCROLL_H = 480,      /* background Y, 0-479 (lower nametables from 240) */
    MAX_BANDS = 32,      /* written per frame; more are counted, not listed */
    CROP_MAX = 64,
    SCALE_MAX = 6,
};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- settings ---- */
typedef struct { int top, bottom, left, right; } Crop;
#define MM2_DEFAULT_CROP { 8, 8, 8, 8 }
static Crop s_crop_saved = MM2_DEFAULT_CROP, s_crop = MM2_DEFAULT_CROP;
static int  s_unlimit_saved = 1, s_unlimit = 1;
static int  s_order_saved = 1, s_order = 1;
static int  s_scale_saved = 4, s_scale = 4;
static int  s_rate_saved;                          /* s_present_rate: 0 = 60 pictures a second */
static int  s_glide_saved = 1, s_glide = 1;
static int  s_thread_saved = 1, s_thread = 1;
/* Screen (menu Smooth motion -> Screen, config ScreenType, Dec 3): one switch
 * for the kind of display. 0 high-refresh monitor: 240 pictures a second,
 * VSync off (FreeSync/G-Sync). 1 60 Hz TV (plasma, CRT): the NES's own 60,
 * VSync on (the engine then paces the console at the TV's exact rate),
 * integer scaling on, linear filter off. A plasma or CRT shows motion sharply
 * by itself, and its HDMI input takes 60 Hz only: extra pictures would only
 * tear. The other picture features (no flicker, flashes, waterfalls, the
 * continue screen) stay on either way. */
enum { SCREEN_MONITOR, SCREEN_TV, SCREEN_MODES };
static int  s_screen_saved = SCREEN_MONITOR, s_screen = SCREEN_MONITOR;
/* Even scrolling at 60 (config Even60, default 1, Dec 3): the eased camera and
 * the character glide also at 60 pictures a second, one picture per frame at
 * the eased position (a quarter-pixel grid at the 4x picture). On a plasma
 * the NES's own 1,1,2,1,1,2 px steps (Mega Man's 1.375 px walk) read as an
 * uneven, stuttering background; this moves it 1.375 px every frame. */
static int  s_even60_saved = 1, s_even60 = 1;
static int  s_present_rate;
static bool smooth_rate(void) { return s_present_rate > 60 || s_even60; }
#if defined(__GNUC__)
/* the window's settings (cyc_sdl.c); absent in builds without a window */
extern void cyc_host_display_set(int vsync, int integer_scale, int linear_filter) __attribute__((weak));
#define MM2_HAVE_DISPLAY_SET (cyc_host_display_set != NULL)
#else
#define MM2_HAVE_DISPLAY_SET 1
#endif
static int  s_shake_saved = 0, s_shake = 0;       /* ScreenShake: 1 as the game, 0 (default) steady */     /* EmuThread: next frame on a 2nd core during in-between pictures */
static CycHostExtras s_extras;                     /* defined at the end */
static int    s_still_saved = 55, s_still = 55;   /* StillSoften: % when the camera stands still, 0 off (Medium here; Ninja Gaiden 40) */
/* No slowdown (config NoSlowdown, menu Smooth motion, default off, Dec 23):
 * the one setting here that changes the machine and not just the picture. The
 * NES runs out of time with many birds or shrimp on screen and the game skips
 * frames. The engine's extra blank lines before the NMI give the game's code
 * more time per frame; sound, picture rate and game speed stay the same.
 * Recorded bird fights: 17, 14 and 4 skipped frames -> 0 (32 lines were
 * already enough; 128 leaves room). -1: not set, leave the machine alone
 * (headless runs with --extra-scanlines). */
enum { NOSLOW_LINES = 128 };
static int    s_noslow = -1;
static double s_still_prev, s_still_cur;          /* last frame's softening, this frame's (0..1) */

static FILE *s_scroll_log, *s_oam_log, *s_ppu_log;
static long  s_frame;

/* Line y continues the picture of line y - 1: background on for both, same
 * X, next row (a nametable's row 239 wraps to its own row 0). */
static bool continues(int y)
{
    if (!(cyc_render_line_mask(y) & 0x08) || !(cyc_render_line_mask(y - 1) & 0x08)) return false;
    if (cyc_render_line_scroll_x(y) != cyc_render_line_scroll_x(y - 1)) return false;
    int a = cyc_render_line_scroll_y(y - 1), b = cyc_render_line_scroll_y(y);
    if (b == (a + 1) % SCROLL_H) return true;
    return a % 240 == 239 && b == a - 239;
}

static int busiest_line(void)
{
    const uint8_t *oam = cyc_render_oam();
    int most = 0;
    for (int py = 0; py < NES_H; ++py) {
        int rows = cyc_render_line_sprite16(py) ? 16 : 8, n = 0;
        for (int slot = 0; slot < 64; ++slot) {
            int r = py - (oam[slot * 4] + 1);
            if (oam[slot * 4] < 0xEF && r >= 0 && r < rows) ++n;
        }
        if (n > most) most = n;
    }
    return most;
}


/* ---- the redrawn picture ----
 * The machine's own picture, the background alone (the engine's capture,
 * with every mid-frame split and raster effect as the game drew it) and
 * every sprite from OAM on top, without the 8-per-line limit. */
static uint32_t s_native[NES_W * NES_H];
static uint32_t s_bg[NES_W * NES_H];
static uint8_t  s_bgop[NES_W * NES_H];
/* The last two frames' backgrounds, with where the camera was (Mega Man 2's
 * screen scrolls: notes.txt Phase 6). While the smoothing trails a vertical
 * scroll, a picture shifted up to 8 px shows the NES's hidden edge lines
 * (0-7, 232-239) - and the game writes the next screen there (it wraps
 * inside one nametable): garbled grass at the bottom going up. Those rows
 * of the stage were on screen, clean, a frame or two before. */
/* Measured on an up-scroll (piece 12): the game's own garbage reaches 16
 * lines up from the bottom edge, 8 of them visible on a real NES (Mesen
 * shows a faint band of the next screen's grass across the whole width).
 * While the screen scrolls vertically, the 8 lines inside each crop edge
 * also come from the frame that showed that stage row cleanly: 16 px back
 * at 4 px a frame is 4 frames. */
enum { BG_HIST = 4, VSCROLL_EDGE = 8, VSCROLL_HOLD = 4 };
static int s_vscroll_age = 99;            /* frames since the camera band last moved up/down */
static uint32_t s_bgh[BG_HIST][NES_W * NES_H];
static uint8_t  s_bgoph[BG_HIST][NES_W * NES_H];
static long     s_bgh_x[BG_HIST], s_bgh_y[BG_HIST], s_bgh_gen[BG_HIST];
static bool     s_bgh_ok[BG_HIST];
static long     s_bg_x, s_bg_y, s_bg_gen; static bool s_bg_ok;   /* s_bg's camera */
static long     s_bgh_frame = -1;
/* ---- colour cycling crossfade (ColourFade) ----
 * Bubble Man's waterfalls flow by palette cycling: the water's colours step
 * every ~5 frames (118 changes in 600 frames, no tile changes). Walking past
 * the harsh white/blue pattern, the eye follows the scenery and the colours
 * snap 12 times a second ("the waterfalls flash when you move"). Smooth:
 * after a background palette change, the pictures fade from the previous
 * frame's background (lined up with the camera) to the new colours over the
 * time until the next change, so the water flows continuously at the game's
 * own speed. 0 as the game, 1 smooth (default). */
static int      s_cfade_saved = 1, s_cfade = 1;
static uint32_t s_fade_bg[NES_W * NES_H], s_bgmix[NES_W * NES_H];
static long     s_fade_x, s_fade_y, s_fade_gen, s_fade_start = -99, s_pal_change_prev = -99;
static int      s_fade_period = 5;
static bool     s_fade_ok, s_pal_have;
static uint8_t  s_pal_prev[16];
static long     s_fade_frame = -1;
/* ---- flowing colours (FlowingColours) ----
 * The same waterfalls: palette 3 rotates $11/$20/$21 (blue, white, light
 * blue) through its three entries, so a band of bright white runs down the
 * water ("it's the harsh white"). Measured per frame at the frame's end: an
 * entry that keeps changing in small steps (1-6 background entries at once,
 * not a flash or a new screen) at least 3 times in 30 frames is flowing.
 * Waterfalls only: Air Man's clouds (palette 0, a step every 17-51 frames)
 * were also handled for a while (a 90-frame window, a 3 s hold, a palette
 * flowing as one), which made the rule loose; removed Dec 3 - palette 0 is
 * never touched and the clouds are as the game draws them.
 * Calm: its colours are pulled 70% toward the average of the colours it
 * cycles through - the flow stays, the white is gone. Still: the same soft
 * colours, held at the frame the flow was first seen: the water stands still.
 * The background's pixels are told apart by their palette entry (nametable,
 * attribute and pattern at each line's scroll), never by colour: the same
 * white elsewhere on the screen stays white. Never in the self-check. */
enum { FLOW_GAME, FLOW_CALM, FLOW_STILL, FLOW_MODES };
enum { FLOW_HOLD = 30, FLOW_WINDOW = 30, FLOW_MIN_CHANGES = 3, FLOW_MAX_STEP = 6, FLOW_CALM_PCT = 70 };
static int      s_flow_saved = FLOW_CALM, s_flow = FLOW_CALM;
static long     s_flow_frame = -1;
static uint8_t  s_flow_last[16];
static bool     s_flow_have;
static long     s_flow_when[16][FLOW_MIN_CHANGES];   /* the entry's last changes (frames) */
static uint8_t  s_flow_seen[16][8]; static int s_flow_nseen[16];   /* values it cycled through */
static bool     s_flowing[16], s_flow_any;
static uint8_t  s_flow_ref[16]; static bool s_flow_ref_ok;          /* Still: the frame first seen */
static uint32_t s_flow_col[16];
static int      s_flow_hold[16];                                   /* frames it stays flowing without a change */
static int      s_flow_stage;                                      /* frames since the energy bar was seen, counting down */
static int      s_soft_nobar = 999, s_soft_amt;  /* soften_menu: frames without the energy bar; strength 0-12 */
enum { SOFT_NOBAR = 8, SOFT_RAMP = 12, SOFT_MAX_SPR = 1, SOFT_SETTLE = 30 };
static bool energy_bar(const uint8_t *o);
static uint8_t  s_at[NES_W * NES_H];      /* sprite pixel: 1 in front of the background, 2 behind */
static uint32_t s_spr[NES_W * NES_H];
static uint32_t s_comp[NES_W * NES_H];
static uint32_t s_big[NES_W * SCALE_MAX * NES_H * SCALE_MAX];
static bool     s_big_drawn;   /* s_big holds a smoothed picture, not the cached native one */
static int      s_slots[64], s_nslots;
static long     s_prepared = -1;
static bool     s_have_comp;

/* Lower on screen in front. The game rotates its sprite list every frame,
 * so ties are broken by X, tile and attributes, never by slot: the same
 * overlap draws the same way every frame. */
static bool in_front(const uint8_t *a, const uint8_t *b)
{
    if (a[0] != b[0]) return a[0] > b[0];
    if (a[3] != b[3]) return a[3] < b[3];
    if (a[1] != b[1]) return a[1] < b[1];
    return a[2] < b[2];
}

static void sprite_order(int order)
{
    const uint8_t *oam = cyc_render_oam();
    s_nslots = 0;
    for (int slot = 0; slot < 64; ++slot)
        if (oam[slot * 4] < 0xEF) s_slots[s_nslots++] = slot;
    if (order != 1) return;
    for (int i = 1; i < s_nslots; ++i) {
        int v = s_slots[i], j = i;
        while (j > 0 && in_front(oam + v * 4, oam + s_slots[j - 1] * 4)) { s_slots[j] = s_slots[j - 1]; --j; }
        s_slots[j] = v;
    }
}

static uint16_t sprite_pattern(const uint8_t *o, bool tall, uint16_t table, int row)
{
    return tall ? (uint16_t)(((o[1] & 1) ? 0x1000 : 0) + (o[1] & 0xFE) * 16 + (row >= 8 ? 16 : 0))
                : (uint16_t)(table + o[1] * 16);
}

/* Every sprite, no 8-per-line limit, in s_slots order: s_spr gets the top
 * opaque sprite pixel's colour, s_at 1 (in front) or 2 (behind the
 * background). Like the NES, the first opaque sprite takes the pixel even
 * when it is behind the background. */
static void sprite_layer(void)
{
    memset(s_at, 0, sizeof(s_at));
    const uint8_t *oam = cyc_render_oam();
    uint32_t col[16];
    for (int i = 0; i < 16; ++i) col[i] = cyc_render_color(16 + i);
    for (int py = 0; py < NES_H; ++py) {
        uint8_t mask = cyc_render_line_mask(py);
        if (!(mask & 0x10)) continue;
        bool tall = cyc_render_line_sprite16(py);
        int rows = tall ? 16 : 8;
        uint16_t table = cyc_render_line_sprite_table(py);
        uint8_t *at = s_at + py * NES_W;
        uint32_t *out = s_spr + py * NES_W;
        for (int k = 0; k < s_nslots; ++k) {
            const uint8_t *o = oam + s_slots[k] * 4;
            int r = py - (o[0] + 1);
            if (r < 0 || r >= rows) continue;
            unsigned attr = o[2];
            int row = (attr & 0x80) ? rows - 1 - r : r;
            uint16_t pattern = sprite_pattern(o, tall, table, row);
            uint8_t lo = cyc_render_chr((uint16_t)(pattern + (row & 7)));
            uint8_t hi = cyc_render_chr((uint16_t)(pattern + (row & 7) + 8));
            if (!(lo | hi)) continue;
            for (int c = 0; c < 8; ++c) {
                int px = o[3] + c;
                if (px >= NES_W) break;
                if (at[px] || (px < 8 && !(mask & 0x04))) continue;
                int bit = (attr & 0x40) ? c : 7 - c;
                int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (!v) continue;
                at[px] = (attr & 0x20) ? 2 : 1;
                out[px] = col[(attr & 3) * 4 + v];
            }
        }
    }
}

/* ---- flash softening (FlashSoften) ----
 * Measured (notes.txt Phase 5): every Mega Man 2 flash is the backdrop colour
 * (palette entry 0) switched from black to white ($0F -> $30/$20): a Wily
 * boss exploding (1 frame in 8 for ~3 s), the Wily Castle map (8 on, 8 off),
 * picking a stage (4 on, 4 off), single frames in the last fights. None
 * carries gameplay information. Only backdrop pixels are touched, never the
 * characters or the scenery's tiles. 0 as the game, 1 soft (the white frames
 * at 35%), 2 steady glow (default: while a flash goes on the backdrop holds
 * a constant 25% brightening that fades out, no blinking), 3 no flash. */
enum { FLASH_GAME, FLASH_SOFT, FLASH_STEADY, FLASH_NONE, FLASH_MODES };
enum { FLASH_HOLD = 10, FLASH_SOFT_PCT = 35, FLASH_GLOW_PCT = 25, FLASH_FADE_FRAMES = 8, FLASH_RISE_FRAMES = 3 };
static int     s_flash_saved = FLASH_STEADY, s_flash = FLASH_STEADY;
static uint8_t s_fl_base = 0x0F;           /* the backdrop's own colour (last non-flash frame) */
static bool    s_fl_white;                 /* this frame's backdrop is a flash */
static int     s_fl_age = 99;              /* frames since the last flash frame */
static double  s_fl_glow;                  /* Steady glow: current strength, 0-1 */
static long    s_fl_frame = -1;
static int     s_fl_run;                   /* consecutive flash frames */
static bool    s_checking;                 /* sprite_check's compose: the NES's own colours */
/* A "flash" longer than this is the scene's own colour: Air Man's sky
 * (light blue, $21) after the black boss intro was taken for one endless
 * flash - the glow recoloured the sky, the self-check failed every frame
 * and smoothing was off for the whole stage (126 FPS, blurry clouds). The
 * longest real flash is 8 frames (the castle map). */
enum { FLASH_MAX_RUN = 12 };
/* The stage-select flash swaps the WHOLE palette for a grey/white one for 4
 * frames (20 30 10 20 ...); a new scene changes all colours too, but to real
 * colours. Whole-palette flash frames are replaced by the last normal
 * background (lined up with the camera). */
static bool     s_fl_whole;
static uint32_t s_fl_norm_bg[NES_W * NES_H];
static uint8_t  s_fl_norm_op[NES_W * NES_H];
static long     s_fl_norm_x, s_fl_norm_y, s_fl_norm_gen;
static bool     s_fl_norm_ok;
static long     s_cum_x, s_cum_y, s_cum_gen;                     /* the camera band's position */
static bool fl_grey(uint8_t v) { v &= 0x3F; return (v & 0x0F) == 0 || (v & 0x0F) >= 0x0D; }
static bool fl_dark(uint8_t v) { return v < 0x10 || (v & 0x0F) >= 0x0D; }
static bool fl_light(uint8_t v) { return v >= 0x20 && (v & 0x0F) < 0x0D; }
static uint32_t mix_argb(uint32_t a, uint32_t b, double t)
{
    uint32_t out = a & 0xFF000000u;
    for (int s = 0; s < 24; s += 8) {
        double ca = (a >> s) & 255, cb = (b >> s) & 255;
        out |= (uint32_t)lround(ca + (cb - ca) * t) << s;
    }
    return out;
}
/* Once a frame, then recolour s_bg's backdrop pixels (s_bgop 0). */
static void flash_frame_soften(void)
{
    if (s_checking) return;                       /* the self-check compares with the NES's own picture */
    uint8_t bd = cyc_render_palette(0) & 0x3F;
    if (s_fl_frame != s_frame) {
        s_fl_frame = s_frame;
        /* A flash changes the backdrop only; a new scene (a stage coming
         * in after a black screen) changes its other colours too. */
        static uint8_t others[32]; static bool have_others;
        uint8_t now_others[32];
        for (int i = 0; i < 32; ++i) now_others[i] = (i & 3) ? cyc_render_palette(i) & 0x3F : 0;
        bool scene = have_others && memcmp(now_others, others, sizeof(others)) != 0;
        memcpy(others, now_others, sizeof(others));
        have_others = true;
        int grey = 0;
        for (int i = 0; i < 16; ++i) grey += fl_grey(now_others[i]) || !(i & 3);
        bool whole = scene && grey >= 14;                 /* almost every background colour grey/white */
        s_fl_white = (!scene || whole) && bd != s_fl_base && fl_light(bd) && fl_dark(s_fl_base);
        s_fl_whole = s_fl_white && (whole || (s_fl_whole && !scene));
        s_fl_run = s_fl_white ? s_fl_run + 1 : 0;
        if (s_fl_run > FLASH_MAX_RUN) { s_fl_white = false; s_fl_run = 0; s_fl_age = 99; s_fl_glow = 0; }
        if (!s_fl_white) s_fl_base = bd;
        s_fl_age = s_fl_white ? 0 : s_fl_age < 99 ? s_fl_age + 1 : 99;
        double target = s_fl_age <= FLASH_HOLD ? FLASH_GLOW_PCT / 100.0 : 0;
        double fall = FLASH_GLOW_PCT / 100.0 / FLASH_FADE_FRAMES, rise = FLASH_GLOW_PCT / 100.0 / FLASH_RISE_FRAMES;
        if (target > s_fl_glow) s_fl_glow = s_fl_glow + rise > target ? target : s_fl_glow + rise;   /* in over 3 frames */
        else s_fl_glow = s_fl_glow - fall < target ? target : s_fl_glow - fall;                     /* out over 8 */
    }
    if (!s_fl_white) {                                /* remember the last normal background */
        memcpy(s_fl_norm_bg, s_bg, sizeof(s_fl_norm_bg));
        memcpy(s_fl_norm_op, s_bgop, sizeof(s_fl_norm_op));
        s_fl_norm_x = s_cum_x; s_fl_norm_y = s_cum_y; s_fl_norm_gen = s_cum_gen; s_fl_norm_ok = true;
    }
    uint32_t base = cyc_render_color_value(s_fl_base), white = cyc_render_color_value(0x30), col;
    if (s_flash == FLASH_GAME) return;
    if (s_fl_white && s_fl_whole && s_fl_norm_ok && s_fl_norm_gen == s_cum_gen &&
        s_fl_norm_x == s_cum_x && s_fl_norm_y == s_cum_y) {
        if (s_flash == FLASH_SOFT) {
            for (int i = 0; i < NES_W * NES_H; ++i) s_bg[i] = mix_argb(s_fl_norm_bg[i], s_bg[i], FLASH_SOFT_PCT / 100.0);
        } else {
            memcpy(s_bg, s_fl_norm_bg, sizeof(s_fl_norm_bg));
            memcpy(s_bgop, s_fl_norm_op, sizeof(s_fl_norm_op));
        }
        if (s_flash != FLASH_STEADY) return;
    }
    if (s_flash == FLASH_STEADY) {
        if (s_fl_glow <= 0 && !s_fl_white) return;
        col = mix_argb(base, white, s_fl_glow);
    } else {
        if (!s_fl_white) return;
        col = s_flash == FLASH_SOFT ? mix_argb(base, white, FLASH_SOFT_PCT / 100.0) : base;
    }
    for (int i = 0; i < NES_W * NES_H; ++i)
        if (!s_bgop[i]) s_bg[i] = col;
}

static void flow_measure(void)
{
    uint8_t pal[16];
    for (int i = 0; i < 16; ++i) pal[i] = (i & 3) ? cyc_render_palette(i) & 0x3F : 0;
    int changed = 0;
    if (s_flow_have) for (int i = 1; i < 16; ++i) changed += pal[i] != s_flow_last[i];
    if (changed > FLOW_MAX_STEP) {                         /* a new screen or a flash: start over */
        memset(s_flow_when, 0, sizeof(s_flow_when)); memset(s_flow_nseen, 0, sizeof(s_flow_nseen)); memset(s_flow_hold, 0, sizeof(s_flow_hold));
        s_flow_ref_ok = false;
    } else if (changed) {
        for (int i = 1; i < 16; ++i) {
            if (!(i & 3) || pal[i] == s_flow_last[i]) continue;
            memmove(s_flow_when[i] + 1, s_flow_when[i], (FLOW_MIN_CHANGES - 1) * sizeof(long));
            s_flow_when[i][0] = s_frame;
            bool known = false;
            for (int k = 0; k < s_flow_nseen[i]; ++k) known |= s_flow_seen[i][k] == pal[i];
            if (!known) {
                if (s_flow_nseen[i] < 8) s_flow_seen[i][s_flow_nseen[i]++] = pal[i];
                else { memmove(s_flow_seen[i], s_flow_seen[i] + 1, 7); s_flow_seen[i][7] = pal[i]; }
            }
            bool k0 = false;                               /* the value it left */
            for (int k = 0; k < s_flow_nseen[i]; ++k) k0 |= s_flow_seen[i][k] == s_flow_last[i];
            if (!k0 && s_flow_nseen[i] < 8) s_flow_seen[i][s_flow_nseen[i]++] = s_flow_last[i];
        }
    }
    /* Only in a stage (Mega Man's energy bar on screen): the stage select's
     * blinking frame and the title's colours stay as the game shows them. */
    bool stage = false;
    const uint8_t *oam = cyc_render_oam();
    for (int k = 0; k < 64 && !stage; ++k) stage = oam[k * 4] < 0xEF && energy_bar(oam + k * 4);
    if (stage) s_flow_stage = 30; else if (s_flow_stage > 0) --s_flow_stage;
    s_soft_nobar = stage ? 0 : s_soft_nobar < 999 ? s_soft_nobar + 1 : 999;   /* soften_menu */
    {   /* the continue screen: no bar and (almost) no sprites; the stage select
         * (47-51 sprites: the bosses' names) stays sharp. Changes take effect at
         * once while the screen is black (between the two), else fade. */
        /* Dec 3: it also came on for a moment at a stage's restart after a
         * death (the black fade, no bar, no sprites). The continue screen is
         * the second nametable at scroll 256,0 with 0-1 sprites (scroll log),
         * held SOFT_SETTLE frames; it switches on only by fading in, and off
         * at once while the screen is black. */
        static int settle;
        int nspr = 0;
        for (int k = 0; k < 64; ++k) nspr += oam[k * 4] < 0xEF;
        bool blank = !(cyc_render_line_mask(120) & 0x08);
        /* Game over (scroll log Dec 3): the grid stands still at 0,0 for 2.3 s
         * with no sprites, then slides 8 px every 3 frames to 256,0 (1.6 s).
         * The slide moved the harsh grid at full sharpness ("too fast, blur"),
         * so any X counts, at the top of the map (Y 0); held SOFT_SETTLE frames
         * - a stage's restart brings READY's sprites back sooner. */
        bool cont = !blank && s_soft_nobar >= SOFT_NOBAR && nspr <= SOFT_MAX_SPR &&
                    cyc_render_line_scroll_y(120) == 120;
        settle = cont ? (settle < 999 ? settle + 1 : 999) : 0;
        bool want = settle >= SOFT_SETTLE;
        if (blank) s_soft_amt = 0;
        else if (want) { if (s_soft_amt < SOFT_RAMP) ++s_soft_amt; }
        else if (s_soft_amt > 0) --s_soft_amt;
    }   /* the bar blinks off for a frame now and then */
    s_flow_any = false;
    for (int i = 0; i < 16; ++i) {
        long oldest = s_flow_when[i][FLOW_MIN_CHANGES - 1];
        bool now = (i & 3) && i >= 4 && oldest > 0 && s_frame - oldest <= FLOW_WINDOW && s_flow_nseen[i] >= 2;
        /* stays flowing until it has not changed for FLOW_HOLD frames */
        if (now) s_flow_hold[i] = FLOW_HOLD;
        else if (s_flow_hold[i] > 0 && s_flow_when[i][0] && s_frame - s_flow_when[i][0] > FLOW_HOLD) s_flow_hold[i] = 0;
        s_flowing[i] = s_flow_stage > 0 && (now || s_flow_hold[i] > 0);
    }
    for (int i = 0; i < 16; ++i) s_flow_any |= s_flowing[i];
    for (int i = 0; i < 16; ++i)                           /* a colour that stopped changing forgets its cycle */
        if (!s_flowing[i] && s_flow_when[i][0] && s_frame - s_flow_when[i][0] > FLOW_HOLD) s_flow_nseen[i] = 0;
    if (!s_flow_any) s_flow_ref_ok = false;
    else if (!s_flow_ref_ok) { memcpy(s_flow_ref, pal, sizeof(pal)); s_flow_ref_ok = true; }
    memcpy(s_flow_last, pal, sizeof(pal));
    s_flow_have = true;
    for (int i = 0; i < 16; ++i) {
        if (!s_flowing[i]) continue;
        unsigned r = 0, g = 0, b = 0;
        for (int k = 0; k < s_flow_nseen[i]; ++k) {
            uint32_t c = cyc_render_color_value(s_flow_seen[i][k]);
            r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255;
        }
        int n = s_flow_nseen[i];
        if (n < 1) { s_flowing[i] = false; continue; }
        uint32_t avg = 0xFF000000u | ((r / n) << 16) | ((g / n) << 8) | (b / n);
        uint8_t now = s_flow == FLOW_STILL ? s_flow_ref[i] : pal[i];   /* Still: the colours first seen, held */
        s_flow_col[i] = mix_argb(cyc_render_color_value(now), avg, FLOW_CALM_PCT / 100.0);
    }
}

/* Recolour the flowing entries' background pixels in s_bg. */
static void flow_recolour(void)
{
    for (int y = 0; y < NES_H; ++y) {
        uint8_t mask = cyc_render_line_mask(y);
        if (!(mask & 0x08)) continue;
        int sx = cyc_render_line_scroll_x(y), sy = cyc_render_line_scroll_y(y);
        uint16_t table = cyc_render_line_bg_table(y);
        int ny = sy >= 240 ? 1 : 0, ty = sy % 240, row = ty / 8, fy = ty & 7;
        uint32_t *out = s_bg + y * NES_W;
        const uint8_t *op = s_bgop + y * NES_W;
        int x = 0;
        while (x < NES_W) {
            int wx = (sx + x) & 511, nx = wx >> 8, col = (wx & 255) >> 3, fx = wx & 7;
            uint16_t base = (uint16_t)(0x2000 + (ny << 11) + (nx << 10));
            uint8_t tile = cyc_render_nametable((uint16_t)(base + row * 32 + col));
            uint8_t attr = cyc_render_nametable((uint16_t)(base + 0x3C0 + (row >> 2) * 8 + (col >> 2)));
            int palno = (attr >> (((row & 2) << 1) | (col & 2))) & 3;
            int span = 8 - fx;
            bool any = s_flowing[palno * 4 + 1] || s_flowing[palno * 4 + 2] || s_flowing[palno * 4 + 3];
            if (any) {
                uint16_t pt = (uint16_t)(table + tile * 16 + fy);
                uint8_t lo = cyc_render_chr(pt), hi = cyc_render_chr((uint16_t)(pt + 8));
                for (int c = 0; c < span && x + c < NES_W; ++c) {
                    int px = x + c;
                    if (!op[px] || (px < 8 && !(mask & 0x02))) continue;
                    int bit = 7 - (fx + c);
                    int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                    /* only a pixel that really shows this entry: rows the game
                     * rewrote after they were drawn (a vertical scroll's
                     * garbage band) would get the new tiles' shapes in water
                     * colours (Dec 3: "Nintendo garbage" falling in Bubble Man) */
                    if (v && s_flowing[palno * 4 + v] &&
                        !((out[px] ^ cyc_render_color(palno * 4 + v)) & 0xFFFFFFu))
                        out[px] = s_flow_col[palno * 4 + v];
                }
            }
            x += span;
        }
    }
}

/* ---- soften menu screens (SoftenMenus) ----
 * The continue screen and the stage select are a grid of blue tiles with
 * 1-pixel dark lines: a harsh high-contrast pattern that seems to flash.
 * Vay's "Soften busy floors" (Vay_SegaCD_lessons / Lunar plan): each
 * background pixel pulled toward the mean of its 4 neighbours, Light 45%
 * (default; Vay's 35% was still a little flashy here) / Strong 60%. Only on screens without Mega Man's energy bar
 * (8 frames without it) and with at most 8 sprites: the continue screen
 * (Dec 3: not the stage select - the user wants it sharp), never in a stage; fades in and out over 12 frames, never a sudden
 * soft/sharp switch; background pixels only (s_bg: sprites stay sharp); never
 * in the self-check. Applied in compose, so the layered and the CPU picture
 * both get it (Lunar's consistency rule). */
enum { SOFTEN_OFF, SOFTEN_LIGHT, SOFTEN_STRONG, SOFTEN_MODES };
static int s_soften_saved = SOFTEN_LIGHT, s_soften = SOFTEN_LIGHT;
static uint32_t s_soft_tmp[NES_W * NES_H];
static void soften_menu(void)
{
    if (s_soften == SOFTEN_OFF || s_soft_amt <= 0) return;
    unsigned w = (s_soften == SOFTEN_STRONG ? 154u : 115u) * (unsigned)s_soft_amt / SOFT_RAMP;   /* of 256: 60% / 45% (Light was 35%: Dec 3 "a bit more") */
    if (!w) return;
    memcpy(s_soft_tmp, s_bg, sizeof(s_soft_tmp));
    for (int y = 0; y < NES_H; ++y) {
        const uint32_t *up = s_soft_tmp + (y > 0 ? y - 1 : y) * NES_W, *row = s_soft_tmp + y * NES_W,
                       *dn = s_soft_tmp + (y < NES_H - 1 ? y + 1 : y) * NES_W;
        uint32_t *o = s_bg + y * NES_W;
        for (int x = 0; x < NES_W; ++x) {
            uint32_t n[4] = { up[x], dn[x], row[x > 0 ? x - 1 : x], row[x < NES_W - 1 ? x + 1 : x] }, c = row[x];
            unsigned m[3] = { 0, 0, 0 };
            for (int k = 0; k < 4; ++k) { m[0] += (n[k] >> 16) & 255; m[1] += (n[k] >> 8) & 255; m[2] += n[k] & 255; }
            unsigned r = (((c >> 16) & 255) * (256 - w) + (m[0] / 4) * w) >> 8;
            unsigned g = (((c >> 8) & 255) * (256 - w) + (m[1] / 4) * w) >> 8;
            unsigned b = ((c & 255) * (256 - w) + (m[2] / 4) * w) >> 8;
            o[x] = (c & 0xFF000000u) | (r << 16) | (g << 8) | b;
        }
    }
}

/* Background + every sprite into s_comp, sprites in the given order
 * (0 the game's, 1 lower in front). False if the background capture is
 * not ready yet (the first frame, or right after loading a state). */
static bool compose(int order)
{
    if (!cyc_render_background(s_bg)) return false;
    memcpy(s_bgop, cyc_frame_bg_opaque(), sizeof(s_bgop));
    if (!s_checking && s_flow != FLOW_GAME && s_flow_any) flow_recolour();
    flash_frame_soften();
    if (!s_checking) soften_menu();
    sprite_order(order);
    sprite_layer();
    for (int i = 0; i < NES_W * NES_H; ++i)
        s_comp[i] = (s_at[i] == 1 || (s_at[i] == 2 && !s_bgop[i])) ? s_spr[i] : s_bg[i];
    return true;
}

static bool grab_native(void)
{
    int w, h;
    const uint32_t *live = cyc_render_present(&w, &h);
    if (!live || w != NES_W || h != NES_H) return false;
    memcpy(s_native, live, sizeof(s_native));
    return true;
}

/* Scroll bands on the screen (see --scroll-log). Gameplay has 1-5 (HUD,
 * playfield, the train's layers); cinema scenes use a line-by-line wave or
 * letterbox effect with dozens, and change their sprites mid-frame, so the
 * redraw leaves them exactly as the NES drew them. */
enum { CINEMA_BANDS = 9 };
static int count_bands(void)
{
    int bands = 0;
    for (int y = 0; y < NES_H; ++y) {
        bool on = cyc_render_line_mask(y) & 0x08;
        if (y == 0 || (on ? !continues(y) : (cyc_render_line_mask(y - 1) & 0x08) != 0)) ++bands;
    }
    return bands;
}


/* ---- smooth motion: scroll bands and character glide ---- */
enum { MAX_PF_BANDS = 8, SMOOTH_MAX_STEP = 8, GL_REACH = 10, GL_AGREE = 70, SPLIT_HOLD = 30, GL_MIN_PIXELS = 20 };
/* A band, and its screen-shake state: the Act 1 boss shakes the playfield
 * (not the sprites) 4 px sideways every other frame for about a second
 * (0,4,0,4... below the HUD). A step that undoes the previous one (2-8 px)
 * starts a shake; while the band only flips between its steady X (sx) and
 * the shaken one, sx stays. ScreenShake 0 draws the band at sx. */
typedef struct { int start, x; bool on; int sx, other, lastd, quiet; bool shaking; int y; } Band;
static Band   s_band[MAX_PF_BANDS], s_band_prev[MAX_PF_BANDS];
static int    s_nband, s_nband_prev;           /* 0: nothing to glide (cinema, or the first frame) */
static int    s_band_dx[MAX_PF_BANDS];
/* Each band's eased motion. The game's camera steps 1,2,1,2 px (1.5 px a
 * frame), the train's sky 1,0,1,0: drawn as is, the speed changes 30 times
 * a second, which fine patterns (the fences) show as shimmer. The picture
 * instead moves at the band's average speed over the last 4 frames, pulled
 * gently (15% a frame) toward one step behind the game, never past the
 * game's own position, and at most 8 px behind (the edge crop). Measured on
 * the recorded play: the speed's frame-to-frame change drops from ~0.75 to
 * ~0.13 px, at most ~3 px behind. */
enum { EASE_N = 4, EASE_MAX = 8, LAG_N = 20, LAG_HOLD = 120 };
/* hist: the last EASE_MAX steps, newest last; lh: the last LAG_N (lag mode). */
typedef struct { double x, d0, v; double hist[EASE_MAX]; bool valid; double run; double lh[LAG_N]; } BandMotion;
/* Lag frames (Dec 3, Bubble Man with the shrimp): the NES game cannot finish
 * its work and skips a frame - nothing moves (the camera steps 1,1,2,1,0,2...
 * instead of the walk's 1,1,2,1,1,2). Gentle easing's 8-frame average does
 * not fit a 5-frame rhythm: the speed swung 1.00-1.25 px a frame, every
 * 5 frames ("the camera is not even under water"). A lag frame = the sprite
 * table exactly as last frame and the camera stopped while it was moving.
 * For LAG_HOLD frames after one, the scenery moves at its average speed over
 * the last 20 frames, pulled gently (LAG_GAIN) toward Gentle's usual distance
 * behind (simulated on the recorded steps: 1.06-1.17, change per frame 0.125
 * -> 0.028 px); a character moving exactly with the camera gets the same
 * steady speed (ease_band). Land walking (no lag) is unchanged. */
static bool   s_lag_mode;
static int    s_cam_band = -1;                 /* the playfield's band (bands_frame) */
static const double LAG_GAIN = 0.05;
/* CameraEasing (menu "Camera easing"): 0 Quick - the average of the last 4
 * steps, pulled toward one step behind (starts at full speed at once, like
 * the game); 1 Gentle (default) / 2 Softest - the picture follows the
 * moving average of the game's last 6 / 8 positions: a start ramps up over
 * 6 / 8 frames (0.33, 0.5, 0.83, 1.0, 1.33, 1.5 px a frame) and a stop ramps
 * down the same way, a run is exactly 1.50 px a frame (the 1,2,1,2 rhythm
 * averages out), never past the game and at most 4 / 5.5 px behind (under the
 * edge crop). Ninja Gaiden's camera goes from rest to full speed in one
 * frame; at 240 pictures a second the fine fences showed that as a flash.
 * Characters use the same easing, so Ryu running with the camera stays where
 * the game puts him on screen. */
static int s_ease = 1, s_ease_saved = 1;   /* Mega Man 2: 0 Quick, 1 Gentle (8 frames, default) */
/* Only the scenery (the scroll bands) eases gently; characters keep the
 * quick easing, so Ryu and the enemies are drawn where they are (with
 * the gentle easing on characters too, a fast enemy was drawn up to 13 px
 * - 2.5 frames - behind its real spot). Still objects sit on the eased
 * scenery either way. bands_frame() sets s_ease_on while it eases bands. */
static int s_ease_on;
/* Mega Man 2 walks 1.375 px a frame on an 8-frame rhythm (1,2,1,1,2,1,1,2;
 * notes.txt Phase 5): only a window that is a multiple of 8 averages it out
 * evenly. 8 trails 4.8 px; 16 would trail 10.3 px, past SMOOTH_MAX_STEP. So
 * Gentle = 8 and there is no Softest (NG1's 6 would wobble 1.33/1.50). */
enum { EASE_GENTLE_N = 8 };
static const double WALK_SPEED = 1.375;   /* Mega Man's walk (NG1: Ryu's 1.5) */
static int ease_window(void) { return s_ease_on ? EASE_GENTLE_N : EASE_N; }
static BandMotion s_bm[MAX_PF_BANDS], s_bm_prev[MAX_PF_BANDS];
/* Up and down, the same way (Contra's Waterfall: the camera climbs after
 * the player with the game's own slowing steps 3,3,2,2,2,1,1,0,1,0 px and
 * wraps at 240; drawn as is, the scenery moved at 60 Hz while everything
 * else glided). + = the camera moved down (the picture moves up). */
static BandMotion s_bmy[MAX_PF_BANDS], s_bmy_prev[MAX_PF_BANDS];
static int        s_band_dy[MAX_PF_BANDS];
static bool       s_band_jump[MAX_PF_BANDS];   /* not continuing last frame's position */
static const double EASE_GAIN = 0.15;
static bool s_in_bands;                    /* ease_band() is easing the scenery (bands_frame) */
static const double FAST_STEP = 3, FAST_ACCEL = 4.0 / 3.0;

static void ease_band(BandMotion *m, double d, bool jump)
{
    if (jump || !m->valid) {
        m->x = 0;
        /* new: where the last picture was (the game's previous position),
         * one step behind, at speed. (Was -d: with x += d below that put it
         * two steps behind, and a band that started scrolling from rest
         * with no history - the stage start, after a respawn or a cinema
         * scene - jerked back 2 px before moving: the 1-1 fence flashed.) */
        m->d0 = 0;
        double sp = s_ease_on ? fabs(d) : fabs(d) <= 2 ? WALK_SPEED : fabs(d);  /* at running speed (see below) */
        for (int i = 0; i < EASE_MAX; ++i) m->hist[i] = jump || d == 0 ? 0 : d > 0 ? sp : -sp;
        for (int i = 0; i < LAG_N; ++i) m->lh[i] = m->hist[0];
        /* Gentle/Softest: as if it had moved at this speed for the whole
         * window, so the picture already trails by the moving average's
         * lag (speed x (window-1)/2) and can slow down when the game stops. */
        if (s_ease_on && !jump) m->d0 = -d * (ease_window() - 1) / 2.0;
        m->valid = true;
        if (jump) { m->v = 0; return; }
    } else {
        m->d0 += m->v;                             /* where last frame's pictures ended */
        /* Starting from rest: Ninja Gaiden's camera (and Ryu) go from 0 to
         * full speed (1.5 px a frame, 1,2,1,2) at once. Averaged with the
         * zeros before it, the picture crept off (0.7, 1.0 px a frame), fell
         * behind, then overshot to 1.73 and wobbled 1.6/1.7 for ~10 frames
         * catching up: the fence looked jarring at every start. So a start
         * begins at the last run's speed (WALK_SPEED the first time). */
        /* At rest = no step for the whole history (8 frames). With only the
         * last step 0, Mega Man 2's slow movers (Mega Man on a ladder during
         * a screen scroll: 0,0,0,1 px; anything at 0.5 px a frame) took every
         * 1 px step as a start at running speed: the whole step in one
         * frame, a 15 Hz judder ("the ladder screen change stutters"). */
        bool rest = fabs(m->x - m->d0) < 0.01;   /* picture caught up */
        for (int i = 0; i < EASE_MAX; ++i) rest = rest && m->hist[i] == 0;
        if (!s_ease_on && rest && d != 0 && !(s_in_bands && fabs(d) >= FAST_STEP)) {   /* fast scenery: its own rule below */
            double sp = m->run > 0 ? m->run : (fabs(d) <= 2 ? WALK_SPEED : fabs(d));
            for (int i = 0; i < EASE_MAX; ++i) m->hist[i] = d > 0 ? sp : -sp;
        }
    }
    m->x += d;
    for (int i = 0; i < EASE_MAX - 1; ++i) m->hist[i] = m->hist[i + 1];
    m->hist[EASE_MAX - 1] = d;
    memmove(m->lh, m->lh + 1, (LAG_N - 1) * sizeof(double));
    m->lh[LAG_N - 1] = d;
    int win = ease_window();
    double avg = 0;
    for (int i = EASE_MAX - win; i < EASE_MAX; ++i) avg += m->hist[i];
    avg /= win;
    {   /* remember a steady run's speed (the last 4 steps one way) */
        bool same = true;
        for (int i = EASE_MAX - EASE_N; i < EASE_MAX; ++i)
            same = same && m->hist[i] != 0 && (m->hist[i] > 0) == (m->hist[EASE_MAX - 1] > 0);
        if (same && !jump) {
            double a4 = 0;
            for (int i = EASE_MAX - EASE_N; i < EASE_MAX; ++i) a4 += m->hist[i];
            m->run = fabs(a4 / EASE_N);
        }
    }
    double e = m->x - m->d0;                       /* how far the picture is behind the game */
    double v = s_ease_on ? avg : avg + EASE_GAIN * (e - avg);   /* Gentle/Softest: the moving average itself */
    if (s_lag_mode && (m->hist[EASE_MAX - 1] != 0 || m->hist[EASE_MAX - 2] != 0)) {
        /* lag frames (see s_lag_mode): the scenery, and a character moving
         * exactly as the camera did over the last 8 frames (Mega Man walking),
         * move at the 20-frame average speed; only the speed changes, never the
         * position, so switching in and out shows no jump. Other characters
         * keep the quick easing (enemies turn often). */
        bool use = s_in_bands && s_ease_on;
        if (!s_in_bands && s_cam_band >= 0 && s_bm[s_cam_band].valid) {
            const BandMotion *cm = &s_bm[s_cam_band];
            double sum = 0;
            use = true;
            for (int i = 0; i < EASE_MAX && use; ++i) { use = m->hist[i] == cm->hist[i]; sum += fabs(cm->hist[i]); }
            use = use && sum > 0;
        }
        if (use) {
            double a = 0;
            for (int i = 0; i < LAG_N; ++i) a += m->lh[i];
            a /= LAG_N;
            double trail = s_in_bands ? a * (EASE_GENTLE_N - 1) / 2.0 : a;   /* each easing's usual distance behind */
            v = a + LAG_GAIN * (e - trail);
        }
    }
    if (s_in_bands && (fabs(d) >= FAST_STEP || fabs(m->v) >= FAST_STEP - 0.5)) {
        /* Fast scenery (Mega Man 2's screen scrolls: 4 px a frame, from rest
         * to full speed and back in one frame). The 8 px limit leaves no room
         * for the moving average (Gentle would trail 14 px): it crept, then
         * the limit forced full speed at once - a kick at every scroll's
         * start and stop. Instead: speed changes at most FAST_ACCEL px a
         * frame, every frame: 1.33, 2.67, 4 (0.33, 0.67, 1 px a picture at
         * 240), ending each frame 4 px behind; stopping, 2.67, 1.33, 0. */
        /* Stop-and-go fast scenery (the password screen slides 8 px every 3
         * frames: 8,0,0): aim at the average of the last 6 steps (6 averages
         * 2- and 3-frame rhythms: 2.67 px, 0.67 a picture), not this step -
         * it accelerated and braked every frame (0.33, 0.25, a 4.9 px jump:
         * "the blue squares flash like NG1's fence"). Brake only when the
         * motion has really stopped. */
        double a6 = 0;
        for (int i = EASE_MAX - 6; i < EASE_MAX; ++i) a6 += m->hist[i];
        a6 /= 6;
        bool cont6 = d != 0 && m->hist[EASE_MAX - 2] != 0 && (m->hist[EASE_MAX - 2] > 0) == (d > 0);
        /* the rhythm: frames between the last two steps (P), frames since the last (s) */
        int last = -1, prev = -1;
        for (int i = EASE_MAX - 1; i >= 0 && prev < 0; --i)
            if (m->hist[i] != 0) { if (last < 0) last = i; else prev = i; }
        int s = last >= 0 ? EASE_MAX - 1 - last : 99;
        int P = last >= 0 && prev >= 0 ? last - prev : 3;
        if (cont6) {
            double dv = d - m->v;
            v = m->v + (dv > FAST_ACCEL ? FAST_ACCEL : dv < -FAST_ACCEL ? -FAST_ACCEL : dv);
        } else if (s < 6 && P > 1 && P <= 6) {
            /* stop-and-go: cover what is left evenly until the next step is due
             * (8,0,0: 2.67 px every frame, 0.67 a picture) */
            int left = P - s;
            v = e / (left < 1 ? 1 : left);
        } else if (d != 0) {
            double dv = d - m->v;                 /* a single step after rest */
            v = m->v + (dv > FAST_ACCEL ? FAST_ACCEL : dv < -FAST_ACCEL ? -FAST_ACCEL : dv);
        } else {
            /* The game stopped: brake, at the speed from which slowing by
             * FAST_ACCEL a frame covers exactly what is left (4 px behind:
             * 2.67, 1.33, 0). Aiming at "what is left" re-accelerated to
             * 4 px and stopped dead. */
            double left = fabs(e), A = FAST_ACCEL;
            double vb = (-A + sqrt(A * A + 8 * A * left)) / 2;
            double vm = fabs(m->v) + A;
            v = (e >= 0 ? 1 : -1) * (vb < vm ? vb : vm);
        }
    }
    if (e >= 0) v = v < 0 ? 0 : v > e ? e : v;    /* never past the game's position */
    else        v = v > 0 ? 0 : v < e ? e : v;
    /* Never more than 8 px behind, in EVERY picture: the next frame adds its
     * step before its first picture, so this frame may end at most
     * 8 - |step| behind. (It was 8 at the end of the frame: Mega Man 2's
     * 4 px screen scrolls then started each frame 12 behind, every picture
     * was clamped to 8, nothing moved between frames and the scenery jumped
     * 4 px 60 times a second - the "motion blur" on ladders and room scrolls,
     * worse with Gentle, which wants to trail 14 px.) */
    /* The next step is this one again only for continuous motion (the last
     * two steps one way: scrolls, falls, walking); for intermittent motion
     * it is the recent average. Wood Man's leaf shield moves 8 px once every
     * 4 frames (0,0,0,8): with "8 - |step|" there was no room left, the
     * whole 8 px went in one frame and the leaf still hopped at 15 Hz on a
     * bent path ("the leaves are off a bit"). */
    bool cont = d != 0 && m->hist[EASE_MAX - 2] != 0 && (m->hist[EASE_MAX - 2] > 0) == (d > 0);
    double r4 = 0, r6 = 0;                         /* recent average steps over 4 and 6 frames */
    for (int i = EASE_MAX - 6; i < EASE_MAX; ++i) { r6 += m->hist[i]; if (i >= EASE_MAX - 4) r4 += m->hist[i]; }
    r4 = fabs(r4 / 4); r6 = fabs(r6 / 6);
    /* intermittent: the smaller of the two (the leaf 0,0,0,8: 2; the
     * password slide 8,0,0: 2 or 2.67 - room to spread each step) */
    double cap = SMOOTH_MAX_STEP - (cont ? fabs(d) : (r4 < r6 ? r4 : r6));
    if (cap < 0) cap = 0;
    if (e - v > cap) v = e - cap;
    if (e - v < -cap) v = e + cap;
    m->v = v;
}

/* How far band b's picture is shifted (native px, + = drawn further right)
 * at this picture's phase. */
static double band_offset(int b, double phase)
{
    if (b < 0) return 0;
    const BandMotion *m = &s_bm[b];
    if (!m->valid) return 0;
    double off = m->x - (m->d0 + m->v * phase);
    return off > SMOOTH_MAX_STEP ? SMOOTH_MAX_STEP : off < -SMOOTH_MAX_STEP ? -SMOOTH_MAX_STEP : off;
}
/* The same up/down (+ = drawn further down). */
static double band_offset_y(int b, double phase)
{
    if (b < 0) return 0;
    const BandMotion *m = &s_bmy[b];
    if (!m->valid) return 0;
    double off = m->x - (m->d0 + m->v * phase);
    return off > SMOOTH_MAX_STEP ? SMOOTH_MAX_STEP : off < -SMOOTH_MAX_STEP ? -SMOOTH_MAX_STEP : off;
}
static int step_x(int d);
/* ScreenShake 0: how far band b is shaken off its steady position. */
static int shake_off(int b)
{
    if (s_shake || b < 0 || !s_band[b].on) return 0;
    return step_x(s_band[b].x - s_band[b].sx);
}
static bool shake_active(void)
{
    for (int b = 0; b < s_nband; ++b) if (shake_off(b)) return true;
    return false;
}
static int8_t s_line_band[NES_H];               /* band of each line, -1 none */
static int    s_cam_dx;                         /* the playfield's (largest band's) step */
static int    s_cam_dy;                         /* the same, up/down */
static double s_phase;                          /* how far into the frame this picture is, 0-1 */

static int wrap_step(int d, int span) { d %= span; if (d < 0) d += span; return d >= span / 2 ? d - span : d; }
static int step_x(int d)   /* across 512, or 256 for a band that wraps there: the shorter */
{
    int a = wrap_step(d, 512), b = wrap_step(d, 256);
    return abs(b) < abs(a) ? b : a;
}

/* Screen shake, per screen line (a band can exist only while shaken: the
 * boss's playfield lines up with the HUD at rest, so its split appears only
 * on the shaken frames). Each line's X is followed every frame; a step that
 * undoes the previous one (2-8 px) starts a shake, and the line's steady X
 * stays where the line returned to while it only flips between the two. */
static int     s_line_px[NES_H], s_line_d[NES_H], s_line_sx[NES_H], s_line_sx_prev[NES_H];
static int     s_line_other[NES_H], s_line_quiet[NES_H];
static bool    s_line_shaking[NES_H], s_line_entering[NES_H], s_line_have;

static void shake_lines(void)
{
    for (int y = 0; y < NES_H; ++y) {
        int x = cyc_render_line_scroll_x(y);
        s_line_sx_prev[y] = s_line_sx[y];
        s_line_entering[y] = false;
        if (!s_line_have) { s_line_px[y] = s_line_sx[y] = s_line_sx_prev[y] = x; s_line_d[y] = 0; s_line_shaking[y] = false; continue; }
        int rd = step_x(x - s_line_px[y]);
        if (s_line_shaking[y]) {
            if (x == s_line_other[y]) s_line_quiet[y] = 0;
            else if (x == s_line_sx[y]) { if (++s_line_quiet[y] > 60) s_line_shaking[y] = false; }
            else { s_line_shaking[y] = false; s_line_sx[y] = x; }
        } else if (s_line_d[y] && rd == -s_line_d[y] && abs(rd) >= 2 && abs(rd) <= SMOOTH_MAX_STEP) {
            s_line_shaking[y] = s_line_entering[y] = true;
            s_line_other[y] = s_line_px[y];
            s_line_sx[y] = x;                      /* where it came back to */
            s_line_quiet[y] = 0;
        } else {
            s_line_sx[y] = x;
        }
        s_line_d[y] = rd;
        s_line_px[y] = x;
    }
    s_line_have = true;
}

/* Ninja Gaiden's HUD split line (56). Mega Man 2 has none (Phase 1: one scroll
 * write per frame, no sprite-0 hit), so no line is kept for good: -1 never matches. */
enum { HUD_SPLIT_LINE = -1 };
static void bands_frame_eased(void);
static bool s_hud_split_seen;

static void bands_frame(void)
{
    s_ease_on = s_ease;
    s_in_bands = true;
    bands_frame_eased();
    s_in_bands = false;
    s_ease_on = 0;
}

static void bands_frame_eased(void)
{
    shake_lines();
    memcpy(s_band_prev, s_band, sizeof(s_band));
    memcpy(s_bm_prev, s_bm, sizeof(s_bm));
    memset(s_bm, 0, sizeof(s_bm));
    memcpy(s_bmy_prev, s_bmy, sizeof(s_bmy));
    memset(s_bmy, 0, sizeof(s_bmy));
    s_cam_dy = 0;
    s_cam_band = -1;
    s_nband_prev = s_nband;
    s_nband = 0;
    s_cam_dx = 0;
    memset(s_line_band, -1, sizeof(s_line_band));
    /* A split the game really makes (the HUD at line 48, the train's
     * layers) can look continuous for a frame when both sides happen to
     * have the same scroll (the camera passing X 0 lines the playfield up
     * with the HUD: every 512 px of running, 237 times in the recorded
     * play). Merged, the playfield's smoothing restarted: a jump. So a
     * split seen in the last SPLIT_HOLD frames is kept. */
    static uint8_t split_age[NES_H];
    static bool split_init;
    if (!split_init) { memset(split_age, 255, sizeof(split_age)); split_init = true; }
    int starts[NES_H], n = 0;
    for (int y = 0; y < NES_H; ++y) {
        bool on = cyc_render_line_mask(y) & 0x08;
        bool real = y == 0 || (on ? !continues(y) : (cyc_render_line_mask(y - 1) & 0x08) != 0);
        /* A split on a line under the edge crop is never seen. Mega Man 2's
         * up-scrolls: on some frames line 0 alone keeps the old nametable
         * (X 0, Y 223 above X 256, Y 224); the camera's band then started at
         * line 1, counted as a NEW band and its smoothing restarted - a 5 px
         * snap, a frame standing still and a new ramp, mid-scroll (and again
         * when the 30-frame hold let the split go): the up-only stutter. */
        if (y > 0 && (y < s_crop.top || y > NES_H - 1 - s_crop.bottom)) real = false;
        if (real) split_age[y] = 0;
        else if (split_age[y] < 255) ++split_age[y];
        /* Ninja Gaiden's HUD always ends at line 56 (sprite 0 hit). At rest
         * at the stage's left edge the playfield lines up with it for
         * seconds (stage starts, respawns, backing up to X 0: 56 times in
         * the recorded play over 30 frames); kept for good once seen, so the
         * camera's smoothing is already running when it starts to move. */
        if (real && y == HUD_SPLIT_LINE) s_hud_split_seen = true;
        if (real || (on && (split_age[y] <= SPLIT_HOLD || (y == HUD_SPLIT_LINE && s_hud_split_seen))))
            starts[n++] = y;
    }
    if (n > MAX_PF_BANDS || n >= CINEMA_BANDS) return;
    int biggest = -1, most = 0;
    for (int b = 0; b < n; ++b) {
        int y0 = starts[b], y1 = b + 1 < n ? starts[b + 1] : NES_H;
        bool on = cyc_render_line_mask(y0) & 0x08;
        int x = on ? cyc_render_line_scroll_x(y0) : 0;
        int yv = on ? cyc_render_line_scroll_y(y0) : 0;
        s_band[b] = (Band){ y0, x, on, s_line_sx[y0], 0, 0, 0, s_line_entering[y0], yv };
        s_band_dx[b] = 0;
        s_band_dy[b] = 0;
        s_band_jump[b] = true;               /* until matched with last frame's band */
        for (int j = 0; j < s_nband_prev && on; ++j)
            if (s_band_prev[j].on && s_band_prev[j].start == y0) {
                /* the smoothing follows the steady position; sprites do not shake */
                int d = step_x(s_line_sx[y0] - s_line_sx_prev[y0]);
                bool jump = s_line_entering[y0] || abs(d) > SMOOTH_MAX_STEP;
                s_band_dx[b] = jump ? 0 : d;
                s_bm[b] = s_bm_prev[j];
                ease_band(&s_bm[b], s_band_dx[b], jump);
                /* up/down: the band's top line's scroll Y, across 240 */
                int dyv = wrap_step(yv - s_band_prev[j].y, 240);
                bool jumpy = jump || abs(dyv) > SMOOTH_MAX_STEP;
                s_band_dy[b] = jumpy ? 0 : dyv;
                s_band_jump[b] = jumpy;
                s_bmy[b] = s_bmy_prev[j];
                ease_band(&s_bmy[b], s_band_dy[b], jumpy);
            }
        /* A band seen for the first time starts at rest: its first steps
         * then ease in like any start (it used to begin at full speed). */
        if (on && !s_bm[b].valid) { ease_band(&s_bm[b], 0, false); ease_band(&s_bmy[b], 0, false); }
        for (int y = y0; y < y1; ++y) s_line_band[y] = (int8_t)b;
        if (on && y1 - y0 > most) { most = y1 - y0; biggest = b; }
    }
    s_nband = n;
    if (biggest >= 0) { s_cam_dx = s_band_dx[biggest]; s_cam_dy = s_band_dy[biggest]; }
    s_cam_band = biggest;
}

/* Last frame's sprites (and ghosts: sprites missing for 1-2 frames, kept at
 * their predicted position, so a blinking Ryu or a flickering star is found
 * again with its motion). */
enum { GL_MAX = 128, GL_GHOST_FRAMES = 2 };
/* small: a particle (< GL_MIN_PIXELS pixels: a bullet, a spark).
 * blinker: a small sprite that has been found again after a frame missing
 * (Contra draws every player shot only every other frame: in the recorded
 * Stage 1 the rifle bullet was in OAM on alternate frames 10,356 times and
 * on two frames in a row never). */
typedef struct { int y, x; uint8_t tile, attr, age, small, blinker; } GlSprite;
static GlSprite s_gl_prev[GL_MAX];
/* Each character's eased world motion (like the bands), across and up/down:
 * the soldiers walk in uneven 1,0,1,1,0 px steps, Ryu runs 1,2,1,2, falling
 * items and jumps step unevenly too; drawn as is they hop. The state
 * follows the character from frame to frame through the sprite matches;
 * every piece of a character shares it. */
static BandMotion s_gl_prev_m[GL_MAX], s_gl_prev_my[GL_MAX];   /* parallel to s_gl_prev */
static BandMotion s_gm[64], s_gmy[64];                           /* per slot, this frame */
/* Steady shots (SteadyShots, default 1): a blinker missing this frame is
 * drawn where it would be (its last position plus its own motion), gliding
 * like the others, instead of vanishing for 1/60 s. At 240 pictures a
 * second the game's blink showed each shot for 4 pictures, hid it for 4 and
 * brought it back 6 px further on: one shot seen as a smeared pair. */
enum { SHOT_MAX = 32 };
typedef struct { int y, x; uint8_t tile, attr; BandMotion m, my; } SteadyShot;
static SteadyShot s_shot[SHOT_MAX];
static int        s_nshot;
static int  s_shots_saved = 0, s_shots = 0;   /* off as in NG1 until Mega Man 2 is measured */
static int      s_gl_prev_n, s_gliding;
static int8_t   s_gdx[64], s_gdy[64];    /* per slot: its character's movement in the world this frame */
static bool     s_gl_ok[64];
/* Camera lag. Ninja Gaiden places some objects (the item lanterns, tiles
 * $ED-$FB, and others) with the PREVIOUS frame's camera: the camera steps
 * 1,2,1,2 and a lantern standing still moves -2,-1,-2,-1 on screen, so on
 * the NES it wobbles 1 px against the scenery (measured: 1,182 sprite runs
 * smoother with last frame's camera, 944 with this frame's). Per character:
 * score which camera makes its world motion steadier; a lagging one moves
 * by its step with last frame's camera and is drawn this frame's step
 * further (where the game would put it with the current camera). */
typedef struct { int8_t score, last_cur, last_prev; bool have, lag; } GlLag;
enum { LAG_ON = 3, LAG_OFF = -3, LAG_MAX = 6 };
static GlLag    s_gl_prev_lag[GL_MAX], s_glag[64];
static int8_t   s_lagshift[64];          /* per slot: px to add on screen (lagging: the sprite camera's lead) */
static int      s_gl_dx1, s_gl_dx2;      /* the camera's steps 1 and 2 frames ago */
static int      s_spr_step, s_spr_lead;  /* the sprite camera's step, and how far it is from the scenery's */
/* The sprite camera: the same half-pixel camera rounded the other way. Over
 * a run it steps as the scenery did the frame before (1,2,1,2 against
 * 2,1,2,1); starting from rest it makes the other step (scenery 1 -> 2,
 * 2 -> 1); stopping, it stops with the scenery after a run, a frame later
 * after a single step. Checked on every frame a lantern stood still in the
 * recorded play: right 3,135 times, wrong 30 (the previous-frame camera
 * alone: wrong 134). */
static int sgn(int v) { return (v > 0) - (v < 0); }
static int sprite_cam_step(int d2, int d1, int d0)
{
    if (d0 && d1) return d1;
    if (d0) return d2 == 0 && (abs(d0) == 1 || abs(d0) == 2) ? 3 * sgn(d0) - d0 : 0;
    if (d1) return d2 == 0 ? d1 : 0;
    return 0;
}
/* Mega Man 2 has ONE camera (notes.txt Phase 5: still sprites always step by
 * this frame's scenery step), so NG1's sprite camera is off. */
static int s_lag_enable = 0;             /* tools/glide_harness.c compares with 1 */
/* What each tile (and palette) was last decided to be: a lantern that
 * scrolls into view starts with its tile's answer instead of wobbling for
 * the 3 frames it takes to tell (the item tiles always lag). */
static int8_t s_tile_lag[256][4];
static void lag_prior(GlLag *g, const uint8_t *o)
{
    if (g->have) return;
    g->score = s_tile_lag[o[1]][o[2] & 3];
    g->lag = g->score >= LAG_ON;
}
static void lag_remember(const GlLag *g, const uint8_t *o) { s_tile_lag[o[1]][o[2] & 3] = g->score; }
static void lag_update(GlLag *g, int mcur, int mprev, bool moving)
{
    if (!s_lag_enable) moving = false;
    if (g->have && moving) {
        int rc = abs(mcur - g->last_cur), rp = abs(mprev - g->last_prev);
        if (rp < rc && g->score < LAG_MAX) ++g->score;
        else if (rc < rp && g->score > -LAG_MAX) --g->score;
        if (g->score >= LAG_ON) g->lag = true;
        else if (g->score <= LAG_OFF) g->lag = false;
    }
    g->last_cur = (int8_t)mcur;
    g->last_prev = (int8_t)mprev;
    g->have = true;
}

/* Ninja Gaiden's item lanterns are tiles $ED-$FB (palette 0, like Ryu, who
 * is on the sprite camera too): they only ever group with each other, so a
 * lantern Ryu walks past never takes his motion. */
/* Mega Man 2: no such tiles known yet (CHR RAM: tile numbers depend on what the
 * stage loaded). Revisit in Phase 5 (pickups? energy bars?). */
/* Mega Man 2's energy bars (health X 24, weapon X 16, boss X 40): sprites
 * $87 (full) .. $8B (empty) in a column of 7 at OAM Y 24..72. They stay put
 * on screen while the camera moves (measured: 1.4 million sprite-frames;
 * these tiles appear elsewhere only in the credits and at X 71). There is no
 * HUD band to tell them by, so they are known by tile and place: never
 * glided, never grouped with a character. */
static bool energy_bar(const uint8_t *o)
{
    return o[1] >= 0x87 && o[1] <= 0x8B && (o[3] == 16 || o[3] == 24 || o[3] == 40) &&
           o[0] >= 24 && o[0] <= 72 && (o[0] & 7) == 0;
}
static int gl_find(int *parent, int i) { while (parent[i] != i) i = parent[i] = parent[parent[i]]; return i; }
/* Mega Man's face is its own small sprite (tile $00, palette 1, skin) laid
 * over his head; his body is palette 0, tiles $00-$4F (measured: $00-$2F in
 * palette 0 are always beside the face; $30-$4F also hold his ladder pose,
 * and weapons that fly away from him). With the same-palette rule below the
 * face was a character of its own: when his body changed pose the two were
 * eased apart and the face slid up to 2 px on his head and back ("his eyes
 * go up and down", notes.txt Phase 6). The face joins the touching body. */
static bool mm_face(const uint8_t *o) { return o[1] == 0x00 && (o[2] & 3) == 1; }
/* His pieces: tiles below $80 in palette 0 (body) or 1 (skin). Measured over
 * the whole recording: the tiles found beside the face 90%+ of the time run
 * $01-$2B, $3A-$4B, $53/$54/$59 and $70-$73; from $80 up it is his items
 * (Item-1 $95-$97, palette 0, only 30-40% beside him: he stands on it). */
static bool mm_body(const uint8_t *o) { return o[1] < 0x80 && (o[2] & 3) <= 1; }
/* Two pieces of one character: touching, in the same palette. Ryu
 * (purple), his shadow clones (orange) and a lantern (red) can overlap but
 * are never one character. Measured: a sprite keeps its palette from frame
 * to frame (all tile matches in 6 stages, but 76 of 12,000 in the red
 * sunset stage). */
static bool touching(const uint8_t *a, const uint8_t *b, int h)
{
    bool same = ((a[2] ^ b[2]) & 3) == 0 || (mm_face(a) && mm_body(b)) || (mm_face(b) && mm_body(a));
    /* Mega Man's pieces never group with anything else: his items share his
     * palette (Item-1, $95-$97, palette 0). Standing on one, he and the
     * platform became one character with one motion - the platform's rise
     * and his landing pulled against each other: a bounce on every landing. */
    bool ma = mm_body(a) || mm_face(a), mb = mm_body(b) || mm_face(b);
    if (ma != mb) return false;
    return same && abs((int)a[3] - (int)b[3]) <= 8 && abs((int)a[0] - (int)b[0]) <= h;
}

/* How far apart the found pieces' steps of character r are (the larger of
 * the X and Y ranges, px). */
enum { GL_CHAIN_SPREAD = 4 };
static int gl_find(int *parent, int i);
static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
/* Found pieces whose step is far from the character's median step (more
 * than GL_CHAIN_SPREAD in X or Y) were matched to the wrong sprite: they
 * count as just appeared. Mega Man 2's dog breathes a new fireball every 3
 * frames at its mouth, with the same tiles as the ball that just left; the
 * new one was matched to that one, 7 px away (a step of +7,-7). That single
 * wrong step put the chain's spread at 11 px, so one shared step was used
 * for all the balls and each was pulled off its arc and snapped back every
 * frame (notes.txt Phase 6). Needs 3 found pieces; at most a third dropped. */
static void drop_outliers(int *parent, int r, int nv, bool *has, const int *mx, const int *my)
{
    int xs[64], ys[64], n = 0;
    for (int i = 0; i < nv; ++i)
        if (gl_find(parent, i) == r && has[i]) { xs[n] = mx[i]; ys[n] = my[i]; ++n; }
    if (n < 3) return;
    qsort(xs, n, sizeof(int), cmp_int);
    qsort(ys, n, sizeof(int), cmp_int);
    int medx = xs[n / 2], medy = ys[n / 2], bad = 0;
    for (int i = 0; i < nv; ++i)
        if (gl_find(parent, i) == r && has[i] && (abs(mx[i] - medx) > GL_CHAIN_SPREAD || abs(my[i] - medy) > GL_CHAIN_SPREAD)) ++bad;
    if (!bad || bad * 3 > n) return;
    for (int i = 0; i < nv; ++i)
        if (gl_find(parent, i) == r && has[i] && (abs(mx[i] - medx) > GL_CHAIN_SPREAD || abs(my[i] - medy) > GL_CHAIN_SPREAD)) has[i] = false;
}
static int chain_spread(int *parent, int r, int nv, const bool *has, const int *mx, const int *my)
{
    int x0 = 1 << 20, x1 = -(1 << 20), y0 = 1 << 20, y1 = -(1 << 20);
    for (int i = 0; i < nv; ++i) {
        if (gl_find(parent, i) != r || !has[i]) continue;
        if (mx[i] < x0) x0 = mx[i];
        if (mx[i] > x1) x1 = mx[i];
        if (my[i] < y0) y0 = my[i];
        if (my[i] > y1) y1 = my[i];
    }
    return x1 < x0 ? 0 : (x1 - x0 > y1 - y0 ? x1 - x0 : y1 - y0);
}

static double motion_speed(const BandMotion *m)
{
    double a = 0;
    for (int i = EASE_MAX - EASE_N; i < EASE_MAX; ++i) a += m->hist[i];
    return a / EASE_N;
}

/* Blades of Steel's player glide, matched in world coordinates (screen
 * position plus the playfield's step). */
static void glide_frame(bool on, int dx, int dy)
{
    const uint8_t *oam = cyc_render_oam();
    memset(s_gdx, 0, sizeof(s_gdx));
    memset(s_gdy, 0, sizeof(s_gdy));
    memset(s_gl_ok, 0, sizeof(s_gl_ok));
    memset(s_gm, 0, sizeof(s_gm));
    memset(s_gmy, 0, sizeof(s_gmy));
    memset(s_glag, 0, sizeof(s_glag));
    memset(s_lagshift, 0, sizeof(s_lagshift));
    s_gliding = 0;
    bool used[GL_MAX] = { false };
    bool cam_moving = dx != 0 || s_gl_dx1 != 0;
    s_spr_step = on ? sprite_cam_step(s_gl_dx2, s_gl_dx1, dx) : 0;
    s_spr_lead = on ? clampi(s_spr_lead + s_spr_step - dx, -3, 3) : 0;
    bool s_solid[64];                /* per visible sprite: not a particle */
    int  s_from[64];                 /* per visible sprite: its match in s_gl_prev, or -1 */
    for (int i = 0; i < 64; ++i) { s_solid[i] = true; s_from[i] = -1; }
    int vis[64], nv = 0;
    for (int slot = 0; slot < 64; ++slot) if (oam[slot * 4] < 0xEF) vis[nv++] = slot;
    if (on) {
        int mx[64], my[64], from[64];
        bool has[64];
        for (int i = 0; i < nv; ++i) {
            const uint8_t *o = oam + vis[i] * 4;
            int bd = 1 << 30;
            has[i] = false;
            from[i] = -1;
            for (int j = 0; j < s_gl_prev_n; ++j) {
                const GlSprite *p = &s_gl_prev[j];
                if (p->tile != o[1] || ((p->attr ^ o[2]) & 0xC3)) continue;   /* same tile, flips, palette */
                int ex = o[3] - p->x + dx, ey = o[0] - p->y + dy;   /* in the world */
                if (abs(ex) > GL_REACH || abs(ey) > GL_REACH) continue;
                int d = abs(ex) + abs(ey) + p->age * 4;      /* prefer last frame's over a ghost */
                if (d < bd) {
                    bd = d; has[i] = true; from[i] = j;
                    /* a ghost with no motion yet stayed where it was seen:
                     * the step is spread over the frames it was missing */
                    int span = p->age && !s_gl_prev_m[j].valid ? p->age + 1 : 1;
                    mx[i] = ex / span;
                    my[i] = ey / span;
                }
            }
        }
        int parent[64];
        int h = cyc_render_line_sprite16(120) ? 16 : 8;
        /* Particles (snow, sparks: a sprite with only a few pixels) never
         * join a character: a snowflake drifting past a lantern made the
         * lantern take the snow's motion. They glide on their own. */
        bool solid[64];
        for (int i = 0; i < nv; ++i) {
            const uint8_t *o = oam + vis[i] * 4;
            int ln = clampi(o[0] + 1, 0, NES_H - 1), px = 0;
            bool tall = cyc_render_line_sprite16(ln);
            uint16_t table = cyc_render_line_sprite_table(ln);
            for (int r = 0; r < (tall ? 16 : 8); ++r) {
                uint16_t pat = sprite_pattern(o, tall, table, r);
                for (unsigned bits = cyc_render_chr((uint16_t)(pat + (r & 7))) | cyc_render_chr((uint16_t)(pat + (r & 7) + 8)); bits; bits &= bits - 1) ++px;   /* portable popcount (MSVC) */
            }
            solid[i] = px >= GL_MIN_PIXELS || mm_face(o);   /* the face is never a particle */
            s_solid[i] = solid[i];
            s_from[i] = from[i];
        }
        /* Lagging and current-camera pieces are never one character: Ryu
         * and the lanterns share palette 0, and when he passed one they were
         * grouped, the lantern took his motion and lost its camera lag
         * (it jumped 1-2 px as he walked by). */
        bool lagp[64];
        for (int i = 0; i < nv; ++i) {
            const uint8_t *o = oam + vis[i] * 4;
            const GlLag *pl = has[i] ? &s_gl_prev_lag[from[i]] : NULL;
            lagp[i] = pl && pl->have ? pl->lag : s_tile_lag[o[1]][o[2] & 3] >= LAG_ON;
        }
        for (int i = 0; i < nv; ++i) parent[i] = i;
        for (int i = 0; i < nv; ++i)
            for (int j = i + 1; j < nv; ++j)
                if (solid[i] && solid[j] && lagp[i] == lagp[j] && !energy_bar(oam + vis[i] * 4) && !energy_bar(oam + vis[j] * 4) &&
                    touching(oam + vis[i] * 4, oam + vis[j] * 4, h))
                    parent[gl_find(parent, i)] = gl_find(parent, j);
        for (int r = 0; r < nv; ++r) {
            if (gl_find(parent, r) != r) continue;
            drop_outliers(parent, r, nv, has, mx, my);
            int m = 0, top = -1, topn = 0, pieces = 0;
            for (int i = 0; i < nv; ++i) pieces += gl_find(parent, i) == r;
            for (int i = 0; i < nv; ++i) {
                if (gl_find(parent, i) != r || !has[i]) continue;
                ++m;
                int k = 0;
                for (int j = 0; j < nv; ++j)
                    if (gl_find(parent, j) == r && has[j] && mx[j] == mx[i] && my[j] == my[i]) ++k;
                if (k > topn) { topn = k; top = i; }
            }
            BandMotion bm = { 0 }, bmy = { 0 };
            GlLag lg = { 0 };
            double sx, sy;
            /* Trust the matched pieces only when they are most of the
             * character. Contra: Bill's running poses change his body's
             * tiles but keep the legs' tile while it shifts 6 px back under
             * him; that one piece alone said "Bill stepped 5 px back" and
             * he lurched on every running cycle. Fewer found: follow by
             * position (below), keeping the character's own speed. */
            if (m && topn * 100 >= m * GL_AGREE && m * 2 > pieces) {
                /* the character's motion state: from the agreeing pieces' last frame */
                for (int i = 0; i < nv && !bm.valid; ++i)
                    if (gl_find(parent, i) == r && has[i] && mx[i] == mx[top] && my[i] == my[top] && s_gl_prev_m[from[i]].valid) {
                        bm = s_gl_prev_m[from[i]];
                        bmy = s_gl_prev_my[from[i]];
                        lg = s_gl_prev_lag[from[i]];
                    }
                if (!bm.valid)
                    for (int i = 0; i < nv && !lg.have; ++i)
                        if (gl_find(parent, i) == r && has[i] && mx[i] == mx[top] && my[i] == my[top])
                            lg = s_gl_prev_lag[from[i]];
                for (int i = 0; i < nv; ++i) if (gl_find(parent, i) == r && has[i]) used[from[i]] = true;
                sx = mx[top];
                sy = my[top];
                /* its step measured with last frame's camera instead */
                int mprev = mx[top] - dx + s_spr_step;
                lag_prior(&lg, oam + vis[top] * 4);
                lag_update(&lg, mx[top], mprev, cam_moving);
                lag_remember(&lg, oam + vis[top] * 4);
                if (lg.lag) sx = mprev;
            } else if (m * 2 > pieces && chain_spread(parent, r, nv, has, mx, my) <= GL_CHAIN_SPREAD) {
                /* Most pieces found, moving by slightly different amounts: a
                 * flexing chain, not a pose change (Contra's Waterfall boss:
                 * each arm segment wobbles back 1,1,1 then on 3-4 px, the
                 * segments out of step; one shared motion fitted none of
                 * them, so they were drawn as the game put them, snapping
                 * every frame). Each found piece glides on its own motion.
                 * A piece that changed its tile (a fireball's flame
                 * $DB/$DC) takes its nearest piece of last frame, same
                 * palette, if that step is close to the others' (else it
                 * stood still for a frame and jumped 4 px). */
                int lox = 99, hix = -99, loy = 99, hiy = -99;
                for (int i = 0; i < nv; ++i) {
                    if (gl_find(parent, i) != r || !has[i]) continue;
                    if (mx[i] < lox) lox = mx[i];
                    if (mx[i] > hix) hix = mx[i];
                    if (my[i] < loy) loy = my[i];
                    if (my[i] > hiy) hiy = my[i];
                }
                for (int i = 0; i < nv; ++i) {
                    if (gl_find(parent, i) != r || has[i]) continue;
                    const uint8_t *o = oam + vis[i] * 4;
                    int bd = 1 << 30, bj = -1;
                    for (int j = 0; j < s_gl_prev_n; ++j) {
                        const GlSprite *pv = &s_gl_prev[j];
                        if (used[j] || pv->age || ((pv->attr ^ o[2]) & 3)) continue;
                        int ex = o[3] - pv->x + dx, ey = o[0] - pv->y + dy;
                        if (ex < lox - 1 || ex > hix + 1 || ey < loy - 1 || ey > hiy + 1) continue;
                        int d = abs(ex) + abs(ey);
                        if (d < bd) { bd = d; bj = j; }
                    }
                    if (bj < 0) continue;
                    from[i] = bj;
                    mx[i] = o[3] - s_gl_prev[bj].x + dx;
                    my[i] = o[0] - s_gl_prev[bj].y + dy;
                    has[i] = true;
                }
                for (int i = 0; i < nv; ++i) {
                    if (gl_find(parent, i) != r || !has[i]) continue;
                    used[from[i]] = true;
                    BandMotion pm = s_gl_prev_m[from[i]], pmy = s_gl_prev_my[from[i]];
                    GlLag pl = s_gl_prev_lag[from[i]];
                    int mprev = mx[i] - dx + s_spr_step;
                    lag_prior(&pl, oam + vis[i] * 4);
                    lag_update(&pl, mx[i], mprev, cam_moving);
                    lag_remember(&pl, oam + vis[i] * 4);
                    if (pl.lag) mx[i] = mprev;
                    s_glag[vis[i]] = pl;
                    s_lagshift[vis[i]] = (int8_t)(pl.lag ? s_spr_lead : 0);
                    ease_band(&pm, mx[i], false);
                    ease_band(&pmy, my[i], false);
                    s_gdx[vis[i]] = (int8_t)mx[i];
                    s_gdy[vis[i]] = (int8_t)my[i];
                    s_gl_ok[vis[i]] = true;
                    s_gm[vis[i]] = pm;
                    s_gmy[vis[i]] = pmy;
                    s_gliding += mx[i] != 0 || my[i] != 0;
                }
                continue;
            } else {
                /* No agreement: the character changed its picture (a pose,
                 * the lanterns' flame, a spinning star). Follow it by
                 * position: the nearest sprite of last frame, any tile, near
                 * each piece; if they carry a motion state, it keeps gliding
                 * at that speed through the change. */
                int pieces = 0, found = 0, nstep = 0;
                int stx[64], sty[64];                     /* each piece's step to its nearest */
                int pbj[64], pstx[64], psty[64];          /* per piece (by i): its nearest, and the step to it */
                for (int i = 0; i < nv; ++i) {
                    pbj[i] = -1;
                    if (gl_find(parent, i) != r) continue;
                    ++pieces;
                    const uint8_t *o = oam + vis[i] * 4;
                    int bd = 1 << 30, bj = -1;
                    for (int j = 0; j < s_gl_prev_n; ++j) {
                        const GlSprite *pv = &s_gl_prev[j];
                        if ((pv->attr ^ o[2]) & 3) continue;          /* same palette: not a neighbour's piece */
                        int ex = o[3] - pv->x + dx, ey = o[0] - pv->y + dy;
                        if (abs(ex) > GL_REACH || abs(ey) > GL_REACH) continue;
                        int d = abs(ex) + abs(ey) + pv->age * 4;
                        if (d < bd) { bd = d; bj = j; }
                    }
                    if (bj >= 0 && !s_gl_prev[bj].age) {
                        stx[nstep] = o[3] - s_gl_prev[bj].x + dx;
                        sty[nstep++] = o[0] - s_gl_prev[bj].y + dy;
                        pbj[i] = bj; pstx[i] = stx[nstep - 1]; psty[i] = sty[nstep - 1];
                    }
                    if (bj >= 0 && s_gl_prev_m[bj].valid) {
                        ++found;
                        used[bj] = true;
                        if (!bm.valid) { bm = s_gl_prev_m[bj]; bmy = s_gl_prev_my[bj]; lg = s_gl_prev_lag[bj]; }
                    }
                }
                if (!bm.valid || found * 2 < pieces) continue;
                sx = motion_speed(&bm);
                sy = bmy.valid ? motion_speed(&bmy) : 0;
                /* Most pieces agree on the step to where a piece was last
                 * frame: that is the step. Ryu running: his body keeps its
                 * tiles and screen spot, his legs change tiles every 4
                 * frames; only 2 of 4-5 pieces matched by tile, so his step
                 * was guessed from his average speed (1.33, the camera does
                 * 1.5) and he popped 0.65 px every 4 frames. */
                int best = 0, bk = -1;
                for (int a = 0; a < nstep; ++a) {
                    int k = 0;
                    for (int b2 = 0; b2 < nstep; ++b2) k += stx[b2] == stx[a] && sty[b2] == sty[a];
                    if (k > best) { best = k; bk = a; }
                }
                if (bk >= 0 && nstep * 2 > pieces && best * 100 >= nstep * GL_AGREE) {
                    sx = stx[bk];
                    sy = sty[bk];
                    if (lg.lag) sx = stx[bk] - dx + s_spr_step;   /* on the sprite camera */
                } else if (nstep * 2 > pieces && nstep >= 2) {
                    /* No step most agree on, but the steps are close: several
                     * small movers glued together by touching, not one body
                     * changing pose. Mega Man 2's fire-breathing dog: a new
                     * fireball every 3 frames, all the same tiles, each on its
                     * own point of the arc (-4,+3 / -3,+4 / -3,+1 ...), the
                     * tiles switching $DB/$DC at different times. One shared
                     * step slid every ball off its path and snapped it back
                     * each frame (a sawtooth: "the fire looks blurry"). Each
                     * found piece glides on its own step, continuing its
                     * nearest piece's motion (like the chain rule above). */
                    int x0 = 99, x1 = -99, y0 = 99, y1 = -99;
                    for (int a = 0; a < nstep; ++a) {
                        if (stx[a] < x0) x0 = stx[a];
                        if (stx[a] > x1) x1 = stx[a];
                        if (sty[a] < y0) y0 = sty[a];
                        if (sty[a] > y1) y1 = sty[a];
                    }
                    if (x1 - x0 <= GL_CHAIN_SPREAD && y1 - y0 <= GL_CHAIN_SPREAD) {
                        for (int i = 0; i < nv; ++i) {
                            if (gl_find(parent, i) != r || pbj[i] < 0) continue;
                            int bj = pbj[i];
                            used[bj] = true;
                            BandMotion pm = s_gl_prev_m[bj], pmy = s_gl_prev_my[bj];
                            ease_band(&pm, pstx[i], false);
                            ease_band(&pmy, psty[i], false);
                            s_gdx[vis[i]] = (int8_t)pstx[i];
                            s_gdy[vis[i]] = (int8_t)psty[i];
                            s_gl_ok[vis[i]] = true;
                            s_gm[vis[i]] = pm;
                            s_gmy[vis[i]] = pmy;
                            s_glag[vis[i]] = s_gl_prev_lag[bj];
                            s_lagshift[vis[i]] = 0;
                            s_gliding += pstx[i] != 0 || psty[i] != 0;
                        }
                        continue;
                    }
                }
            }
            ease_band(&bm, sx, false);
            ease_band(&bmy, sy, false);
            for (int i = 0; i < nv; ++i) {
                if (gl_find(parent, i) != r) continue;
                s_gdx[vis[i]] = (int8_t)lround(sx);
                s_gdy[vis[i]] = (int8_t)lround(sy);
                s_gl_ok[vis[i]] = true;
                s_gm[vis[i]] = bm;
                s_gmy[vis[i]] = bmy;
                s_glag[vis[i]] = lg;
                s_lagshift[vis[i]] = (int8_t)(lg.lag ? s_spr_lead : 0);
                s_gliding += sx != 0 || sy != 0;
            }
        }
    }
    /* Next frame's list: this frame's sprites, then the ghosts. */
    GlSprite nxt[GL_MAX];
    BandMotion nm[GL_MAX], nmy[GL_MAX];
    GlLag nl[GL_MAX];
    int n = 0;
    for (int i = 0; i < nv; ++i) {
        const uint8_t *o = oam + vis[i] * 4;
        nm[n] = s_gm[vis[i]];
        nmy[n] = s_gmy[vis[i]];
        nl[n] = s_glag[vis[i]];
        uint8_t small = on && !s_solid[i], blink = 0;
        if (on && small && s_from[i] >= 0)
            blink = s_gl_prev[s_from[i]].age > 0 || s_gl_prev[s_from[i]].blinker;
        nxt[n++] = (GlSprite){ o[0], o[3], o[1], o[2], 0, small, blink };
    }
    for (int j = 0; on && j < s_gl_prev_n && n < GL_MAX; ++j) {
        const GlSprite *p = &s_gl_prev[j];
        if (used[j] || p->age >= GL_GHOST_FRAMES || (!s_gl_prev_m[j].valid && !p->small)) continue;
        GlSprite g = *p;
        g.age++;
        g.x += (int)lround(motion_speed(&s_gl_prev_m[j])) - dx;   /* where it would be on screen now */
        g.y += (s_gl_prev_my[j].valid ? (int)lround(motion_speed(&s_gl_prev_my[j])) : 0) - dy;
        nm[n] = s_gl_prev_m[j];
        nm[n].d0 += nm[n].v;                                     /* its pictures went on gliding */
        nm[n].x += motion_speed(&nm[n]);
        nmy[n] = s_gl_prev_my[j];
        if (nmy[n].valid) { nmy[n].d0 += nmy[n].v; nmy[n].x += motion_speed(&nmy[n]); }
        nl[n] = s_gl_prev_lag[j];
        nxt[n++] = g;
    }
    /* Steady shots: blinkers missing this frame (ghosts just made), with a
     * motion, at most 8 px behind (the glide's limit) */
    s_nshot = 0;
    for (int k = nv; on && k < n && s_nshot < SHOT_MAX; ++k)
        if (nxt[k].age == 1 && nxt[k].small && nxt[k].blinker && nm[k].valid &&
            nxt[k].y < 0xEF && nxt[k].x > -8 && nxt[k].x < NES_W)
            s_shot[s_nshot++] = (SteadyShot){ nxt[k].y, nxt[k].x, nxt[k].tile, nxt[k].attr, nm[k], nmy[k] };
    memcpy(s_gl_prev, nxt, sizeof(GlSprite) * (size_t)n);
    memcpy(s_gl_prev_m, nm, sizeof(BandMotion) * (size_t)n);
    memcpy(s_gl_prev_my, nmy, sizeof(BandMotion) * (size_t)n);
    memcpy(s_gl_prev_lag, nl, sizeof(GlLag) * (size_t)n);
    s_gl_prev_n = n;
    s_gl_dx2 = on ? s_gl_dx1 : 0;
    s_gl_dx1 = on ? dx : 0;
}

static void smooth_reset(void)
{
    s_nband = s_nband_prev = 0;
    s_line_have = false;
    memset(s_bm, 0, sizeof(s_bm));
    s_cam_band = -1;
    s_gl_prev_n = 0;
    s_nshot = 0;
    memset(s_bmy, 0, sizeof(s_bmy));
    s_cam_dy = 0;
    memset(s_gl_prev_m, 0, sizeof(s_gl_prev_m));
    memset(s_gl_prev_my, 0, sizeof(s_gl_prev_my));
    memset(s_gl_prev_lag, 0, sizeof(s_gl_prev_lag));
    s_gl_dx1 = s_gl_dx2 = 0;
    s_spr_step = s_spr_lead = 0;
    s_cam_dx = 0;
    s_phase = 0;
}

/* The frame's sprites and the PPU state they need, copied when the picture
 * is prepared, for the in-between pictures. */
static uint8_t  s_snap_oam[256], s_snap_chr[0x2000];
static uint8_t  s_snap_mask[NES_H], s_snap_tall[NES_H];
static uint16_t s_snap_table[NES_H];
static uint32_t s_snap_col[16];
static uint8_t  s_big_op[NES_W * SCALE_MAX * NES_H * SCALE_MAX];
static uint8_t  s_taken[NES_W * SCALE_MAX * NES_H * SCALE_MAX];

static void snapshot_sprites(void)
{
    memcpy(s_snap_oam, cyc_render_oam(), sizeof(s_snap_oam));
    for (int a = 0; a < 0x2000; ++a) s_snap_chr[a] = cyc_render_chr((uint16_t)a);
    for (int y = 0; y < NES_H; ++y) {
        s_snap_mask[y] = cyc_render_line_mask(y);
        s_snap_tall[y] = cyc_render_line_sprite16(y);
        s_snap_table[y] = cyc_render_line_sprite_table(y);
    }
    for (int i = 0; i < 16; ++i) s_snap_col[i] = cyc_render_color(16 + i);
}

/* Where a sprite is drawn relative to where the game put it (native px),
 * at this picture's phase. Its world movement, shown behind at the same
 * eased pace as the camera: Ryu running with the camera (same step) stays
 * exactly where the game puts him on screen, a still enemy moves with the
 * scenery, others in between. Lagging objects also take this frame's
 * camera step (see GlLag). */
static void sprite_glide_offset(int slot, double phase, double *gx, double *gy)
{
    *gx = *gy = 0;
    if (!(s_glide && smooth_rate())) return;
    if (energy_bar(s_snap_oam + slot * 4)) return;   /* fixed on screen */
    {   /* On a band other than the camera's (the status bar: the item box's
         * icon is a sprite): fixed on that band, never glided. The game
         * keeps it still on screen; glided as a character it looked like it
         * moved against the camera and, with the scenery eased more gently
         * than characters, swayed left and right on every scroll. */
        const uint8_t *o = s_snap_oam + slot * 4;
        int b = s_line_band[clampi(o[0] + 9, 0, NES_H - 1)];
        if (b >= 0 && b != s_cam_band) { *gx = band_offset(b, phase); *gy = band_offset_y(b, phase); return; }
    }
    if (!s_gl_ok[slot]) {
        /* Not matched yet (just appeared): moves with the scenery it is on,
         * like a still object (lanterns scrolling into view), instead of
         * sitting where the game put it while the eased scenery trails up to
         * 4 px and jumping when it is matched next frame. */
        const uint8_t *o = s_snap_oam + slot * 4;
        int ln = clampi(o[0] + 9, 0, NES_H - 1);
        int b = s_line_band[ln];
        *gx = band_offset(b, phase) + (s_tile_lag[o[1]][o[2] & 3] >= LAG_ON ? s_spr_lead : 0);
        *gy = band_offset_y(b, phase);
        return;
    }
    double q = 1.0 - phase;
    const BandMotion *m = &s_gm[slot];

    double own = m->valid ? m->x - (m->d0 + m->v * phase) : s_gdx[slot] * q;
    own = own > SMOOTH_MAX_STEP ? SMOOTH_MAX_STEP : own < -SMOOTH_MAX_STEP ? -SMOOTH_MAX_STEP : own;
    *gx = band_offset(s_cam_band, phase) - own + s_lagshift[slot];
    const BandMotion *my = &s_gmy[slot];
    double owny = my->valid ? my->x - (my->d0 + my->v * phase) : s_gdy[slot] * q;
    owny = owny > SMOOTH_MAX_STEP ? SMOOTH_MAX_STEP : owny < -SMOOTH_MAX_STEP ? -SMOOTH_MAX_STEP : owny;
    *gy = band_offset_y(s_cam_band, phase) - owny;
}

static int floordiv(int a, int k) { return a >= 0 ? a / k : -((-a + k - 1) / k); }

/* An in-between picture (or the frame's own, phase 0): every band shifted
 * back by the part of its step still to come, then every sprite over it. */
/* This picture's background: during a colour crossfade, the previous colours
 * fading into the new (lined up with the camera), else s_bg itself. */
static const uint32_t *fade_background(void)
{
    if (!s_cfade || !s_fade_ok || s_fade_gen != s_bg_gen || !s_bg_ok) return s_bg;
    double w = ((double)(s_prepared - s_fade_start) + s_phase) / s_fade_period;   /* share of the new colours */
    if (w >= 1 || w < 0) return s_bg;
    long dx = s_bg_x - s_fade_x, dy = s_bg_y - s_fade_y;
    if (labs(dx) > 64 || labs(dy) > 64) return s_bg;
    uint32_t wn = (uint32_t)(w * 256 + 0.5), wo = 256 - wn;   /* integer blend: ~0.2 ms a picture */
    for (int y = 0; y < NES_H; ++y) {
        long fy = y + dy;
        const uint32_t *cur = s_bg + y * NES_W;
        uint32_t *o = s_bgmix + y * NES_W;
        if (fy < 0 || fy >= NES_H) { memcpy(o, cur, NES_W * sizeof(*o)); continue; }
        const uint32_t *old = s_fade_bg + fy * NES_W;
        for (int x = 0; x < NES_W; ++x) {
            long fx = x + dx;
            uint32_t b = cur[x];
            if (fx < 0 || fx >= NES_W || old[fx] == b) { o[x] = b; continue; }
            uint32_t a = old[fx];
            uint32_t rb = (((a & 0xFF00FFu) * wo + (b & 0xFF00FFu) * wn) >> 8) & 0xFF00FFu;
            uint32_t g  = (((a & 0x00FF00u) * wo + (b & 0x00FF00u) * wn) >> 8) & 0x00FF00u;
            o[x] = (b & 0xFF000000u) | rb | g;
        }
    }
    return s_bgmix;
}

/* MM2_PERF_LOG=FILE: once a second, how long our drawing and frame-end work
 * take (averages and worst), rows drawn and sprite pixels written. */
static FILE  *s_perf; static bool s_perf_tried;
static double s_pf_draw, s_pf_draw_max, s_pf_prep, s_pf_prep_max, s_pf_fade;
static long   s_pf_pics, s_pf_frames, s_pf_rows, s_pf_spx, s_pf_slots;
static long   s_pf_why[6], s_pf_path[3], s_pf_bands, s_pf_bad;
static long   s_pf_ly[2], s_pf_lyn, s_pf_lag; static double s_pf_lyb, s_pf_lyb_max;   /* GPU layers: pictures layered / CPU, builds */   /* prepare: 0 ok 1 grab 2 cinema 3 self-check 4 compose 5 no smooth; present: smooth/native/NULL */
static double now_ms(void) { struct timespec ts; timespec_get(&ts, TIME_UTC); return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6; }
static void perf_flush(void)
{
    if (!s_perf_tried) { const char *e = getenv("MM2_PERF_LOG"); s_perf_tried = true; if (e && *e) s_perf = fopen(e, "w"); }
    if (!s_perf || s_pf_frames < 60) return;
    fprintf(s_perf, "frame %ld: pictures %ld | draw avg %.2f max %.2f ms (fade %.2f) | prepare avg %.2f max %.2f ms | rows/pic %ld sprite px/pic %ld slots/pic %ld"
            " | prepare ok %ld grab %ld cinema %ld selfcheck %ld compose %ld nosmooth %ld | present smooth %ld native %ld null %ld | bands avg %.1f checkpx %ld nband %d rate %d\n",
            s_frame, s_pf_pics, s_pf_pics ? s_pf_draw / s_pf_pics : 0, s_pf_draw_max, s_pf_pics ? s_pf_fade / s_pf_pics : 0,
            s_pf_prep / s_pf_frames, s_pf_prep_max, s_pf_pics ? s_pf_rows / s_pf_pics : 0, s_pf_pics ? s_pf_spx / s_pf_pics : 0, s_pf_pics ? s_pf_slots / s_pf_pics : 0,
            s_pf_why[0], s_pf_why[1], s_pf_why[2], s_pf_why[3], s_pf_why[4], s_pf_why[5], s_pf_path[0], s_pf_path[1], s_pf_path[2],
            (double)s_pf_bands / s_pf_frames, s_pf_bad, s_nband, s_present_rate);
    fprintf(s_perf, "frame %ld: gpu layers %ld cpu %ld | layer build avg %.2f max %.2f ms | lag frames %ld mode %d\n", s_frame,
            s_pf_ly[0], s_pf_ly[1], s_pf_lyn ? s_pf_lyb / s_pf_lyn : 0, s_pf_lyb_max, s_pf_lag, s_lag_mode);
    s_pf_ly[0] = s_pf_ly[1] = s_pf_lyn = s_pf_lag = 0; s_pf_lyb = s_pf_lyb_max = 0;
    memset(s_pf_why, 0, sizeof(s_pf_why)); memset(s_pf_path, 0, sizeof(s_pf_path)); s_pf_bands = s_pf_bad = 0;
    fflush(s_perf);
    s_pf_draw = s_pf_draw_max = s_pf_prep = s_pf_prep_max = s_pf_fade = 0;
    s_pf_pics = s_pf_frames = s_pf_rows = s_pf_spx = s_pf_slots = 0;
}

static void draw_smooth(uint32_t *out, int ow, int oh, int k, Crop c)
{
    double t_fade = s_perf ? now_ms() : 0;
    const uint32_t *bgnow = fade_background();
    if (s_perf) s_pf_fade += now_ms() - t_fade;
    s_pf_slots += s_nslots;
    int prev_src = -1, prev_ko = 0;
    for (int y = 0; y < oh; ++y) {
        uint32_t *o = out + (size_t)y * (size_t)ow;
        uint8_t *bo = s_big_op + (size_t)y * (size_t)ow;
        int yo = c.top + y / k;                    /* the screen line this row is on */
        int b = s_line_band[yo];
        /* up/down: the row shows the band's line koy/k above it (trailing
         * the camera, at most 8 px: under the edge crop), kept inside the band */
        int koy = smooth_rate() && b >= 0 ? (int)lround(band_offset_y(b, s_phase) * k) : 0;
        int yn = floordiv(c.top * k + y - koy, k);
        if (b >= 0) {
            int y1 = b + 1 < s_nband ? s_band[b + 1].start : NES_H;
            yn = clampi(yn, s_band[b].start, y1 - 1);
        }
        yn = clampi(yn, 0, NES_H - 1);
        const uint32_t *bgsrc = bgnow; const uint8_t *opsrc = s_bgop; int srcid = 0;
        int clean0 = c.top, clean1 = NES_H - 1 - c.bottom;
        bool vscroll = smooth_rate() && s_vscroll_age < VSCROLL_HOLD;
        if (vscroll) { clean0 += VSCROLL_EDGE; clean1 -= VSCROLL_EDGE; }
        if ((koy || vscroll) && b >= 0 && b == s_cam_band && (yn < clean0 || yn > clean1)) {
            /* a hidden edge line: the same stage row from the last frames */
            int h, found = 0;
            for (h = 0; h < BG_HIST && !found; ++h) {
                if (!s_bgh_ok[h] || !s_bg_ok || s_bgh_gen[h] != s_bg_gen || s_bgh_x[h] != s_bg_x) continue;
                long yh = s_bg_y + yn - s_bgh_y[h];
                if (yh >= clean0 && yh <= clean1) {
                    bgsrc = s_bgh[h]; opsrc = s_bgoph[h]; yn = (int)yh; srcid = h + 1; found = 1;
                }
            }
            if (!found) yn = clampi(yn, c.top, NES_H - 1 - c.bottom);   /* else as the game drew it, never a hidden line */
        }
        double off = (smooth_rate() ? band_offset(b, s_phase) : 0) + shake_off(b);
        int ko = (int)lround(off * k);
        if (y && yn + srcid * 1000 == prev_src && ko == prev_ko) {   /* the same as the row above */
            memcpy(o, o - ow, (size_t)ow * sizeof(*o));
            memcpy(bo, bo - ow, (size_t)ow);
            continue;
        }
        prev_src = yn + srcid * 1000;
        prev_ko = ko;
        ++s_pf_rows;
        const uint32_t *bg = bgsrc + yn * NES_W;
        const uint8_t *op = opsrc + yn * NES_W;
        int g = c.left * k - ko;
        int sx = floordiv(g, k), rem = g - sx * k;
        for (int x = 0; x < ow; ++x) {
            int cx = sx < 0 ? 0 : sx >= NES_W ? NES_W - 1 : sx;
            o[x] = bg[cx];
            bo[x] = op[cx];
            if (++rem == k) { rem = 0; ++sx; }
        }
    }
    memset(s_taken, 0, (size_t)ow * (size_t)oh);
    for (int i = 0; i < s_nslots; ++i) {
        int slot = s_slots[i];
        const uint8_t *o = s_snap_oam + slot * 4;
        int ytop = o[0] + 1;
        int ln = clampi(ytop, 0, NES_H - 1);
        if (!(s_snap_mask[ln] & 0x10)) continue;
        bool tall = s_snap_tall[ln];
        uint16_t table = s_snap_table[ln];
        int rows = tall ? 16 : 8;
        double gx = 0, gy = 0;
        sprite_glide_offset(slot, s_phase, &gx, &gy);
        int x0 = o[3] * k + (int)lround(gx * k) - c.left * k;
        int y0 = ytop * k + (int)lround(gy * k) - c.top * k;
        unsigned attr = o[2];
        for (int r = 0; r < rows; ++r) {
            int row = (attr & 0x80) ? rows - 1 - r : r;
            uint16_t pattern = sprite_pattern(o, tall, table, row);
            uint8_t lo = s_snap_chr[(pattern + (row & 7)) & 0x1FFF];
            uint8_t hi = s_snap_chr[(pattern + (row & 7) + 8) & 0x1FFF];
            if (!(lo | hi)) continue;
            for (int cc = 0; cc < 8; ++cc) {
                int bit = (attr & 0x40) ? cc : 7 - cc;
                int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (!v) continue;
                uint32_t colour = s_snap_col[(attr & 3) * 4 + v];
                for (int yy = y0 + r * k; yy < y0 + (r + 1) * k; ++yy) {
                    if (yy < 0 || yy >= oh) continue;
                    for (int xx = x0 + cc * k; xx < x0 + (cc + 1) * k; ++xx) {
                        if (xx < 0 || xx >= ow) continue;
                        size_t at = (size_t)yy * (size_t)ow + (size_t)xx;
                        if (s_taken[at]) continue;
                        s_taken[at] = 1;
                        ++s_pf_spx;
                        if ((attr & 0x20) && s_big_op[at]) continue;
                        out[at] = colour;
                    }
                }
            }
        }
    }
    /* steady shots: behind every sprite of the frame (drawn last, s_taken) */
    for (int i = 0; s_shots && s_glide && smooth_rate() && i < s_nshot; ++i) {
        const SteadyShot *sh = &s_shot[i];
        uint8_t ob[4] = { (uint8_t)sh->y, sh->tile, sh->attr, 0 };
        const uint8_t *o = ob;
        int ytop = sh->y + 1;
        int ln = clampi(ytop, 0, NES_H - 1);
        if (!(s_snap_mask[ln] & 0x10)) continue;
        bool tall = s_snap_tall[ln];
        uint16_t table = s_snap_table[ln];
        int rows = tall ? 16 : 8;
        double own = sh->m.x - (sh->m.d0 + sh->m.v * s_phase);
        own = own > SMOOTH_MAX_STEP ? SMOOTH_MAX_STEP : own < -SMOOTH_MAX_STEP ? -SMOOTH_MAX_STEP : own;
        double gx = band_offset(s_cam_band, s_phase) - own, gy = band_offset_y(s_cam_band, s_phase);
        if (sh->my.valid) {
            double owny = sh->my.x - (sh->my.d0 + sh->my.v * s_phase);
            gy -= owny > SMOOTH_MAX_STEP ? SMOOTH_MAX_STEP : owny < -SMOOTH_MAX_STEP ? -SMOOTH_MAX_STEP : owny;
        }
        int x0 = sh->x * k + (int)lround(gx * k) - c.left * k;
        int y0 = ytop * k + (int)lround(gy * k) - c.top * k;
        unsigned attr = o[2];
        for (int r = 0; r < rows; ++r) {
            int row = (attr & 0x80) ? rows - 1 - r : r;
            uint16_t pattern = sprite_pattern(o, tall, table, row);
            uint8_t lo = s_snap_chr[(pattern + (row & 7)) & 0x1FFF];
            uint8_t hi = s_snap_chr[(pattern + (row & 7) + 8) & 0x1FFF];
            if (!(lo | hi)) continue;
            for (int cc = 0; cc < 8; ++cc) {
                int bit = (attr & 0x40) ? cc : 7 - cc;
                int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (!v) continue;
                uint32_t colour = s_snap_col[(attr & 3) * 4 + v];
                for (int yy = y0 + r * k; yy < y0 + (r + 1) * k; ++yy) {
                    if (yy < 0 || yy >= oh) continue;
                    for (int xx = x0 + cc * k; xx < x0 + (cc + 1) * k; ++xx) {
                        if (xx < 0 || xx >= ow) continue;
                        size_t at = (size_t)yy * (size_t)ow + (size_t)xx;
                        if (s_taken[at]) continue;
                        s_taken[at] = 1;
                        if ((attr & 0x20) && s_big_op[at]) continue;
                        out[at] = colour;
                    }
                }
            }
        }
    }
}

static void present_phase(void *ctx, double phase)
{
    (void)ctx;
    s_phase = phase;
}

/* A mid-frame CHR change (what the self-check is for) shows as hundreds to
 * thousands of mismatched pixels. 4-7 (Dec 3: the Hot Dog's fire, Monking)
 * switched to the NES's own picture for half a second each time - its sprite
 * flicker, no glide - "both flickering". Fewer than this are tolerated (and
 * logged with MM2_PERF_LOG: CHECK lines, mm2check-N-ours/nes.ppm). */
enum { MIDCHR_HOLD = 30, MIDCHR_MIN_PX = 64 };
static int s_midchr_hold;   /* frames left showing the NES's own picture (mid-frame CHR) */

static int sprite_check(int *lines);

static void prepare_work(void);
static void prepare(void)
{
    perf_flush();
    double t0 = s_perf ? now_ms() : 0;
    prepare_work();
    if (s_perf) { double d = now_ms() - t0; s_pf_prep += d; if (d > s_pf_prep_max) s_pf_prep_max = d; ++s_pf_frames; }
}
static long s_prep_count;   /* prepare_work calls (the GPU layers rebuild after each) */
static void prepare_work(void)
{
    ++s_prep_count;
    s_prepared = s_frame;
    s_have_comp = false;
    if (s_bgh_frame != s_frame) {                         /* once a frame: last frame's background becomes history */
        s_bgh_frame = s_frame;
        for (int h = BG_HIST - 1; h > 0; --h) {
            memcpy(s_bgh[h], s_bgh[h - 1], sizeof(s_bgh[0]));
            memcpy(s_bgoph[h], s_bgoph[h - 1], sizeof(s_bgoph[0]));
            s_bgh_x[h] = s_bgh_x[h - 1]; s_bgh_y[h] = s_bgh_y[h - 1]; s_bgh_gen[h] = s_bgh_gen[h - 1]; s_bgh_ok[h] = s_bgh_ok[h - 1];
        }
        memcpy(s_bgh[0], s_bg, sizeof(s_bg));
        memcpy(s_bgoph[0], s_bgop, sizeof(s_bgop));
        s_bgh_x[0] = s_bg_x; s_bgh_y[0] = s_bg_y; s_bgh_gen[0] = s_bg_gen; s_bgh_ok[0] = s_bg_ok;
        s_bg_ok = false;
    }
    if (!grab_native()) { ++s_pf_why[1]; return; }
    if (s_flow_frame != s_frame) { s_flow_frame = s_frame; flow_measure(); }   /* once a frame */
    { int nb = count_bands(); s_pf_bands += nb; if (nb >= CINEMA_BANDS) { ++s_pf_why[2]; return; } }   /* cinema: as the NES drew it */
    bool smooth = (smooth_rate() && s_nband > 0) || shake_active();
    /* Ninja Gaiden's cinema scenes are letterboxed (few bands) but switch the
     * sprites' CHR bank mid-frame (picture sprites, then the text's font): a
     * redraw from the frame-end CHR shows font tiles over the picture. The
     * self-check (the game's order must reproduce the NES picture on lines
     * with 8 sprites or fewer) catches it; 0 mismatches on every Stage 1-1
     * frame of the route. On a mismatch, show the NES's picture for 30 frames. */
    bool flow = s_flow != FLOW_GAME && s_flow_any;
    if (s_unlimit || smooth || flow) {
        int lines, bad = sprite_check(&lines);
        s_prepared = s_frame;   /* sprite_check marks s_comp as stale; this frame is still being prepared */
        if (bad > 0) s_pf_bad += bad;
        if (bad > MIDCHR_MIN_PX) s_midchr_hold = MIDCHR_HOLD;
        else if (s_midchr_hold > 0) --s_midchr_hold;
        if (s_midchr_hold > 0) { ++s_pf_why[3]; return; }
    }
    if (s_unlimit || smooth || flow) s_have_comp = compose(s_unlimit ? s_order : 0);
    s_pf_why[!s_have_comp ? 4 : !smooth ? 5 : 0]++;
    if (s_have_comp) { s_bg_x = s_cum_x; s_bg_y = s_cum_y; s_bg_gen = s_cum_gen; s_bg_ok = true; }
    if (s_have_comp && s_fade_frame != s_frame) {          /* once a frame: did the background's colours change? */
        s_fade_frame = s_frame;
        uint8_t pal[16];
        for (int i = 0; i < 16; ++i) pal[i] = (i & 3) ? cyc_render_palette(i) & 0x3F : 0;   /* not the backdrop (flashes) */
        bool changed = s_pal_have && memcmp(pal, s_pal_prev, sizeof(pal)) != 0;
        memcpy(s_pal_prev, pal, sizeof(pal));
        s_pal_have = true;
        if (changed && s_bgh_ok[0] && s_bgh_gen[0] == s_bg_gen) {
            memcpy(s_fade_bg, s_bgh[0], sizeof(s_fade_bg));
            s_fade_x = s_bgh_x[0]; s_fade_y = s_bgh_y[0]; s_fade_gen = s_bg_gen; s_fade_ok = true;
            long gap = s_frame - s_pal_change_prev;
            s_fade_period = gap >= 2 && gap <= 8 ? (int)gap : s_fade_period;
            s_fade_start = s_frame;
        }
        if (changed) s_pal_change_prev = s_frame;
    }
    if (s_have_comp && smooth) snapshot_sprites();
}

static int s_plain;   /* --plain 1: the engine's own picture, as before step 1 */

static const uint32_t *present(void *ctx, int *width, int *height)
{
    (void)ctx;
    if (s_plain) return NULL;
    if (s_prepared != s_frame) prepare();
    if (s_prepared != s_frame) { ++s_pf_path[2]; return NULL; }
    const uint32_t *src = s_have_comp ? s_comp : s_native;
    int k = s_scale;
    Crop c = s_crop;
    int ow = (NES_W - c.left - c.right) * k, oh = (NES_H - c.top - c.bottom) * k;
    if (ow <= 0 || oh <= 0) return NULL;
    if (s_have_comp && ((smooth_rate() && s_nband > 0) || shake_active())) {
        double t0 = s_perf ? now_ms() : 0;
        draw_smooth(s_big, ow, oh, k, c);
        s_big_drawn = true;
        if (s_perf) { double d = now_ms() - t0; s_pf_draw += d; if (d > s_pf_draw_max) s_pf_draw_max = d; ++s_pf_pics; }
        ++s_pf_path[0];
        *width = ow;
        *height = oh;
        return s_big;
    }
    ++s_pf_path[1];
    /* The NES's own picture changes once a frame: scale it once, then hand
     * the same picture to the in-between presents (at 240 the scaling ran
     * 4 times a frame and held the main thread). */
    static long nat_frame = -1; static int nat_k, nat_ow, nat_oh; static const uint32_t *nat_src;
    if (nat_frame != s_frame || nat_k != k || nat_ow != ow || nat_oh != oh || nat_src != src || s_big_drawn) {
        int sw = NES_W - c.left - c.right;
        for (int sy = 0; sy < oh / k; ++sy) {
            const uint32_t *row = src + (c.top + sy) * NES_W + c.left;
            uint32_t *out = s_big + (size_t)sy * k * (size_t)ow;
            for (int x = 0; x < sw; ++x) { uint32_t v = row[x]; for (int j = 0; j < k; ++j) out[x * k + j] = v; }
            for (int j = 1; j < k; ++j) memcpy(out + (size_t)j * ow, out, (size_t)ow * sizeof(uint32_t));
        }
        nat_frame = s_frame; nat_k = k; nat_ow = ow; nat_oh = oh; nat_src = src; s_big_drawn = false;
    }
    *width = ow;
    *height = oh;
    return s_big;
}

/* The redrawn picture in the game's own order must equal the NES's picture
 * on every line with 8 sprites or fewer. Returns the mismatched pixels;
 * *lines gets the number of lines compared. */
/* MM2_PERF_LOG: when the self-check fails, say where (a few pictures of
 * both sides, a line per failure with what differs). */
static void check_ppm(const char *name, const uint32_t *px)
{
    FILE *f = fopen(name, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", NES_W, NES_H);
    for (int i = 0; i < NES_W * NES_H; ++i) { uint8_t b[3] = { px[i] >> 16, px[i] >> 8, px[i] }; fwrite(b, 1, 3, f); }
    fclose(f);
}
static void check_dump(int bad)
{
    static long last = -1000; static int dumps, lines_out;
    if (lines_out >= 400 || s_frame - last < 30) return;
    last = s_frame; ++lines_out;
    int on_bd = 0, on_spr = 0, first = -1, rows[8] = { 0 };
    for (int i = 0; i < NES_W * NES_H; ++i) {
        if ((s_comp[i] & 0xFFFFFFu) == (s_native[i] & 0xFFFFFFu)) continue;
        if (first < 0) first = i;
        if (!s_bgop[i]) ++on_bd;
        if (s_at[i]) ++on_spr;
        ++rows[(i / NES_W) / 30];
    }
    fprintf(s_perf, "CHECK frame %ld bad %d backdrop %d sprite %d rows/30:", s_frame, bad, on_bd, on_spr);
    for (int r = 0; r < 8; ++r) fprintf(s_perf, " %d", rows[r]);
    fprintf(s_perf, " first (%d,%d) ours %06X nes %06X pal ", first % NES_W, first / NES_W,
            first >= 0 ? s_comp[first] & 0xFFFFFFu : 0, first >= 0 ? s_native[first] & 0xFFFFFFu : 0);
    for (int i = 0; i < 32; ++i) fprintf(s_perf, "%02x", cyc_render_palette(i) & 0x3F);
    fprintf(s_perf, " mask %02x fl %d/%d/%d\n", cyc_render_line_mask(120), s_fl_white, s_fl_whole, s_flash);
    if (dumps < 8) {
        char n[64];
        snprintf(n, sizeof n, "mm2check-%d-ours.ppm", dumps); check_ppm(n, s_comp);
        snprintf(n, sizeof n, "mm2check-%d-nes.ppm", dumps); check_ppm(n, s_native);
        ++dumps;
    }
    fflush(s_perf);
}

static int sprite_check(int *lines)
{
    *lines = 0;
    s_checking = true;
    bool ok = grab_native() && compose(0);
    s_checking = false;
    if (!ok) return -1;
    const uint8_t *oam = cyc_render_oam();
    int bad = 0;
    for (int py = 0; py < NES_H; ++py) {
        int rows = cyc_render_line_sprite16(py) ? 16 : 8, n = 0;
        for (int slot = 0; slot < 64; ++slot) {
            int r = py - (oam[slot * 4] + 1);
            if (oam[slot * 4] < 0xEF && r >= 0 && r < rows) ++n;
        }
        if (n > 8) continue;
        ++*lines;
        for (int x = 0; x < NES_W; ++x)
            bad += (s_comp[py * NES_W + x] & 0xFFFFFFu) != (s_native[py * NES_W + x] & 0xFFFFFFu);
    }
    s_prepared = -1;   /* s_comp now holds the check's picture */
    if (s_perf && bad > 0) check_dump(bad);
    return bad;
}

/* ---- GPU layers (engine present_layers; ~/Projects/MM2_GPU_layers_plan.txt) ----
 * draw_smooth drew every in-between picture on the CPU at 4x and the window
 * uploaded it whole, 4 times a frame. Now the CPU builds a few native-size
 * layers once a frame (ly_build) and the graphics card places them for every
 * picture at fractional positions (ly_layers), back to front:
 *   BG   the background: one layer per run of screen lines on the same scroll
 *        band, moved by that band's offset, clipped to its rows. The camera
 *        band's hidden edge rows (vertical scrolls) come from the history
 *        frames, as in draw_smooth.
 *   SB*  sprites behind the background, one layer per glide group
 *   BGO  the background's opaque pixels again (only when there are SB layers)
 *   SF*  sprites in front, one layer per glide group
 * A glide group: sprites whose offsets agree at phases 0, 1/4 .. 1 (energy
 * bars: offset 0). Overlaps follow draw_smooth (the nearer sprite in s_slots
 * order wins): a farther sprite's pixel is left out of its layer when that
 * layer is drawn above the nearer one's, and kept when below (nothing opens
 * up when they glide apart). Colour cycling crossfade: the background layers
 * are refilled per picture (0.3 ms, a 240 KB upload). Not smoothing (60
 * pictures, cinema, self-check hold): the frame's picture as one native layer
 * uploaded once a frame. Steady shots on: the CPU picture (return 0).
 * Env CYC_GPU_LAYERS=0 (engine) turns it off.
 * MM2_LAYER_CHECK=1: every 60th frame the CPU composes the layers and
 * compares them with draw_smooth's picture at the same phase (stderr; the
 * first 6 with differences as mm2layer-N-cpu.ppm / -gpu.ppm). */
enum { LY_PH = 5, LY_MAXG = 40, LY_RUNS = 24, LY_SPR_W = NES_W + 16, LY_SPR_H = NES_H + 32,
       LY_OWN_M = 32, LY_OWN_W = NES_W + 2 * LY_OWN_M, LY_OWN_H = NES_H + 2 * LY_OWN_M + 32,
       LY_SLOT_PIC = 0, LY_SLOT_BG = 1, LY_SLOT_BGO = 2, LY_SLOT_H = 3, LY_SLOT_HO = 3 + BG_HIST,
       LY_SLOT_SPR = 3 + 2 * BG_HIST };
typedef struct { double gx[LY_PH], gy[LY_PH]; bool behind; int rep, x0, y0, x1, y1; } LyGroup;
typedef struct { int b, y0, y1; } LyRun;
static uint32_t s_ly_bg[NES_W * NES_H], s_ly_bgo[NES_W * NES_H], s_ly_pic[NES_W * NES_H];
static uint32_t s_ly_h[BG_HIST][NES_W * NES_H], s_ly_ho[BG_HIST][NES_W * NES_H];
static uint32_t s_ly_spr[LY_MAXG][LY_SPR_W * LY_SPR_H];
static uint8_t  s_ly_own[LY_OWN_W * LY_OWN_H];
static LyGroup  s_ly_g[LY_MAXG];
static int      s_ly_ng, s_ly_nbehind, s_ly_order[LY_MAXG], s_ly_ig[64];
static LyRun    s_ly_run[LY_RUNS];
static int      s_ly_nrun;
static bool     s_ly_hist[BG_HIST], s_ly_ok, s_ly_smooth;
static long     s_ly_built = -1;
static uint64_t s_ly_ver, s_ly_bgver, s_ly_fadever = 1ull << 48;
static const uint32_t *s_ly_bgsrc;

static void ly_fill(uint32_t *dst, uint32_t *dsto, const uint32_t *src, const uint8_t *op)
{
    for (int i = 0; i < NES_W * NES_H; ++i) {
        uint32_t v = src[i] | 0xFF000000u;
        dst[i] = v;
        if (dsto) dsto[i] = op[i] ? v : 0;
    }
}

/* Once a frame (the first picture after prepare). */
static void ly_build(void)
{
    s_ly_ok = false;
    ++s_ly_ver;
    s_ly_smooth = s_have_comp && ((smooth_rate() && s_nband > 0) || shake_active());
    if (!s_ly_smooth) {
        const uint32_t *src = s_have_comp ? s_comp : s_native;
        for (int i = 0; i < NES_W * NES_H; ++i) s_ly_pic[i] = src[i] | 0xFF000000u;
        s_ly_ok = true;
        return;
    }
    if (s_shots && s_glide && smooth_rate() && s_nshot > 0) return;
    Crop c = s_crop;
    s_ly_nrun = 0;
    for (int y = c.top; y <= NES_H - 1 - c.bottom; ++y) {
        int b = s_line_band[y];
        if (s_ly_nrun && s_ly_run[s_ly_nrun - 1].b == b) { s_ly_run[s_ly_nrun - 1].y1 = y; continue; }
        if (s_ly_nrun == LY_RUNS) return;
        s_ly_run[s_ly_nrun++] = (LyRun){ b, y, y };
    }
    /* glide groups, in order of their nearest sprite */
    static const double ph[LY_PH] = { 0, 0.25, 0.5, 0.75, 1 };
    s_ly_ng = 0;
    for (int i = 0; i < s_nslots; ++i) {
        s_ly_ig[i] = -1;
        int slot = s_slots[i];
        const uint8_t *o = s_snap_oam + slot * 4;
        int ytop = o[0] + 1, ln = clampi(ytop, 0, NES_H - 1);
        if (!(s_snap_mask[ln] & 0x10)) continue;
        LyGroup t;
        memset(&t, 0, sizeof t);
        t.behind = (o[2] & 0x20) != 0;
        for (int p = 0; p < LY_PH; ++p) sprite_glide_offset(slot, ph[p], &t.gx[p], &t.gy[p]);
        int g;
        for (g = 0; g < s_ly_ng; ++g) {
            const LyGroup *G = &s_ly_g[g];
            if (G->behind != t.behind) continue;
            int p;
            for (p = 0; p < LY_PH; ++p)
                if (fabs(G->gx[p] - t.gx[p]) > 1e-6 || fabs(G->gy[p] - t.gy[p]) > 1e-6) break;
            if (p == LY_PH) break;
        }
        if (g == s_ly_ng) {
            if (s_ly_ng == LY_MAXG) return;
            t.rep = slot; t.x0 = t.y0 = 1 << 20; t.x1 = t.y1 = -1;
            s_ly_g[s_ly_ng++] = t;
        }
        LyGroup *G = &s_ly_g[g];
        int rows = s_snap_tall[ln] ? 16 : 8;
        if (o[3] < G->x0) G->x0 = o[3];
        if (o[3] + 8 > G->x1) G->x1 = o[3] + 8;
        if (ytop < G->y0) G->y0 = ytop;
        if (ytop + rows > G->y1) G->y1 = ytop + rows;
        s_ly_ig[i] = g;
    }
    int rank[LY_MAXG], n = 0;
    s_ly_nbehind = 0;
    for (int pass = 0; pass < 2; ++pass)            /* behind, then in front; nearest last */
        for (int g = s_ly_ng - 1; g >= 0; --g)
            if (s_ly_g[g].behind == (pass == 0)) { rank[g] = n; s_ly_order[n++] = g; s_ly_nbehind += pass == 0; }
    for (int g = 0; g < s_ly_ng; ++g) {
        const LyGroup *G = &s_ly_g[g];
        for (int y = G->y0; y < G->y1; ++y) memset(s_ly_spr[g] + y * LY_SPR_W + G->x0, 0, (size_t)(G->x1 - G->x0) * 4);
    }
    memset(s_ly_own, 0, sizeof s_ly_own);
    for (int i = 0; i < s_nslots; ++i) {
        int g = s_ly_ig[i];
        if (g < 0) continue;
        const uint8_t *o = s_snap_oam + s_slots[i] * 4;
        int ytop = o[0] + 1, ln = clampi(ytop, 0, NES_H - 1);
        bool tall = s_snap_tall[ln];
        uint16_t table = s_snap_table[ln];
        int rows = tall ? 16 : 8;
        unsigned attr = o[2];
        int dx = (int)lround(s_ly_g[g].gx[0]), dy = (int)lround(s_ly_g[g].gy[0]);   /* where it is at phase 0 */
        uint32_t *buf = s_ly_spr[g];
        for (int r = 0; r < rows; ++r) {
            int row = (attr & 0x80) ? rows - 1 - r : r;
            uint16_t pattern = sprite_pattern(o, tall, table, row);
            uint8_t lo = s_snap_chr[(pattern + (row & 7)) & 0x1FFF];
            uint8_t hi = s_snap_chr[(pattern + (row & 7) + 8) & 0x1FFF];
            if (!(lo | hi)) continue;
            for (int cc = 0; cc < 8; ++cc) {
                int bit = (attr & 0x40) ? cc : 7 - cc;
                int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                if (!v) continue;
                int nx = o[3] + cc, ny = ytop + r;
                uint32_t *px = buf + ny * LY_SPR_W + nx;
                if (*px) continue;                               /* a nearer sprite of the same group */
                int sx = nx + dx + LY_OWN_M, sy = ny + dy + LY_OWN_M;
                uint8_t *own = sx >= 0 && sx < LY_OWN_W && sy >= 0 && sy < LY_OWN_H ? &s_ly_own[sy * LY_OWN_W + sx] : NULL;
                if (own && *own) {
                    int og = s_ly_ig[*own - 1];
                    if (og == g || rank[g] > rank[og]) continue; /* drawn above the nearer one: left out */
                } else if (own) *own = (uint8_t)(i + 1);
                *px = s_snap_col[(attr & 3) * 4 + v] | 0xFF000000u;
            }
        }
    }
    ly_fill(s_ly_bg, s_ly_nbehind ? s_ly_bgo : NULL, s_bg, s_bgop);
    s_ly_bgsrc = s_bg;
    s_ly_bgver = s_ly_ver;
    bool want = smooth_rate() && s_cam_band >= 0 &&
                (s_vscroll_age < VSCROLL_HOLD || s_bmy[s_cam_band].valid);
    for (int h = 0; h < BG_HIST; ++h) {
        s_ly_hist[h] = want && s_bgh_ok[h] && s_bg_ok && s_bgh_gen[h] == s_bg_gen && s_bgh_x[h] == s_bg_x;
        if (s_ly_hist[h]) ly_fill(s_ly_h[h], s_ly_nbehind ? s_ly_ho[h] : NULL, s_bgh[h], s_bgoph[h]);
    }
    s_ly_ok = true;
}

/* One layer clipped to picture rows cy0..cy1-1; -1 once max is exceeded. */
static int ly_put(CycLayer *L, int n, int max, const uint32_t *px, int w, int h, int stride, unsigned slot,
                  uint64_t ver, double x, double y, int k, int cy0, int cy1, int ow, int oh)
{
    if (n < 0) return n;
    if (cy0 < 0) cy0 = 0;
    if (cy1 > oh) cy1 = oh;
    if (cy1 <= cy0 || w <= 0 || h <= 0) return n;
    if (n >= max) return -1;
    L[n] = (CycLayer){ .pixels = px, .width = w, .height = h, .stride = stride, .slot = slot, .version = ver,
                       .x = (float)x, .y = (float)y, .scale = (float)k,
                       .clip_x = 0, .clip_y = cy0, .clip_w = ow, .clip_h = cy1 - cy0 };
    return n + 1;
}

static int ly_background(CycLayer *L, int n, int max, bool opaque, int k, Crop c, int ow, int oh)
{
    double p = s_phase;
    bool vscroll = smooth_rate() && s_vscroll_age < VSCROLL_HOLD;
    int clean0 = c.top + (vscroll ? VSCROLL_EDGE : 0), clean1 = NES_H - 1 - c.bottom - (vscroll ? VSCROLL_EDGE : 0);
    for (int r = 0; r < s_ly_nrun; ++r) {
        const LyRun *R = &s_ly_run[r];
        int b = R->b;
        double off = (smooth_rate() ? band_offset(b, p) : 0) + shake_off(b);
        double offy = smooth_rate() && b >= 0 ? band_offset_y(b, p) : 0;
        /* whole picture pixels, rounded as draw_smooth rounds them (lround):
         * a half-pixel position is otherwise rounded the other way by the
         * graphics card (the self-check's 1-pixel differences) */
        double X = -c.left * k + (double)lround(off * k), Y0 = -c.top * k + (double)lround(offy * k);
        int ya = (R->y0 - c.top) * k, yb = (R->y1 + 1 - c.top) * k;
        n = ly_put(L, n, max, opaque ? s_ly_bgo : s_ly_bg, NES_W, NES_H, NES_W, opaque ? LY_SLOT_BGO : LY_SLOT_BG,
                   s_ly_bgver, X, Y0, k, ya, yb, ow, oh);
        /* Rows the main layer does not show as draw_smooth does: a line
         * outside the band is the band's edge line repeated (draw_smooth
         * clamps), and the camera band's hidden lines come from the history
         * frames. Row by row with draw_smooth's own rules, merged into one
         * layer per (source, shift); a repeated line is a layer per line.
         * (Dec 3: the edge was left to the main layer - the game's garbage
         * band showed at the top during Bubble Man's falls.) */
        int koy = (int)lround(offy * k);
        bool edge = (koy || vscroll) && b >= 0 && b == s_cam_band;
        int bs = b >= 0 ? s_band[b].start : 0, be = b >= 0 ? (b + 1 < s_nband ? s_band[b + 1].start : NES_H) - 1 : NES_H - 1;
        int seg_src = -1, seg_y0 = 0;
        long seg_d = 0;
        for (int y = ya; y <= yb; ++y) {
            int src = -1;
            long d = 0;
            if (y < yb) {
                int yraw = floordiv(c.top * k + y - koy, k), yn = yraw;
                if (b >= 0) yn = clampi(yn, bs, be);
                yn = clampi(yn, 0, NES_H - 1);
                int sid = 0, row = yn;
                if (edge && (yn < clean0 || yn > clean1)) {
                    int h;
                    for (h = 0; h < BG_HIST; ++h) {
                        if (!s_ly_hist[h]) continue;
                        long yh = s_bg_y + yn - s_bgh_y[h];
                        if (yh >= clean0 && yh <= clean1) { sid = h + 1; row = (int)yh; break; }
                    }
                    if (h == BG_HIST) row = clampi(yn, c.top, NES_H - 1 - c.bottom);
                }
                if (sid || row != yraw) { src = sid; d = row - yraw; }
            }
            if (seg_src >= 0 && (src != seg_src || d != seg_d || (seg_src == 0 && y - seg_y0 >= k) || y == yb)) {
                const uint32_t *px = seg_src == 0 ? (opaque ? s_ly_bgo : s_ly_bg)
                                                  : (opaque ? s_ly_ho[seg_src - 1] : s_ly_h[seg_src - 1]);
                unsigned sl = seg_src == 0 ? (opaque ? LY_SLOT_BGO : LY_SLOT_BG)
                                           : (unsigned)((opaque ? LY_SLOT_HO : LY_SLOT_H) + seg_src - 1);
                n = ly_put(L, n, max, px, NES_W, NES_H, NES_W, sl, seg_src == 0 ? s_ly_bgver : s_ly_ver,
                           X, Y0 - (double)seg_d * k, k, seg_y0, y, ow, oh);
                seg_src = -1;
            }
            if (src >= 0 && seg_src < 0) { seg_src = src; seg_d = d; seg_y0 = y; }
        }
    }
    return n;
}

static int ly_sprites(CycLayer *L, int n, int max, int j, int k, Crop c, int ow, int oh)
{
    int g = s_ly_order[j];
    const LyGroup *G = &s_ly_g[g];
    double gx = 0, gy = 0;
    sprite_glide_offset(G->rep, s_phase, &gx, &gy);
    return ly_put(L, n, max, s_ly_spr[g] + G->y0 * LY_SPR_W + G->x0, G->x1 - G->x0, G->y1 - G->y0, LY_SPR_W,
                  (unsigned)(LY_SLOT_SPR + g), s_ly_ver, (double)((G->x0 - c.left) * k + lround(gx * k)),
                  (double)((G->y0 - c.top) * k + lround(gy * k)), k, 0, oh, ow, oh);
}

/* This picture's layers (at s_phase), back to front; 0: use present(). */
static int ly_layers(CycLayer *L, int max, int *pw, int *ph)
{
    int k = s_scale;
    Crop c = s_crop;
    int ow = (NES_W - c.left - c.right) * k, oh = (NES_H - c.top - c.bottom) * k;
    if (ow <= 0 || oh <= 0) return 0;
    *pw = ow;
    *ph = oh;
    if (!s_ly_smooth)
        return ly_put(L, 0, max, s_ly_pic + c.top * NES_W + c.left, NES_W - c.left - c.right, NES_H - c.top - c.bottom,
                      NES_W, LY_SLOT_PIC, s_ly_ver, 0, 0, k, 0, oh, ow, oh);
    const uint32_t *bgnow = fade_background();             /* crossfade: this picture's mix */
    if (bgnow != s_ly_bgsrc || bgnow == s_bgmix) {
        ly_fill(s_ly_bg, s_ly_nbehind ? s_ly_bgo : NULL, bgnow, s_bgop);
        s_ly_bgsrc = bgnow;
        s_ly_bgver = ++s_ly_fadever;
    }
    int n = ly_background(L, 0, max, false, k, c, ow, oh);
    if (s_ly_nbehind) {
        for (int j = 0; j < s_ly_nbehind; ++j) n = ly_sprites(L, n, max, j, k, c, ow, oh);
        n = ly_background(L, n, max, true, k, c, ow, oh);
    }
    for (int j = s_ly_nbehind; j < s_ly_ng; ++j) n = ly_sprites(L, n, max, j, k, c, ow, oh);
    return n < 0 ? 0 : n;
}

/* ---- the layers' self-check (MM2_LAYER_CHECK=1) ---- */
static uint32_t s_ck_gpu[NES_W * SCALE_MAX * NES_H * SCALE_MAX];
static int s_ck_on = -1, s_ck_dumps;

static void ppm_write(const char *name, const uint32_t *px, int w, int h)
{
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) { uint8_t b[3] = { px[i] >> 16, px[i] >> 8, px[i] }; fwrite(b, 1, 3, f); }
    fclose(f);
}

/* The layers as the graphics card draws them (nearest: a picture pixel shows
 * the layer pixel under its centre). */
static void ly_compose_cpu(const CycLayer *L, int n, uint32_t *out, int ow, int oh)
{
    for (size_t i = 0; i < (size_t)ow * (size_t)oh; ++i) out[i] = 0xFF000000u;
    for (int i = 0; i < n; ++i) {
        const CycLayer *l = &L[i];
        int x0 = 0, y0 = 0, x1 = ow, y1 = oh;
        if (l->clip_w > 0 && l->clip_h > 0) { x0 = l->clip_x; y0 = l->clip_y; x1 = x0 + l->clip_w; y1 = y0 + l->clip_h; }
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > ow) x1 = ow;
        if (y1 > oh) y1 = oh;
        double s = l->scale > 0 ? l->scale : 1;
        for (int y = y0; y < y1; ++y) {
            int ty = (int)floor((y + 0.5 - l->y) / s);
            if (ty < 0 || ty >= l->height) continue;
            const uint32_t *row = l->pixels + (size_t)ty * (size_t)l->stride;
            for (int x = x0; x < x1; ++x) {
                int tx = (int)floor((x + 0.5 - l->x) / s);
                if (tx < 0 || tx >= l->width) continue;
                uint32_t v = row[tx];
                if (v >> 24) out[(size_t)y * (size_t)ow + (size_t)x] = v;
            }
        }
    }
}

static void ly_check(const CycLayer *L, int n, int ow, int oh)
{
    draw_smooth(s_big, ow, oh, s_scale, s_crop);
    s_big_drawn = true;
    ly_compose_cpu(L, n, s_ck_gpu, ow, oh);
    long bad = 0, first = -1;
    for (size_t i = 0; i < (size_t)ow * (size_t)oh; ++i)
        if ((s_big[i] & 0xFFFFFFu) != (s_ck_gpu[i] & 0xFFFFFFu)) { if (first < 0) first = (long)i; ++bad; }
    int nh = 0;
    for (int h = 0; h < BG_HIST; ++h) nh += s_ly_hist[h];
    fprintf(stderr, "[mm2 layers] check frame %ld phase %.2f: %ld of %ld pixels differ (layers %d, groups %d, behind %d, runs %d,"
            " vscroll %d, history %d, offy %.2f)",
            s_frame, s_phase, bad, (long)ow * oh, n, s_ly_ng, s_ly_nbehind, s_ly_nrun,
            s_vscroll_age < VSCROLL_HOLD, nh, s_cam_band >= 0 ? band_offset_y(s_cam_band, s_phase) : 0.0);
    if (bad) fprintf(stderr, " first at (%ld,%ld)", first % ow, first / ow);
    fputc('\n', stderr);
    if (s_perf) fprintf(s_perf, "LAYERCHECK frame %ld phase %.2f bad %ld layers %d groups %d behind %d\n",
                        s_frame, s_phase, bad, n, s_ly_ng, s_ly_nbehind);
    if (bad && s_ck_dumps < 12) {
        char name[64];
        snprintf(name, sizeof name, "mm2layer-%d-cpu.ppm", s_ck_dumps); ppm_write(name, s_big, ow, oh);
        snprintf(name, sizeof name, "mm2layer-%d-gpu.ppm", s_ck_dumps); ppm_write(name, s_ck_gpu, ow, oh);
        ++s_ck_dumps;
    }
}

/* ---- still softening (config StillSoften, menu Picture -> Still softening) ----
 * From Final Fantasy Mystic Quest, Ninja Gaiden 1/2 and Double Dragon II
 * (~/Projects/EasyOnTheEyes_StillSoften.txt). On an LED the picture looks a
 * little soft while it scrolls (the eye follows the motion while each picture
 * is held) and razor sharp the moment it stops: a small flash at every start
 * and stop. So the standing picture gets a very light blur (the engine's
 * layer_soften: 3x3, 1-2-1), which fades out as the SHOWN (eased) camera picks
 * up speed and comes back as it slows. At most a twelfth of the strength a
 * frame (STILL_FADE); in-between pictures go from last frame's value to this one's.
 * Mega Man's walk is 1.375 px a frame (1.06-1.17 through lag frames), so at
 * 1 px a frame the blur is gone and it stays gone for the whole walk.
 * There is no status bar band: the energy bars are sprites on the playfield
 * and soften with it. Not the same as SoftenMenus (a fixed blur of the
 * continue screen's grid). Only with 120-240 pictures on the GPU layers; the
 * 60 Hz TV mode doesn't need it (a plasma/CRT is as sharp moving as still).
 * Env MM2_STILL_SOFT=0..100 or --still-soft N: for one run. */
static const double STILL_SPEED = 1.0;            /* px a frame of camera at which the blur is gone */
/* Mega Man 2 has long slow scrolls (0.46 px a frame up/down, 0.4 and 0.75
 * sideways): their eased speed wobbles by an eighth of a pixel (0.38, 0.50,
 * 0.38 ...), and the blur pulsed with it. So once settled, the blur stays
 * until the speed asks for a change of more than a fifth of the strength (or
 * for none / all of it), then goes all the way there. On 370,750 recorded
 * frames: turns up/down while the camera moves 5711 -> 281; starts and stops
 * as before. */
static const double STILL_HOLD = 0.2;
/* Stronger and slower than Ninja Gaiden (40 %, 6 frames), measured on the
 * user's slow-motion video of her LED monitor in Wood Man's stage (Dec 23,
 * notes.txt): fine dots on black get DARKER while they move (dark trees 12 %,
 * grass 8, trunks 6, light trees 4, ground 3), lagging the camera by about
 * 6 frames. The plain blur darkens the still picture in the same places:
 * 55 % fits the moving picture best (40 %: the dark trees still jump 5 %),
 * and 12 frames follows the lag better than 6. */
static const double STILL_FADE = 12.0;
static bool s_still_moving;

static void still_frame(void)
{
    s_still_prev = s_still_cur;
    double strength = s_still / 100.0, target = 0;
    if (strength > 0 && s_present_rate > 60) {
        double sp = 0;
        if (s_cam_band >= 0) {
            if (s_bm[s_cam_band].valid)  sp = fabs(s_bm[s_cam_band].v);
            if (s_bmy[s_cam_band].valid) sp = fmax(sp, fabs(s_bmy[s_cam_band].v));
        }
        target = strength * (1.0 - fmin(1.0, sp / STILL_SPEED));
    }
    double lim = strength > 0 ? strength / STILL_FADE : 1.0, d = target - s_still_cur;
    if (fabs(d) > STILL_HOLD * strength || target <= 0 || target > 0.98 * strength) s_still_moving = true;
    if (!s_still_moving) return;
    if (fabs(d) <= lim) { s_still_cur = target; s_still_moving = false; }
    else s_still_cur += d > 0 ? lim : -lim;
}

static long s_ly_prep_seen = -1;
static int present_layers(void *ctx, CycLayer *layers, int max, int *width, int *height)
{
    (void)ctx;
    if (s_plain) return 0;
    if (s_prepared != s_frame) prepare();
    if (s_prepared != s_frame) return 0;
    if (s_ly_built != s_prep_count || s_ly_prep_seen != s_frame) {
        double t0 = s_perf ? now_ms() : 0;
        ly_build();
        s_ly_built = s_prep_count;
        s_ly_prep_seen = s_frame;
        if (s_perf) { double d = now_ms() - t0; s_pf_lyb += d; if (d > s_pf_lyb_max) s_pf_lyb_max = d; ++s_pf_lyn; }
    }
    int n = s_ly_ok ? ly_layers(layers, max, width, height) : 0;
    ++s_pf_ly[n > 0 ? 0 : 1];
    s_extras.layer_soften = n > 0 && s_present_rate > 60   /* this picture's still softening */
                          ? (float)(s_still_prev + (s_still_cur - s_still_prev) * s_phase) : 0.0f;
    if (n > 0 && s_ly_smooth && (s_frame % 60 == 0 || (s_vscroll_age < VSCROLL_HOLD && s_frame % 4 == 0))) {   /* and during vertical scrolls */
        if (s_ck_on < 0) { const char *e = getenv("MM2_LAYER_CHECK"); s_ck_on = e && e[0] == '1'; }
        if (s_ck_on) ly_check(layers, n, *width, *height);
    }
    return n;
}

static void write_scroll(long f)
{
    int bands = 0;
    char buf[MAX_BANDS * 20 + 16];
    size_t len = 0;
    buf[0] = 0;
    for (int y = 0; y < NES_H; ++y) {
        bool on = cyc_render_line_mask(y) & 0x08;
        bool start;
        if (y == 0) start = true;
        else if (on) start = !continues(y);
        else start = (cyc_render_line_mask(y - 1) & 0x08) != 0;   /* off after on */
        if (!start) continue;
        if (bands++ >= MAX_BANDS) continue;
        if (on)
            len += (size_t)snprintf(buf + len, sizeof buf - len, " %d:%d,%d", y,
                                    cyc_render_line_scroll_x(y), cyc_render_line_scroll_y(y));
        else
            len += (size_t)snprintf(buf + len, sizeof buf - len, " %d:off", y);
    }
    const uint8_t *oam = cyc_render_oam();
    int n = 0;
    for (int i = 0; i < 64; ++i) n += oam[i * 4] < 0xEF;
    int lines, bad = sprite_check(&lines);
    char steps[MAX_PF_BANDS * 5 + 8] = "";
    size_t sl = 0;
    for (int b = 0; b < s_nband; ++b) sl += (size_t)snprintf(steps + sl, sizeof steps - sl, "%s%d", b ? "," : "", s_band_dx[b]);
    fprintf(s_scroll_log, "%6ld  %2d  %2d  %2d %s  check %d/%d  steps %s  cam %d  glide %d\n", f, n, busiest_line(), bands, buf,
            bad, lines, sl ? steps : "-", s_cam_dx, s_gliding);
}

static void write_ppu(long f)
{
    fprintf(s_ppu_log, "%ld pal ", f);
    for (int i = 0; i < 32; ++i) fprintf(s_ppu_log, "%02x", cyc_render_palette(i));
    fprintf(s_ppu_log, " chr");
    for (int k = 0; k < 8; ++k) {
        uint32_t h = 2166136261u;                       /* FNV-1a */
        for (int i = 0; i < 1024; ++i) h = (h ^ cyc_render_chr((uint16_t)(k * 1024 + i))) * 16777619u;
        fprintf(s_ppu_log, " %08x", (unsigned)h);
    }
    fprintf(s_ppu_log, " lines");
    for (int y = 0; y < NES_H; ++y) {
        uint16_t bg = cyc_render_line_bg_table(y), sp = cyc_render_line_sprite_table(y);
        bool tall = cyc_render_line_sprite16(y);
        uint8_t m = cyc_render_line_mask(y);
        if (y > 0 && bg == cyc_render_line_bg_table(y - 1) && sp == cyc_render_line_sprite_table(y - 1)
            && tall == cyc_render_line_sprite16(y - 1) && m == cyc_render_line_mask(y - 1))
            continue;
        fprintf(s_ppu_log, " %d:%c%c%c%02x", y, bg ? 'B' : 'b', sp ? 'S' : 's', tall ? 'T' : 't', m);
    }
    fputc('\n', s_ppu_log);
}

static bool parse_crop(const char *v, Crop *out)
{
    int t, b, l, r;
    char tail;
    if (!v || sscanf(v, "%d,%d,%d,%d%c", &t, &b, &l, &r, &tail) != 4) return false;
    if (t < 0 || b < 0 || l < 0 || r < 0 || t > CROP_MAX || b > CROP_MAX || l > CROP_MAX || r > CROP_MAX)
        return false;
    out->top = t; out->bottom = b; out->left = l; out->right = r;
    return true;
}

static void load_setting(void *ctx, const char *key, const char *value)
{
    (void)ctx;
    int v = atoi(value);
    if      (!strcmp(key, "OverscanTop"))    s_crop_saved.top = clampi(v, 0, CROP_MAX);
    else if (!strcmp(key, "OverscanBottom")) s_crop_saved.bottom = clampi(v, 0, CROP_MAX);
    else if (!strcmp(key, "OverscanLeft"))   s_crop_saved.left = clampi(v, 0, CROP_MAX);
    else if (!strcmp(key, "OverscanRight"))  s_crop_saved.right = clampi(v, 0, CROP_MAX);
    else if (!strcmp(key, "NoSpriteLimit"))  s_unlimit = s_unlimit_saved = v != 0;
    else if (!strcmp(key, "SpriteOrder"))    s_order = s_order_saved = clampi(v, 0, 1);
    else if (!strcmp(key, "PresentScale"))   s_scale = s_scale_saved = clampi(v, 1, SCALE_MAX);
    else if (!strcmp(key, "PresentRate"))    s_present_rate = s_rate_saved = clampi(v, 0, 1000);
    else if (!strcmp(key, "ScreenType"))     s_screen = s_screen_saved = clampi(v, 0, SCREEN_MODES - 1);
    else if (!strcmp(key, "Even60"))         s_even60 = s_even60_saved = v != 0;
    else if (!strcmp(key, "CharGlide"))      s_glide = s_glide_saved = clampi(v, 0, 1);
    else if (!strcmp(key, "SteadyShots"))    s_shots = s_shots_saved = clampi(v, 0, 1);
    else if (!strcmp(key, "EmuThread"))      s_thread = s_thread_saved = clampi(v, 0, 1);
    else if (!strcmp(key, "ScreenShake"))    s_shake = s_shake_saved = clampi(v, 0, 1);
    else if (!strcmp(key, "CameraEasing"))   s_ease = s_ease_saved = clampi(v, 0, 1);
    else if (!strcmp(key, "FlashSoften"))    s_flash = s_flash_saved = clampi(v, 0, FLASH_MODES - 1);
    else if (!strcmp(key, "ColourFade"))     s_cfade = s_cfade_saved = clampi(v, 0, 1);
    else if (!strcmp(key, "FlowingColours")) s_flow = s_flow_saved = clampi(v, 0, FLOW_MODES - 1);
    else if (!strcmp(key, "SoftenMenus"))    s_soften = s_soften_saved = clampi(v, 0, SOFTEN_MODES - 1);
    else if (!strcmp(key, "NoSlowdown"))     s_noslow = v != 0;
    else if (!strcmp(key, "StillSoften"))    s_still = s_still_saved = clampi(v, 0, 100);
    s_crop = s_crop_saved;
}

static void save_settings(void *ctx, FILE *f)
{
    (void)ctx;
    fprintf(f, "OverscanTop = %d\n", s_crop_saved.top);
    fprintf(f, "OverscanBottom = %d\n", s_crop_saved.bottom);
    fprintf(f, "OverscanLeft = %d\n", s_crop_saved.left);
    fprintf(f, "OverscanRight = %d\n", s_crop_saved.right);
    fprintf(f, "NoSpriteLimit = %d\n", s_unlimit_saved);
    fprintf(f, "SpriteOrder = %d\n", s_order_saved);
    fprintf(f, "PresentScale = %d\n", s_scale_saved);
    fprintf(f, "PresentRate = %d\n", s_rate_saved);
    fprintf(f, "CharGlide = %d\n", s_glide_saved);
    fprintf(f, "SteadyShots = %d\n", s_shots_saved);
    fprintf(f, "EmuThread = %d\n", s_thread_saved);
    fprintf(f, "ScreenShake = %d\n", s_shake_saved);
    fprintf(f, "CameraEasing = %d\n", s_ease_saved);
    fprintf(f, "FlashSoften = %d\n", s_flash_saved);
    fprintf(f, "ColourFade = %d\n", s_cfade_saved);
    fprintf(f, "FlowingColours = %d\n", s_flow_saved);
    fprintf(f, "SoftenMenus = %d\n", s_soften_saved);
    fprintf(f, "StillSoften = %d\n", s_still_saved);
    fprintf(f, "NoSlowdown = %d\n", s_noslow > 0);
    fprintf(f, "ScreenType = %d\n", s_screen_saved);
    fprintf(f, "Even60 = %d\n", s_even60_saved);
}

static void power_on(void *ctx)
{
    (void)ctx;
    {
        static int told;
        const char *e = getenv("MM2_STILL_SOFT");
        if (!told && e && *e) s_still = clampi(atoi(e), 0, 100);   /* this run only; config keeps its own */
        if (!told++) fprintf(stderr, "[mm2] still softening %d%%%s\n", s_still,
                             !s_still ? " (off)" : s_present_rate > 60 ? "" : " (off: needs 120-240 pictures a second)");
    }
    s_frame = 0;
    s_prepared = -1;
    smooth_reset();
    if (s_scroll_log) { fprintf(s_scroll_log, "# power on\n"); fflush(s_scroll_log); }
}

static void state_loaded(void *ctx)
{
    (void)ctx;
    s_prepared = -1;
    smooth_reset();
    if (s_scroll_log) { fprintf(s_scroll_log, "# state loaded at frame %ld\n", s_frame); fflush(s_scroll_log); }
}

static void frame_end(void *ctx)
{
    (void)ctx;
    long f = s_frame++;
    s_phase = 0;
    s_extras.present_rate = (unsigned)s_present_rate;
    if (s_noslow >= 0) {   /* every frame: a loaded save state brings its own value */
        unsigned want = s_noslow ? NOSLOW_LINES : 0;
        if (cyc_extra_scanlines() != want) cyc_set_extra_scanlines(want);
    }
    bands_frame();
    still_frame();
    glide_frame(s_nband > 0, s_cam_dx, s_cam_dy);
    {   /* lag frames (s_lag_mode) */
        static uint8_t prev_oam[256];
        static int age = 999;
        const uint8_t *oam = cyc_render_oam();
        bool same = memcmp(oam, prev_oam, sizeof(prev_oam)) == 0;
        memcpy(prev_oam, oam, sizeof(prev_oam));
        bool was = s_cam_band >= 0 && s_bm[s_cam_band].valid && s_bm[s_cam_band].hist[EASE_MAX - 2] != 0;
        bool lag = same && s_nband > 0 && s_cam_dx == 0 && s_cam_dy == 0 && was;
        s_pf_lag += lag;
        age = lag ? 0 : age < 999 ? age + 1 : 999;
        s_lag_mode = age < LAG_HOLD;
    }
    if (s_nband > 0 && s_cam_band >= 0 && !s_band_jump[s_cam_band]) { s_cum_x += s_cam_dx; s_cum_y += s_cam_dy; }
    else ++s_cum_gen;
    s_vscroll_age = s_cam_dy ? 0 : s_vscroll_age < 99 ? s_vscroll_age + 1 : 99;
    static bool capture_on;
    if (!capture_on) {
        cyc_render_capture_background(true);   /* whole from the next frame */
        capture_on = true;
    }
    if (s_scroll_log) { write_scroll(f); fflush(s_scroll_log); }
    s_extras.present_from_snapshot = s_thread && s_present_rate > 60;
    if (s_present_rate > 60) prepare();   /* now, while the machine is idle: in-between
                                             pictures may be drawn while the next frame runs */
    if (s_ppu_log) write_ppu(f);
    if (s_oam_log) {
        const uint8_t *oam = cyc_render_oam();
        fprintf(s_oam_log, "%ld", f);
        for (int i = 0; i < 64; ++i)
            fprintf(s_oam_log, " %02x%02x%02x%02x", oam[i * 4], oam[i * 4 + 1], oam[i * 4 + 2], oam[i * 4 + 3]);
        fputc('\n', s_oam_log);
    }
}

/* ---- options ---- */
static const CycHostOption s_options[] = {
    { "--scroll-log", true, "FILE: the screen's scroll bands and sprite counts every frame" },
    { "--oam-log",    true, "FILE: the frame's 64 sprite entries (Y tile attr X, hex) every frame" },
    { "--ppu-log",    true, "FILE: palette, CHR window checksums and per-line PPU changes every frame" },
    { "--overscan",        true, "T,B,L,R: crop this many pixels for this run" },
    { "--no-sprite-limit", true, "0|1: draw every sprite (no flicker) for this run" },
    { "--sprite-order",    true, "0|1: overlaps in the game's order / lower on screen in front" },
    { "--present-scale",   true, "K: picture scale 1-6 (default 4)" },
    { "--present-rate",    true, "N: pictures per second, e.g. 120 or 180 (0: one per frame)" },
    { "--screen-shake",    true, "0|1: hold the screen steady when the game shakes it / shake as the game" },
    { "--emu-thread",      true, "0|1: next frame on a second core during in-between pictures" },
    { "--char-glide",      true, "0|1: characters glide between frames (with --present-rate)" },
    { "--steady-shots",    true, "0|1: shots the game blinks are drawn every frame (with --char-glide)" },
    { "--camera-easing",   true, "0|1: Quick / Gentle starts and stops of the scenery" },
    { "--no-slowdown",     true, "0|1: more time per frame for the game's code, so it skips no frames" },
    { "--still-soft",      true, "N: still softening in percent for this run (default 55, 0 off)" },
    { "--plain",           true, "0|1: 1 shows the engine's own picture (no crop, no redraw), for comparing" },
};

static bool parse_int(const char *value, int lo, int hi, int *out)
{
    char *end;
    long v = strtol(value, &end, 10);
    if (!*value || *end || v < lo || v > hi) return false;
    *out = (int)v;
    return true;
}

static bool option(void *ctx, const char *name, const char *value)
{
    (void)ctx;
    if (!strcmp(name, "--overscan"))        return parse_crop(value, &s_crop);
    if (!strcmp(name, "--no-sprite-limit")) return parse_int(value, 0, 1, &s_unlimit);
    if (!strcmp(name, "--sprite-order"))    return parse_int(value, 0, 1, &s_order);
    if (!strcmp(name, "--present-rate")) {
        if (!parse_int(value, 0, 1000, &s_present_rate)) return false;
        s_extras.present_rate = (unsigned)s_present_rate;
        return true;
    }
    if (!strcmp(name, "--screen-shake"))    return parse_int(value, 0, 1, &s_shake);
    if (!strcmp(name, "--emu-thread"))      return parse_int(value, 0, 1, &s_thread);
    if (!strcmp(name, "--char-glide"))      return parse_int(value, 0, 1, &s_glide);
    if (!strcmp(name, "--steady-shots"))    return parse_int(value, 0, 1, &s_shots);
    if (!strcmp(name, "--camera-easing"))   return parse_int(value, 0, 1, &s_ease);
    if (!strcmp(name, "--no-slowdown"))     return parse_int(value, 0, 1, &s_noslow);
    if (!strcmp(name, "--still-soft"))      return parse_int(value, 0, 100, &s_still);
    if (!strcmp(name, "--plain"))           return parse_int(value, 0, 1, &s_plain);
    if (!strcmp(name, "--present-scale"))   return parse_int(value, 1, SCALE_MAX, &s_scale);
    FILE **fp = !strcmp(name, "--scroll-log") ? &s_scroll_log
              : !strcmp(name, "--oam-log")    ? &s_oam_log
              : !strcmp(name, "--ppu-log")    ? &s_ppu_log : NULL;
    if (!fp) return false;
    if (*fp) fclose(*fp);
    *fp = fopen(value, "w");
    if (!*fp) { perror(value); return false; }
    if (fp == &s_scroll_log)
        fprintf(*fp, "# frame  sprites  busiestLine  bands  line:scrollX,scrollY ... (line:off = background off)\n");
    else if (fp == &s_ppu_log)
        fprintf(*fp, "# frame pal <32 bytes> chr <8 x 1KB checksums> lines <y:[Bb][Ss][Tt]mask> (B/S = $1000 table, T = 8x16)\n");
    return true;
}

/* ---- the in-game menu (recomp-ui runtime menu) ----
 * A change applies at once and is saved to config.ini [Game]. */
#ifdef CYC_WITH_RECOMP_UI
#include "recomp_runtime_ui.h"

static const char *const RATE_CHOICES[] = { "60 (off)", "120", "180", "240" };
static const int RATE_VALUES[] = { 0, 120, 180, 240 };
static const char *const ORDER_CHOICES[] = { "Game's order", "Lower on screen in front" };
static const char *const EASE_CHOICES[] = { "Quick", "Gentle" };
static const char *const FLASH_CHOICES[] = { "As the game", "Soft", "Steady glow", "No flash" };
static const char *const CFADE_CHOICES[] = { "As the game", "Smooth" };
static const char *const FLOW_CHOICES[] = { "As the game", "Calm", "Still" };
static const char *const SOFTEN_CHOICES[] = { "Off", "Light", "Strong" };
static const char *const STILL_CHOICES[] = { "Off", "Light (40%)", "Medium (55%)", "Strong (70%)" };
static const int STILL_VALUES[] = { 0, 40, 55, 70 };
static const char *const SCREEN_CHOICES[] = { "High-refresh monitor (240)", "60 Hz TV (plasma, CRT)" };
static const char *const CROP_CHOICES[] = { "Off", "Standard", "More", "Custom (config.ini)" };
static const Crop CROP_PRESETS[] = { { 0, 0, 0, 0 }, { 8, 8, 8, 8 }, { 12, 12, 12, 12 } };

static const RecompRuntimeUiItem s_menu[] = {
    { "mm2.screen", "Smooth motion", "Screen",
      "What you play on. High-refresh monitor: 240 pictures a second, VSync off - for an LCD/LED/OLED "
      "monitor of 120 Hz or more with FreeSync or G-Sync. 60 Hz TV: for a plasma TV, a CRT or any 60 Hz "
      "screen - the NES's own 60 frames, VSync on, whole-pixel scaling. Sets the rows below and Graphics; "
      "change them one by one afterwards if you like.",
      RECOMP_RUNTIME_UI_CHOICE, 0, SCREEN_MODES - 1, 1, SCREEN_CHOICES, SCREEN_MODES, NULL },
    { "mm2.even60", "Smooth motion", "Even scrolling at 60",
      "At 60 pictures a second (60 Hz TV, plasma, CRT): the scenery moves at an even speed and the "
      "characters glide, in quarter-pixel steps, instead of the NES's uneven 1 and 2 pixel jumps "
      "that look like stutter on a sharp screen. Off: exactly as the NES moved them.",
      RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
    { "mm2.rate", "Smooth motion", "Pictures per second",
      "Extra pictures between the NES's 60 frames: the scenery and "
      "the characters glide a fraction of a pixel in each. 240 or 180 suit a 240 Hz FreeSync/G-Sync monitor.",
      RECOMP_RUNTIME_UI_CHOICE, 0, 3, 1, RATE_CHOICES, 4, RATE_VALUES },
    { "mm2.ease", "Smooth motion", "Camera easing",
      "How the scenery starts and stops. Quick: at full speed at once, like the game. "
      "Gentle: speeds up and slows down over 8 frames (Mega Man's walking rhythm), so walks are perfectly even "
      "and starts, stops and the skid are smooth on fine patterns.",
      RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, EASE_CHOICES, 2, NULL },
    { "mm2.glide", "Smooth motion", "Character glide",
      "With 120/180/240 pictures per second, Mega Man and the enemies glide between the game's positions "
      "instead of hopping. Off: they stay where the game put them on screen.",
      RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
    { "mm2.shots", "Smooth motion", "Steady shots",
      "For small sprites a game shows only every other frame (Contra's shots). Off until Mega Man 2 "
      "is measured. On: such a sprite missing for a frame is drawn where it would be. Needs Character glide.",
      RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
    { "mm2.thread", "Smooth motion", "Second core",
      "Runs the next NES frame on a second CPU core while the in-between pictures are shown, so they "
      "are evenly spaced and none are skipped. Off: one core (pictures can only come after each frame).",
      RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
    { "mm2.noslow", "Smooth motion", "No slowdown",
      "The NES slows down when a lot is on screen (Wood Man's birds, Bubble Man's shrimp). On: the game "
      "gets more time for each frame, so those spots run at full speed - and are a little harder. "
      "Off: as on the NES.",
      RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
    { "mm2.flash", "Picture", "Screen flashes",
      "The whole-screen white flashes (a Wily boss exploding, the castle map, choosing a stage, the last fights). "
      "Steady glow: a gentle constant brightening instead of blinking. Soft: the flashes at a third. "
      "No flash: none. Only the backdrop changes, never Mega Man, the enemies or the scenery.",
      RECOMP_RUNTIME_UI_CHOICE, 0, FLASH_MODES - 1, 1, FLASH_CHOICES, FLASH_MODES, NULL },
    { "mm2.flow", "Picture", "Waterfalls",
      "Waterfalls (Bubble Man) cycle bright white through their colours. "
      "Calm: they keep flowing in soft, close colours, without the bright white. "
      "Still: the same soft colours, held still. Only the water changes, nothing else on the screen.",
      RECOMP_RUNTIME_UI_CHOICE, 0, FLOW_MODES - 1, 1, FLOW_CHOICES, FLOW_MODES, NULL },
    { "mm2.still", "Picture", "Still softening",
      "For LED/LCD monitors: when the screen is still, the picture is softened very slightly; it fades "
      "out as the camera moves and back in as it stops, so starting and stopping no longer flips "
      "the picture from soft (moving) to razor sharp (still). Needs 120-240 pictures a second "
      "and Linear filter off.",
      RECOMP_RUNTIME_UI_CHOICE, 0, 3, 1, STILL_CHOICES, 4, STILL_VALUES },
    { "mm2.soften", "Picture", "Soften menu screens",
      "The continue screen is a grid of tiles with thin dark lines that can seem "
      "to flash. Light: each pixel is blended a little with its neighbours, so the grid is calm. "
      "Strong: more. Only that screen; the stages have Still softening.",
      RECOMP_RUNTIME_UI_CHOICE, 0, SOFTEN_MODES - 1, 1, SOFTEN_CHOICES, SOFTEN_MODES, NULL },
    { "mm2.cfade", "Smooth motion", "Colour cycling",
      "Colours the game cycles (water, clouds) change in sudden steps. "
      "Smooth: each step fades into the next. Works together with Picture: Waterfalls. "
      "Needs 120/180/240 pictures per second.",
      RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, CFADE_CHOICES, 2, NULL },
    { "mm2.shake", "Picture", "Screen shake",
      "Some bosses shake the whole screen when they land or are hit. Off: the scenery holds still "
      "(the characters are never shaken by the game). On: as the game.",
      RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
    { "mm2.unlimit", "Picture", "No sprite flicker",
      "Draws every sprite every frame instead of the NES's 8 per line, so Mega Man, the enemies "
      "and the bosses stop flickering.",
      RECOMP_RUNTIME_UI_BOOL, 0, 1, 1, NULL, 0, NULL },
    { "mm2.order", "Picture", "Overlapping sprites",
      "Which sprite is in front where two overlap (with No sprite flicker on).",
      RECOMP_RUNTIME_UI_CHOICE, 0, 1, 1, ORDER_CHOICES, 2, NULL },
    { "mm2.crop", "Picture", "Edge crop",
      "Hides the screen edges where the NES draws scrolling garbage. Standard: 8 pixels.",
      RECOMP_RUNTIME_UI_CHOICE, 0, 3, 1, CROP_CHOICES, 4, NULL },
};

static bool key_is(const RecompRuntimeUiItem *it, const char *k) { return it->key && !strcmp(it->key, k); }

static int crop_preset(void)
{
    for (int i = 0; i < 3; ++i) {
        const Crop *c = &CROP_PRESETS[i];
        if (s_crop.top == c->top && s_crop.bottom == c->bottom && s_crop.left == c->left && s_crop.right == c->right)
            return i;
    }
    return 3;
}

static int menu_get(void *ctx, const RecompRuntimeUiItem *it, int *out)
{
    (void)ctx;
    if (key_is(it, "mm2.unlimit")) *out = s_unlimit;
    else if (key_is(it, "mm2.rate")) {
        *out = 0;
        for (int i = 0; i < 4; ++i) if (RATE_VALUES[i] == s_present_rate) *out = RATE_VALUES[i];
    }
    else if (key_is(it, "mm2.glide")) *out = s_glide;
    else if (key_is(it, "mm2.ease")) *out = s_ease;
    else if (key_is(it, "mm2.shots")) *out = s_shots;
    else if (key_is(it, "mm2.thread")) *out = s_thread;
    else if (key_is(it, "mm2.shake")) *out = s_shake;
    else if (key_is(it, "mm2.flash")) *out = s_flash;
    else if (key_is(it, "mm2.cfade")) *out = s_cfade;
    else if (key_is(it, "mm2.flow")) *out = s_flow;
    else if (key_is(it, "mm2.soften")) *out = s_soften;
    else if (key_is(it, "mm2.noslow")) *out = s_noslow > 0;
    else if (key_is(it, "mm2.still")) {
        *out = 55;                                 /* another value from config.ini shows as Medium */
        for (int i = 0; i < 4; ++i) if (STILL_VALUES[i] == s_still) *out = STILL_VALUES[i];
    }
    else if (key_is(it, "mm2.screen")) *out = s_screen;
    else if (key_is(it, "mm2.even60")) *out = s_even60;
    else if (key_is(it, "mm2.order")) *out = s_order;
    else if (key_is(it, "mm2.crop")) *out = crop_preset();
    else return 0;
    return 1;
}

static int menu_set(void *ctx, const RecompRuntimeUiItem *it, int v)
{
    (void)ctx;
    if (key_is(it, "mm2.unlimit")) { s_unlimit = s_unlimit_saved = v != 0; s_prepared = -1; }
    else if (key_is(it, "mm2.even60")) { s_even60 = s_even60_saved = v != 0; s_prepared = -1; }
    else if (key_is(it, "mm2.screen")) {
        s_screen = s_screen_saved = clampi(v, 0, SCREEN_MODES - 1);
        bool tv = s_screen == SCREEN_TV;
        s_present_rate = s_rate_saved = tv ? 0 : 240;
        s_extras.present_rate = (unsigned)s_present_rate;
        s_prepared = -1;
        if (MM2_HAVE_DISPLAY_SET) cyc_host_display_set(tv ? 1 : 0, tv ? 1 : -1, 0);   /* VSync, integer scale, linear filter */
    }
    else if (key_is(it, "mm2.rate")) {
        s_present_rate = s_rate_saved = clampi(v, 0, 1000);
        s_extras.present_rate = (unsigned)s_present_rate;
        s_prepared = -1;
    }
    else if (key_is(it, "mm2.glide")) s_glide = s_glide_saved = v != 0;
    else if (key_is(it, "mm2.ease")) s_ease = s_ease_saved = clampi(v, 0, 1);
    else if (key_is(it, "mm2.shots")) s_shots = s_shots_saved = v != 0;
    else if (key_is(it, "mm2.thread")) s_thread = s_thread_saved = v != 0;
    else if (key_is(it, "mm2.shake")) { s_shake = s_shake_saved = v != 0; s_prepared = -1; }
    else if (key_is(it, "mm2.flash")) { s_flash = s_flash_saved = clampi(v, 0, FLASH_MODES - 1); s_prepared = -1; }
    else if (key_is(it, "mm2.cfade")) s_cfade = s_cfade_saved = clampi(v, 0, 1);
    else if (key_is(it, "mm2.flow")) { s_flow = s_flow_saved = clampi(v, 0, FLOW_MODES - 1); s_prepared = -1; }
    else if (key_is(it, "mm2.soften")) { s_soften = s_soften_saved = clampi(v, 0, SOFTEN_MODES - 1); s_prepared = -1; }
    else if (key_is(it, "mm2.noslow")) s_noslow = v != 0;   /* from the next frame (frame_end) */
    else if (key_is(it, "mm2.still")) s_still = s_still_saved = clampi(v, 0, 100);
    else if (key_is(it, "mm2.order")) { s_order = s_order_saved = clampi(v, 0, 1); s_prepared = -1; }
    else if (key_is(it, "mm2.crop")) {
        if (v < 0 || v > 2) return 0;              /* Custom: edit config.ini */
        s_crop = s_crop_saved = CROP_PRESETS[v];
    }
    else return 0;
    return 1;
}

static int menu_enabled(void *ctx, const RecompRuntimeUiItem *it)
{
    (void)ctx;
    if (key_is(it, "mm2.order")) return s_unlimit;
    if (key_is(it, "mm2.thread") || key_is(it, "mm2.still")) return s_present_rate > 60;
    if (key_is(it, "mm2.glide") || key_is(it, "mm2.ease")) return smooth_rate();
    if (key_is(it, "mm2.even60")) return s_present_rate <= 60;
    if (key_is(it, "mm2.shots")) return smooth_rate() && s_glide;
    return 1;
}

static const RecompRuntimeUiCallbacks s_menu_callbacks = {
    .get_value = menu_get, .set_value = menu_set, .is_enabled = menu_enabled,
};
#define MM2_MENU_ITEMS     s_menu
#define MM2_MENU_COUNT     (sizeof(s_menu) / sizeof(s_menu[0]))
#define MM2_MENU_CALLBACKS (&s_menu_callbacks)
#else
#define MM2_MENU_ITEMS     NULL
#define MM2_MENU_COUNT     0
#define MM2_MENU_CALLBACKS NULL
#endif

static CycHostExtras s_extras = {
    .present         = present,
    .present_layers  = present_layers,
    .present_phase   = present_phase,
    .load_setting    = load_setting,
    .save_settings   = save_settings,
    .power_on        = power_on,
    .frame_end       = frame_end,
    .options         = s_options,
    .option_count    = sizeof(s_options) / sizeof(s_options[0]),
    .option          = option,
    .state_loaded    = state_loaded,
    .menu_items      = MM2_MENU_ITEMS,
    .menu_item_count = MM2_MENU_COUNT,
    .menu_callbacks  = MM2_MENU_CALLBACKS,
};

const CycHostExtras *cyc_host_extras(void) { return &s_extras; }
