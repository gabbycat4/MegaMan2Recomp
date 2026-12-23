# Mega Man 2: Easy on the Eyes

A native PC port of **Mega Man 2** (NES, USA), built with
[NESRecomp](https://github.com/mstan/nesrecomp). The game's own 6502 code is
recompiled to C and runs natively, cycle-accurate, at the speed of the real
console, with additions the NES could never do, all aimed at a picture that
is smooth and calm to look at:

- **A steady 240 pictures a second.** In-between pictures for high-refresh
  and FreeSync / G-Sync monitors. The CPU builds a few layers once per NES
  frame (background, groups of sprites that move together, the energy bars)
  and the **graphics card** places them for every picture, so motion is
  smooth to a quarter of a NES pixel with plenty of room to spare. 120 and
  180 are there too.
- **Smooth scrolling.** Mega Man walks 1.375 pixels a frame, which the NES
  shows as an uneven 1, 2, 1, 1, 2 step; here the scenery glides at an even
  speed. **Camera easing** (Gentle) lets it speed up and slow down instead of
  jumping from standing still to full speed in one frame.
- **Even scrolling through the game's slowdown.** Where the NES can't keep
  up (Bubble Man's shrimp), it skips a frame now and then and the camera
  stops and jumps. Those skipped frames are recognised and the camera glides
  through them at its average speed.
- **No slowdown (optional).** Turn it on and the crowded spots (Wood Man's
  birds, Bubble Man's shrimp) run at full speed instead of slowing down. Off
  by default, because it changes how the game itself runs.
- **Smooth screen changes.** Climbing a ladder to the next screen, falling
  through Bubble Man's waterfalls or walking through a boss door scrolls
  evenly, and the half-drawn rows the NES leaves at the screen's edge while
  it scrolls are replaced by the clean rows from a moment before.
- **Character glide.** Mega Man, the enemies, their shots and the items
  glide between the game's positions instead of hopping in uneven steps.
- **No sprite flicker.** Every sprite is drawn every frame (the NES can only
  draw 8 per line), so the crowded rooms and bosses don't blink.
- **Gentler flashes.** The white whole-screen flashes (a Wily boss
  exploding, the castle map, choosing a stage) become a soft, steady glow.
- **Calm waterfalls.** Bubble Man's waterfalls cycle a band of bright white
  through their colours; here they flow in soft, close colours, or can be
  held still.
- **Still softening: easy on the eyes on LED/LCD monitors.** On a sharp
  monitor the picture looks a little soft while it scrolls and razor sharp
  the instant it stops, so every start and stop flickers between the two.
  Here the picture is softened very slightly while the camera is still, and
  the softening fades out as the camera speeds up (and back in as it slows).
  See "Still softening" below.
- **A calm continue screen.** The game-over screen's grid of thin dark lines
  (and its slide) is softened so it doesn't flicker.
- An **edge crop** hides the NES's scrolling garbage, an in-game **settings
  menu**, save states with pictures, and a note for your current password in
  the launcher.

Everything above except No slowdown changes only the picture; with that off,
the game itself runs exactly as on a NES, slowdown included. Each feature can be switched off in the menu.

**You need your own ROM.** This repository contains no game data. You must
supply a dump of *Mega Man 2 (USA)*
(SHA-1 `2290d8d839a303219e9327ea1451c5eea430f53d`); the program checks it is
the right one before it runs.

## Download (Linux)

Get the latest version from the
[Releases page](https://github.com/gabbycat4/MegaMan2Recomp/releases/latest):
**`Megaman2EasyOnEyes.AppImage`**. Mark it executable (right-click,
Properties, Permissions, or `chmod +x Megaman2EasyOnEyes.AppImage`), then
double-click it. The first time, the game asks for your ROM and checks it.

**It needs a current Linux.** The AppImage is built on
[CachyOS](https://cachyos.org) and runs on current rolling and recent
distributions (CachyOS, Arch, EndeavourOS, Manjaro, the latest Fedora...).
Older, slower-moving ones such as Ubuntu 22.04/24.04, Debian or Linux Mint
can't start it; on those, build it yourself (below).

### Why CachyOS and not Ubuntu 22.04 any more

v1.0.0's AppImage was built on Ubuntu 22.04, the usual choice for an AppImage
because a program built on an old system runs on almost every newer one. The
price is that everything inside comes from 2022, and for a game that turned
out to matter: that build carried plain **SDL 2**, which opens its window
through **XWayland** on a modern Wayland desktop. The same game built on the
desktop it was tuned on (CachyOS, where SDL2 programs run on **SDL3** through
`sdl2-compat`, with a native Wayland window) was smooth, while the AppImage
stuttered. From v2.0.0 the AppImage is built on CachyOS with SDL3 inside, so
what you download is what was tested. Old distributions are no longer
supported by the download; the code itself still builds on them.

### Windows

**There are no new Windows builds**: they can't be tested here, and an
untested build isn't worth shipping. The **v1.0.0 Windows zip stays on the
Releases page** (it has v1.0.0's features, not this version's). The code
still builds on Windows with Visual Studio 2022 and CMake (v1.0.0's release
workflow, in this repository's history, shows the exact steps). If you want
a Windows version of this release: fork it and build it yourself.

## Monitor or TV? One switch

In the menu (Escape): **Smooth motion -> Screen**. Pick what you play on and
the game sets everything else:

| Screen | What it sets | For |
|---|---|---|
| **High-refresh monitor (240)** | 240 pictures a second, VSync Off | an LCD / LED / OLED monitor of 120 Hz or more with FreeSync or G-Sync |
| **60 Hz TV (plasma, CRT)** | 60 pictures a second (the TV's rate), VSync On, Integer scaling On, Linear filter Off; Even scrolling at 60 | a plasma TV, a CRT, or any 60 Hz screen |

### Why a plasma TV (or a CRT) wants 60, not 240

NES games were made for CRT TVs. A CRT, and a plasma TV too, shows each
picture as a short burst of light, so a moving picture stays sharp to your
eye. An LCD/LED monitor instead **holds** each picture until the next one,
and your eye, following the motion, smears it. The 240 pictures a second in
this port exist for those monitors: many small steps in place of the NES's
60 big ones, so less smear.

A plasma or CRT doesn't need that, and can't use it: a TV's HDMI input takes
**60 pictures a second** (sometimes 50 or 24), never 120 or 240. Sending it
more with VSync off only shows parts of several pictures at once (tearing).
So on a TV the game runs as the NES did, 60 sharp frames moving in whole
pixels, with VSync on. The console is then paced at the TV's exact rate
(60.00 or 59.94 instead of the NES's 60.0988), so no frame is ever skipped.
Integer scaling keeps every NES pixel the same width; on a plasma, uneven
pixel widths make its own fine dithering shimmer.

**Even scrolling at 60** (on by default) keeps one thing from the monitor
mode: the NES moves the scenery in uneven 1- and 2-pixel jumps (Mega Man
walks 1.375 pixels a frame: 1, 1, 2, 1, 1, 2...), and on a sharp plasma or
CRT that reads as a stuttering background. With it on, every one of the 60
frames shows the scenery at its even position (a quarter-pixel grid on the
4x picture), and the characters glide the same way. Turn it off for the
NES's exact motion. Everything else stays on too: no sprite flicker, the
gentle flashes, the calm waterfalls and the soft continue screen.

**TV resolution:** the game draws a 960 x 896 picture (4x the NES). On a
1080p TV, Integer scaling shows it pixel for pixel. If your TV's own
resolution is lower (many plasmas are 1366 x 768 or 1024 x 768), set
`PresentScale = 3` in `config.ini` so the picture (720 x 672) fits whole.

**On the PC: no double VSync.** A desktop compositor that syncs to the
screen as well (XFCE's, by default) makes every other picture wait two
refreshes: the game stutters and runs at about 40 frames a second. On XFCE:
*Settings -> Window Manager Tweaks -> Compositor*, untick *Enable display
compositing* (or keep it and tick *Display fullscreen overlay windows
directly*, and play fullscreen with F11). If the game finds its pictures
taking longer than a refresh, it stops following the screen's clock by
itself, so it never runs slow, and prints a note in the terminal.

**On the TV itself:** use *Game* mode, turn off motion smoothing, and set the
picture size to *Just Scan* / *Screen Fit* (no overscan). If you can, set the
PC's output to the TV's own resolution. Plasma screens can keep a faint
image of things that never move (the energy bar): take breaks, and turn on
the TV's pixel shift if it has one.

**An older PC is fine at 60.** An Intel i5-4570 with a 2 GB Radeon (HD 7800
series) runs it easily: one NES frame takes about 9 ms to emulate and a
60 Hz frame allows 16.7.

## Still softening (easy on the eyes)

If starting and stopping on an LED/LCD monitor gives you a flash, a blur or
eye strain, this is for you.

**Why it happens.** A CRT or plasma flashes each picture briefly, so a
picture looks equally sharp moving or still. An LED/LCD *holds* each picture
until the next one. While the screen scrolls your eyes follow the motion, and
a held picture smears slightly: moving pixel art looks a little soft. The
moment the camera stops, the picture snaps to razor sharp. That switch, at
every start and stop, is what reads as a flash.

**What the game does.** While the camera is still, the picture gets a very
light softening, close to how it looks while moving. As the camera speeds up
the softening fades out, and as it slows down it fades back in, together with
the camera easing. So the sharpness never changes suddenly. On the game's
slow scrolls it holds one steady value.

Menu **Picture -> Still softening**: Off / Light (40%) / **Medium (55%,
default)** / Strong (70%). It changes at once, so you can compare while you
play. It needs 120-240 pictures a second and Linear filter off; the 60 Hz TV
mode leaves it off (a plasma or CRT doesn't need it). Mega Man, the energy
bars and the menu screens are softened with the rest of the picture. First
built for our Final Fantasy Mystic Quest recomp.

## Recommended settings

**High-refresh monitor? Set Smooth motion -> Screen to High-refresh monitor**
(240 pictures a second, VSync Off, with FreeSync/G-Sync). **Plasma TV or CRT?**
Set it to 60 Hz TV (see above). VSync starts On, which suits 60 Hz monitors but makes the
extra pictures stutter.

The game starts with these already on, except two you set yourself:
**Pictures per second** starts at 60, because only high-refresh monitors
benefit from more, and the game opens in a window (press **F11** for
fullscreen). In game, press **Escape** (or the right shoulder button) for the
menu:

| Menu | Setting | Recommended |
|---|---|---|
| Smooth motion | Screen | **High-refresh monitor** or **60 Hz TV** (sets the rows below) |
| Smooth motion | Pictures per second | **240** or **180** on a 240 Hz FreeSync/G-Sync monitor; your monitor's rate or lower otherwise; **60 (off)** on a 60 Hz monitor |
| Smooth motion | Camera easing | **Gentle** (Quick for the game's instant starts) |
| Smooth motion | Character glide | **On** |
| Smooth motion | Second core | **On** |
| Smooth motion | No slowdown | **Off** as on the NES; **On** for full speed in crowded spots |
| Smooth motion | Colour cycling | **Smooth** (As the game) |
| Picture | Screen flashes | **Steady glow** (Soft, No flash, or As the game) |
| Picture | Waterfalls | **Calm** (**Still** holds them still; As the game) |
| Picture | Still softening | **Medium (55%)** on an LED/LCD monitor (Light if it looks too soft, Off for always-sharp) |
| Picture | Soften menu screens | **Light** (Strong, or Off) |
| Picture | No sprite flicker | **On** |
| Picture | Edge crop | **Standard** |
| Graphics | Linear filter | **Off** (the graphics-card drawing needs it off) |
| Graphics | VSync | **Off** with FreeSync/G-Sync; **On** without |
| Display | Fullscreen | On (**F11** toggles) |

Settings are saved in `config.ini` beside the AppImage.

## Troubleshooting

- **Stutter at 120/180/240:** check that VSync is Off and your monitor's
  FreeSync/G-Sync (on KDE: Adaptive sync *Always*) is on, that **Second
  core** is On and **Linear filter** is Off. MangoHud should show 240 (the
  occasional 239 or 242 is just its averaging). The game keeps its two busy
  threads on separate CPU cores by itself (`CYC_PIN=0` turns that off).
- **The menu skips items or settings change by themselves:** two copies of
  your controller are connected (voice or remapping tools such as Vocalinux
  create a virtual one). The game now hides virtual copies while a real
  USB/Bluetooth pad is connected; `CYC_KEEP_VIRTUAL_PADS=1` keeps them.
- **The controller stops responding:** a controller that was connected for a
  long time can stop sending input: unplug it and plug it back in.
- **The sound comes out of a PS4 controller:** a wired PS4 controller is also
  a sound card. Pick your speakers in your system's sound settings (set the
  controller's audio profile to *Off*).
- **The AppImage won't start** with a message about `GLIBC`: your
  distribution is older than the build; build it yourself. Without FUSE 2,
  run it with `--appimage-extract-and-run`.
- **Wrong ROM:** the game only accepts the USA release; other dumps are
  refused before the game starts.

## Building

Needed on older distributions, on Windows, or to change the code. You need
Git, CMake 3.20+, a C/C++ compiler, Python 3.11+ and SDL2 (on current
distributions that is `sdl2-compat`, SDL2 on top of SDL3, which is what the
release uses).

**Linux** (Arch/CachyOS: `sudo pacman -S git cmake ninja sdl2-compat python`;
Debian/Ubuntu: `sudo apt install git cmake ninja-build build-essential libsdl2-dev python3`):

```sh
git clone --recursive https://github.com/gabbycat4/MegaMan2Recomp.git
cd MegaMan2Recomp
cp /path/to/your/rom.nes megaman2.nes
cmake -S . -B build-play -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-play --parallel
./build-play/mm2recomp megaman2.nes
```

`--recursive` also downloads the engine and the menu (they are submodules).
If you cloned without it, run `git submodule update --init --recursive`.
The first configure takes a while: it builds the recompiler and translates
the game.

## Controls

Keyboard and controllers are rebindable in the launcher's Controls page.

| | |
|---|---|
| Escape / right shoulder | Menu |
| F7 | Save states |
| F8 | Rewind (off by default; turn on in the menu) |
| F11 | Fullscreen |
| Tab | Fast forward |
| F12 | Screenshot |

## Command line

Many menu settings also have an option for one run (it does not change
`config.ini`): `--present-rate N`, `--camera-easing 0|1`,
`--char-glide 0|1`, `--still-soft N`, `--no-slowdown 0|1`, `--emu-thread 0|1`, `--screen-shake 0|1`,
`--no-sprite-limit 0|1`, `--sprite-order 0|1`, `--overscan T,B,L,R`.
`--plain 1` shows the engine's own picture for comparing. `CYC_GPU_LAYERS=0`
draws every picture on the CPU instead of the graphics card. Developer logs:
`--scroll-log FILE`, `--oam-log FILE`, `--ppu-log FILE`;
`CYC_PACING_LOG=FILE` for picture timing, `MM2_PERF_LOG=FILE` for this
project's drawing times, skipped frames and self-check, `MM2_LAYER_CHECK=1`
to compare the graphics card's pictures with the CPU's (slow; testing only).

## How it works

The NESRecomp engine runs the recompiled game cycle by cycle. This project
adds a presentation layer (`src/mm2_extras.c`) through the engine's
`HOST_EXTRAS` interface:

- each frame the screen is split into **scroll bands** from the PPU's
  per-line scroll; the playfield follows an eased copy of the game's camera.
  During vertical screen changes the rows the game is still rewriting come
  from the last frames that showed them cleanly;
- sprites are matched frame to frame (by tile, flips and palette, then by
  position when a character changes its picture) and grouped into
  characters; Mega Man's pieces are never grouped with anything else;
- once per NES frame the background, the sprites (one layer per group that
  moves together) and the clean history rows are built as native-size
  layers; for each of the four pictures the graphics card draws them at
  their positions for that moment. A layer is uploaded only when it changes;
- frames the game skipped (its slowdown) are recognised by an unchanged
  sprite table while the camera stood still mid-walk, and the camera glides
  through them at its 20-frame average speed;
- flashes and colour cycling are read from the palette each frame. The
  waterfalls are found by their palette entry (nametable, attribute and
  pattern at each line's scroll), never by colour, so the same white
  elsewhere stays white;
- a **self-check** compares the redrawn picture with the NES's own every
  frame and shows the NES's picture for a moment if they differ by more than
  a few pixels (a mid-frame graphics change);
- with a picture rate above 60, the next NES frame runs on a second core
  while the in-between pictures are shown, so they stay evenly spaced.

`notes.txt` has the measurements behind each feature, and
`tools/mm2_harness.c` replays the smoothing on recorded play without a
window, which is how the changes were checked.

## Credits and licences

- [NESRecomp](https://github.com/mstan/nesrecomp) and
  [recomp-ui](https://github.com/mstan/recomp-ui) by Matthew Stanley; their
  own licences apply (see the `nesrecomp` and `recomp-ui` folders). The engine
  submodule points at a fork with window additions (in-between pictures,
  pictures put together on the graphics card, the second-core option and its
  thread placement, display-sized windows, a VSync menu row, controller
  fixes).
- This project's code is licensed under the PolyForm Noncommercial License
  1.0.0 (`LICENSE`): free to use, share and change; not to be sold.
- *Mega Man* is © Capcom. This project is not affiliated with Capcom and
  includes none of the game.
