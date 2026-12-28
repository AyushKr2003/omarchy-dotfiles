# hyprsmoke

A Hyprland plugin that replaces the mouse pointer with a trail of glowing
smoke, a crackling lightning bolt, or a plasma energy ball. The normal pointer is hidden; while the mouse moves, smoke streams out of
the pointer position with a bright head you can aim with, then curls into wisps
and fades. When the mouse is still, the screen is clean.

It can also give every window a smoke border: the window's edge is eaten away
by drifting smoke (or burns like paper, with flames) that pours outward.

The smoke is a small GPU fluid simulation (stable fluids: advection, vorticity
confinement, pressure projection) that only runs while there is smoke on screen.
Its colour follows the current Omarchy theme accent.

Built for Hyprland 0.57 (Lua config). Rebuild after every Hyprland update.

## Install

```sh
./install.sh            # builds and installs ~/.local/lib/hyprsmoke/hyprsmoke.so
./install.sh --reload   # same, and swaps it into the running session
```

Load it from the Hyprland config:

```lua
local hyprsmoke = os.getenv("HOME") .. "/.local/lib/hyprsmoke/hyprsmoke.so"
if io.open(hyprsmoke) then hl.plugin.load(hyprsmoke) end
```

## Settings

All optional; these are the defaults.

```lua
if hl.get_config("plugin:hyprsmoke:enabled") ~= nil then
  hl.config({ plugin = { hyprsmoke = {
    enabled     = true,
    hide_cursor = true,        -- hide the normal pointer while on
    color       = "0x00000000", -- theme accent; or "#ff5533", "rgb(255, 85, 51)"
    fade        = 2.2,         -- seconds until the trail is gone
    curl        = 14,          -- how much it swirls
    thickness   = 2,           -- trail radius, logical px
    force       = 0.35,        -- how hard the pointer pushes the smoke
    intensity   = 1.3,         -- amount of smoke laid down
    tip         = 1,           -- brightness of the head while moving
    tip_size    = 4,           -- head radius, logical px
    exposure    = 1.8,         -- brightness of the trail
    glow        = 1.8,         -- halo around the trail
    quality     = 0.5,         -- smoke resolution vs. the monitor (0.15 - 1)
  } } })
end
```

## Pointer styles

`style` picks what the pointer is:

- `"smoke"` (default): the fluid smoke trail above.
- `"electric"`: a lightning bolt crackles along the recent mouse path,
  re-striking in a new jagged shape ~24 times a second, with forks off it and
  short arcs sparking out of the pointer. The bolt is white-hot at the core
  with a halo in the accent colour.
- `"plasma"`: the pointer is a plasma-globe orb (dark glass, a white-hot core,
  filaments twisting out to the rim, sparks orbiting it), dragging a tail of
  energy that streams back along the path.

Both are driven by a small simulation (`src/FxSim.hpp`) rather than drawn
straight from the mouse path, for the same reasons the smoke feels alive:
the trail keeps some of the mouse's momentum and is curled by a slowly
turning flow field, so it swings and drifts as it fades; the pointer sheds
particles (sparks drawn as motion streaks, or wisps of energy), more the
faster it moves; speed feeds a spring-eased energy level that makes the
effect brighter and faster while moving and lets it settle after; the plasma
orb squashes and stretches with speed, and its core rides a loose spring so it
sloshes behind the pointer and settles back. The bolt's joints sit at fixed
distances along the path and wander with smooth noise, and forks grow and fade
instead of popping.

The electric style is a thunderbolt: hard zigzag kinks with straight runs
between them, a white-hot channel that is thickest at the pointer and tapers
along the bolt, thinner and dimmer branches, and a wide glow that each strike
lights up (after Kim & Lin's physically based lightning). It follows the
flash cycle of real lightning: a dim, branched
stepped leader grows out of the pointer along the path (~40 ms), the return
stroke makes the whole channel blaze and decay in tens of ms, then dart
leaders re-strike the same channel 2-4 times, 40-80 ms apart, each weaker and
without the branches (which belonged to the leader); in ~30% of re-strikes the
channel forges a new path partway down. The plasma orb follows a plasma globe:
filaments multiply with energy (voltage), drift up with the hot gas, lean
toward the direction of motion the way a touch on the glass pulls them, and
splash into a bright foot on the glass.

The plasma tail defaults to a stylus stroke, after perfect-freehand and the
Excalidraw / tldraw laser pointers: the input is streamlined to take the
jitter out, a Catmull-Rom curve runs through it, the stroke is a crisp ribbon
with a hot core line that leaves the orb at the orb's own width and tapers to a point at the tail, it thins as the mouse
speeds up (simulated pen pressure), and the tail is eaten away over `fade`
seconds. `trail = "energy"` gives the drifting, smoky energy tail instead.

The head at the pointer (smoke's bright tip, the electric spark, the plasma
orb) follows one rule in every style: full while moving; when the mouse stops
it holds ~0.1 s and eases out over ~0.25 s. With `idle` on it eases down to a
resting glow instead and stays lit (until `idle_timeout` ms, if set), so you
can always see where the pointer is; for smoke the simulation stops once the
smoke has gone and only the tip is redrawn. For electric / plasma it redraws only a small
box around it, `idle_fps` times a second. Both styles only render a box around
the pointer and its trail, not the whole monitor. Colour follows `color` (the
theme accent by default).

```lua
hl.config({ plugin = { hyprsmoke = {
  style    = "electric",  -- "smoke", "electric" or "plasma"
  idle     = false,       -- every style: true = the head stays lit while the mouse is still
  idle_timeout = 0,       -- with idle on: ms it stays lit after the mouse stops, then eases out (0 = stays)
  idle_fps = 60,
  electric = {
    fade = 0.35, width = 3.0, head = 9, glow = 1.0,
    chaos = 1.0,          -- how jagged
    branches = 1.0,       -- how many forks
    arcs = 1.0,           -- length of the arcs out of the pointer
    flicker = 14,         -- strokes per second
    sparks = 1.0,         -- sparks thrown off the pointer
    drift = 1.0,          -- how much the trail drifts and curls
  },
  plasma = {
    fade = 0.6,
    size = 12,            -- orb radius, logical px
    trail = "stylus",     -- "stylus" (crisp tapered stroke) or "energy" (drifting energy tail)
    tail = 5,             -- energy trail radius, logical px (the stylus stroke starts at the orb's size)
    thinning = 0.35,      -- stylus: faster = thinner, like pen pressure
    streamline = 0.4,     -- stylus: line smoothing
    glow = 1.0,
    swirl = 1.0,          -- how fast the filaments turn
    wisps = 1.0,          -- wisps of energy shed by the orb
    drift = 1.0,          -- how much the tail swirls and drifts
  },
} } })
```

Cycle smoke → electric → plasma at runtime (until `style` is changed in the
config) with:

```sh
hyprctl eval 'hl.plugin.hyprsmoke.cycle_style()'
```

`test/fxpreview.cpp` renders the electric and plasma shaders offscreen (EGL,
no compositor) to PPM frames over a dark and a light background, for tuning
the look without loading the plugin.

## Smoke border

Every window gets a band of procedural smoke around its edge, drawn as a window
decoration, so stacking stays right (a window behind can't smoke over one in
front). Two styles:

- `"burn"`: the edge burns like paper: charred away past a ragged, glowing
  front, scorched just inside it, with flames licking outward.
- `"smoke"`: the edge dissolves into coloured smoke that pours outward. With
  `cut` on, the eaten part of the window is really gone: what's behind the
  window (wallpaper, other windows) shows through, with the smoke over it.

Unfocused windows get fainter smoke (`inactive_alpha`). Fullscreen windows and
windows with `decorate` off get none.

All optional; these are the defaults.

```lua
if hl.get_config("plugin:hyprsmoke:border:enabled") ~= nil then
  hl.config({ plugin = { hyprsmoke = { border = {
    enabled        = true,
    style          = "burn",       -- "burn" (fire eating the edge) or "smoke"
    hide_border    = true,         -- hide Hyprland's hard border line while on
    color          = "0x00000000", -- smoke style colour; theme accent, or "#ff5533"
    width          = 22,           -- how far smoke / flames reach outside the window, logical px (2 - 120)
    inner          = 36,           -- how far the edge is eaten into the window, logical px (0 - 400)
    cut            = true,         -- smoke style: the eaten part shows what's behind the window
    char           = 1.0,          -- scorch / haze on the edge left standing (0 - 3)
    ember          = 1.0,          -- burn style: glow of the burning front (0 - 3)
    intensity      = 1.0,          -- how thick the smoke is (0 - 5)
    speed          = 0.4,          -- how fast it drifts (0 - 5)
    turbulence     = 0.6,          -- how much it curls (0 - 2)
    scale          = 1.0,          -- size of the puffs (0.2 - 5)
    inactive_alpha = 0.35,         -- strength on unfocused windows (0 - 1)
    quality        = 0.5,          -- resolution vs. the screen (0.2 - 1); lower is lighter on the GPU
    fps            = 30,           -- how often the smoke moves (5 - 240); lower is lighter
  } } } })
end
```

How `cut` works: a second decoration runs just before the window is drawn and
copies what's behind its edge; the smoke shader paints that copy into the eaten
part. For a window with an active transformer (e.g. hyprimate), which is drawn
into a framebuffer of its own, the copy is taken in the main pass instead.
While the copy is in use, Hyprland's occlusion culling is turned off for that
frame (what an opaque window hides still gets drawn), so it costs a little more
GPU. On a rotated monitor, and in screenshots or snapshots, it falls back to
smoke painted over the window.

## Toggle

```sh
hyprctl eval 'hl.plugin.hyprsmoke.toggle()'          # cursor smoke; also .enable() / .disable()
hyprctl eval 'hl.plugin.hyprsmoke.border_toggle()'   # smoke border; also .border_enable() / .border_disable()
```

Turning the cursor smoke off (or unloading the plugin) brings the normal
pointer back; turning the border off brings Hyprland's hard border back.

## Notes

- With the pointer hidden and `idle` off, a still mouse is invisible: nudge it to find it.
- The text I-beam and other pointer shapes are hidden too.
- Fullscreen apps using direct scanout skip compositing, so no smoke there.
- The border's band is redrawn `fps` times a second for every visible window,
  even when nothing else changes; lower `fps` or `quality` if that's too heavy.
