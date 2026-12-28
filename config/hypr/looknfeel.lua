-- Change the default Omarchy look'n'feel.

-- The active bar's look'n'feel (o.active_bar() is defined in bindings.lua and
-- follows bar.id in shell.json; switch with omarchy-bar-switch).
local bar = o.active_bar and o.active_bar() or "default"

if bar == "default" then
  -- Seamless splits, like tmux panes: neighbouring windows share one border.
  -- Each border draws outside its window, so a gap of minus half the border
  -- puts two neighbours' borders on the same pixels. Needs an even border
  -- size until Hyprland has fractional gaps (hyprwm/Hyprland#16986).
  -- hl.config({
  --   general = {
  --     border_size = 2,
  --     gaps_in = -1,
  --     gaps_out = 0,
  --   },
  -- })
end

-- Omacale's look'n'feel (jelly window animations, gaps, shadow, ...), loaded
-- first so the tweaks below still win. pcall keeps Hyprland starting without it.
if bar == "omacale" then
  pcall(dofile, os.getenv("HOME") .. "/.config/omarchy/plugins/omacale.bar/omacale.lua")
end

-- Meander's look'n'feel (Serpantinum's springy pop-in windows and faded
-- layers), the same way.
if bar == "meander" then
  pcall(dofile, os.getenv("HOME") .. "/.config/omarchy/plugins/meander.bar/meander.lua")
end

-- https://wiki.hypr.land/Configuring/Basics/Variables/#general
-- hl.config({
--   general = {
--     -- No gaps between windows or borders.
--     gaps_in = 0,
--     gaps_out = 0,
--     border_size = 0,
--
--     -- Change to niri-like side-scrolling layout.
--     layout = "scrolling",
--   },
-- })

-- https://wiki.hypr.land/Configuring/Basics/Variables/#decoration
-- hl.config({
--   decoration = {
--     -- Use round window corners.
--     rounding = 8,
--
--     -- Dim unfocused windows (0.0 = no dim, 1.0 = fully dimmed).
--     dim_inactive = true,
--     dim_strength = 0.15,
--   },
-- })

-- https://wiki.hypr.land/Configuring/Basics/Variables/#animations
-- hl.config({
--   animations = {
--     -- Disable all animations.
--     enabled = false,
--   },
-- })

-- https://wiki.hypr.land/Configuring/Basics/Variables/#layout
-- hl.config({
--   layout = {
--     -- Avoid overly wide single-window layouts on wide screens.
--     single_window_aspect_ratio = { 1, 1 },
--   },
-- })

-- https://wiki.hypr.land/Configuring/Layouts/Scrolling-Layout/
-- hl.config({
--   scrolling = {
--     -- See only one column per screen instead of two.
--     column_width = 0.97,
--   },
-- })

hl.config({
  -- Blur style
  decoration = {
    blur = {
      enabled = true,
      size = 8,
      passes = 3,
      noise = 0.1, -- same as niri's noise 0.3
      vibrancy = 0.5, -- equivalent to niri's saturation (tune to taste)
      new_optimizations = true,
    },

    -- Apply opacity + blur to all windows
    -- active_opacity = 0.9,
    -- inactive_opacity = 0.9,

  },
  -- input = {
  --   follow_mouse = 0,
  -- },
})

-- o.window(".*", { opacity = "1 1" })

-- Load custom screen shader configuration if present
-- Hanko's hard print shadow on every window.
if bar == "hanko" then
  pcall(dofile, os.getenv("HOME") .. "/.config/omarchy/plugins/hanko.bar/style.lua")
  -- ── Permanent Frosted Glass (Overrides Hanko's "no glass" setting) ─────────
  -- hl.config({
  --   decoration = {
  --     active_opacity = 0.80,
  --     inactive_opacity = 0.78,
  --     blur = {
  --       enabled = true,
  --       size = 8,
  --       passes = 3,
  --       noise = 0.03,
  --       contrast = 0.9,
  --       brightness = 0.85,
  --       vibrancy = 0.35,
  --       new_optimizations = true,
  --     },
  --   },
  -- })
end

-- Force full opacity (100% solid) on all windows, overriding default transparency
o.window(".*", { opacity = "1.0 override 1.0 override" })

pcall(require, "hypr.shader")


-- Opt another application in to Omarchy's standard transparency.
-- Find its class with: hyprctl clients
-- o.transparent_window("my-app")
-- o.transparent_window("my-app", "0.9 0.85") -- Custom active/inactive opacity.


-- hyprsmoke (projects/hyprsmoke): the pointer is a trail of glowing smoke that
-- only shows while the mouse moves. Build/update with projects/hyprsmoke/install.sh.
-- Toggle with SUPER+CTRL+M (bindings.lua).
local hyprsmoke = os.getenv("HOME") .. "/.local/lib/hyprsmoke/hyprsmoke.so"
local hyprsmoke_file = io.open(hyprsmoke)
if hyprsmoke_file then
  hyprsmoke_file:close()
  hl.plugin.load(hyprsmoke)
end

if hl.get_config("plugin:hyprsmoke:enabled") ~= nil then
  hl.config({
    plugin = {
      hyprsmoke = {
        enabled = true,       -- false = off (normal pointer comes back)
        hide_cursor = true,   -- false = keep the normal pointer and add smoke behind it

        -- pointer style:
        --   "smoke"    glowing fluid smoke (settings below)
        --   "electric" a lightning bolt crackling along the path, forks, and a spark at the pointer
        --   "plasma"   a plasma-globe energy ball with a streaming energy tail and orbiting sparks
        -- Cycle live: hyprctl eval 'hl.plugin.hyprsmoke.cycle_style()'
        style = "smoke",
        -- The head at the pointer follows one rule in every style (smoke, electric, plasma):
        -- full while moving; when the mouse stops it holds ~0.1 s and eases out.
        idle = false,         -- true = instead it eases down to a resting glow and stays lit
        idle_timeout = 0,     -- with idle on: ms it stays lit after the mouse stops, then eases out (0 = stays)
        idle_fps = 60,        -- how often a resting electric spark / plasma orb moves (1 - 240); lower = lighter

        electric = {
          fade = 0.35,        -- seconds of lightning trail (0.05 - 5)
          width = 3.0,        -- bolt core width at the pointer (it tapers along the bolt), px (0.3 - 10)
          head = 9,           -- spark radius at the pointer, px (0 - 40)
          glow = 1.0,         -- halo around the bolt (0 - 4)
          chaos = 1.0,        -- how jagged (0 = straight, 0 - 3)
          branches = 1.0,     -- how many forks (0 - 2)
          arcs = 1.0,         -- length of the arcs out of the pointer (0 - 4)
          flicker = 14,       -- strokes per second (1 - 120): each flash is a leader, a bright return stroke
                              -- and 2-4 dimmer re-strikes of the same channel, like real lightning
          sparks = 1.0,       -- sparks thrown off the pointer, more when moving fast (0 - 4)
          drift = 1.0,        -- how much the fading trail drifts and curls (0 - 5)
        },

        plasma = {
          fade = 0.6,         -- seconds of energy tail (0.05 - 5)
          size = 12,          -- orb radius, px (2 - 60)
          trail = "stylus",   -- "stylus": a crisp stroke tapering to a point, like a pen / laser pointer
                              -- "energy": a drifting, smoky energy tail
          tail = 5,           -- energy trail radius, px (0 - 40); the stylus stroke always starts at the orb's size
          thinning = 0.35,    -- stylus: faster strokes get thinner, like pen pressure (0 = even width, 0 - 1)
          streamline = 0.4,   -- stylus: smoothing of the line (0 = raw mouse path, 0 - 0.9)
          glow = 1.0,         -- halo around the orb and tail (0 - 4)
          swirl = 1.0,        -- how fast the plasma turns (0 - 5); speeds up while moving
          wisps = 1.0,        -- wisps of energy shed by the orb (0 - 4)
          drift = 1.0,        -- how much the tail swirls and drifts, like smoke (0 - 5)
        },

        -- colour
        color = "0x00000000", -- "0x00000000" = theme accent; or "#ff5533", "rgb(255, 85, 51)"

        -- strength / brightness
        intensity = 1.3,      -- how much smoke is laid down (0 - 10)
        exposure = 1.8,       -- brightness of the trail (0.1 - 10)
        glow = 1.8,           -- halo around the trail (0 = none, 0 - 5)

        -- shape and motion
        thickness = 2,        -- trail radius in px (0.5 - 40)
        fade = 2.2,           -- seconds until the trail is gone (0.1 - 10)
        curl = 14,            -- how much it swirls (0 = straight, 0 - 100)
        force = 0.35,         -- how hard the pointer pushes the smoke (0 - 5)

        -- the bright head at the pointer
        tip = 1,              -- head brightness (0 = no head, 0 - 5)
        tip_size = 4,         -- head radius in px (0.5 - 40)

        -- performance
        quality = 0.5,        -- smoke resolution vs. screen (0.15 - 1); lower = lighter on the GPU

        -- Smoke border: smoke eats into every window's edge and pours outward
        -- (or, with style "burn", the edge burns like paper).
        -- Toggle with SUPER+CTRL+SHIFT+M (bindings.lua).
        border = {
          enabled = false,
          style = "smoke",       -- "smoke": smoke eats into the window edge and pours outward
                                 -- "burn": the edge burns like paper, with flames
          inner = 10,            -- how far the smoke eats INTO the window, px (0 - 400; 0 = nothing eaten)
          width = 8,            -- how far flames / smoke reach OUTSIDE the window, px (2 - 120)
          char = 0.5,            -- smoky haze creeping further into the window (0 - 3)
          ember = 1.0,           -- burn style only: glow of the burning edge (0 - 3)
          hide_border = true,    -- no hard border line (it comes back when the effect is toggled off)
          cut = true,            -- smoke style: the eaten part of the window is gone, what's behind it shows through
          color = "0x00000000" ,  -- "0x00000000" = theme accent; or "#ff5533" (smoke style)
          intensity = 1.0,       -- how thick the smoke is (0 - 5)
          speed = 0.4,           -- how fast it drifts (0 - 5)
          turbulence = 0.6,      -- how much it curls (0 - 2)
          scale = 1.0,           -- size of the puffs (0.2 - 5)
          inactive_alpha = 0.35, -- flames / smoke strength on unfocused windows (0 - 1); the burnt edge stays
          quality = 0.5,         -- resolution vs. screen (0.2 - 1); lower = lighter on the GPU
          fps = 30,              -- how often the smoke moves (5 - 240); lower = lighter
        },
      },
    },
  })
end
