## Mega Man 2: Easy on the Eyes

A native Linux build of Mega Man 2 (NES) at a steady 240 pictures a second,
gentle on the eyes. **You need your own dump of Mega Man 2 (USA)**: this
download contains no game data. The game asks for your ROM the first time it
starts and checks that it is the right one.

### New in v2.2.0: still softening
- **No more flash when the screen starts and stops** on LED/LCD monitors. A
  held picture looks a little soft while it scrolls and razor sharp the moment
  it stops. Now the still picture is softened very slightly, and that fades
  out as the camera moves and back in as it stops. Menu: *Picture -> Still
  softening*, Off / Light / **Medium** (default) / Strong.
- It needs 120-240 pictures a second: pick *Smooth motion -> Screen ->
  High-refresh monitor (240)*. The 60 Hz TV mode leaves it off (a plasma or
  CRT doesn't need it).
- **No slowdown (optional).** Menu: *Smooth motion -> No slowdown*. Crowded
  spots such as Wood Man's birds run at full speed. Off by default.
- **Steadier timing:** one late frame no longer makes the following ones late.

### New in v2.1 (v2.1.2: the TV is the clock - smooth 60 on plasma TVs and CRTs)
- **Screen switch for plasma TVs and CRTs.** Menu: *Smooth motion -> Screen*.
  *60 Hz TV (plasma, CRT)* plays at the NES's own 60 with VSync on and
  whole-pixel scaling, paced at the TV's exact rate so no frame is skipped.
  *High-refresh monitor (240)* is the smooth 240 setup. **Even scrolling at 60**
  (on) moves the scenery evenly at 60 too, instead of the NES's uneven 1- and
  2-pixel jumps that stutter on a plasma. On XFCE, turn off the desktop
  compositor (Window Manager Tweaks -> Compositor), or the TV mode stutters.
  The README explains
  the difference. Runs fine on older PCs (an i5-4570 with a 2 GB Radeon).

### What's new since v1.0.0
- **Steady 240.** The in-between pictures are now put together by the
  graphics card instead of the CPU: 240 pictures a second with lots of room
  to spare, even with MangoHud or a recorder running.
- **Even scrolling under water.** Where the NES slows down (Bubble Man's
  shrimp), the camera now glides at an even speed instead of stuttering.
- **Waterfalls only.** The water option no longer touches Air Man's clouds,
  and the garbled rows when falling through Bubble Man's waterfalls are gone.
- **No more half-second flicker** at the Hot Dog, Monking and similar spots.
- **Calmer continue screen.** The harsh blue grid on the game-over screen and
  its slide are softened (menu: Picture -> Soften menu screens).
- **Controllers:** virtual copies of a pad (such as the one Vocalinux makes)
  are ignored, so menus no longer skip items.
- **Built on CachyOS**, with SDL3 (through sdl2-compat) inside.

### Download and play (Linux)
1. Download **Megaman2EasyOnEyes.AppImage**.
2. Make it executable: right-click, *Properties*, *Permissions*, tick
   *Allow executing as program* (or `chmod +x Megaman2EasyOnEyes.AppImage`).
3. Double-click it and pick your ROM when asked.

This AppImage is built on CachyOS and needs a **current** distribution
(CachyOS, Arch, EndeavourOS, the latest Fedora...). Older ones such as Ubuntu
22.04/24.04 or Linux Mint can't start it: build it yourself (see the README).

### Monitor or TV
In the menu (Escape): **Smooth motion -> Screen**: *High-refresh monitor (240)*
for a 120 Hz+ FreeSync/G-Sync monitor, *60 Hz TV (plasma, CRT)* for a TV.

### Windows
There are no new Windows builds (they can't be tested here). The v1.0.0
Windows zip stays on the Releases page; the code still builds on Windows if
you want to make your own (fork it and build it yourself).
