-- Change the default Omarchy look'n'feel.

-- The active bar's look'n'feel (o.active_bar() is defined in bindings.lua and
-- follows bar.id in shell.json; switch with omarchy-bar-switch).
local bar = o.active_bar and o.active_bar() or "default"

if bar == "default" then
  -- Seamless splits, like tmux panes: neighbouring windows share one border.
  -- Each border draws outside its window, so a gap of minus half the border
  -- puts two neighbours' borders on the same pixels. Needs an even border
  -- size until Hyprland has fractional gaps (hyprwm/Hyprland#16986).
  hl.config({
    general = {
      border_size = 2,
      gaps_in = -1,
      gaps_out = 0,
    },
  })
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


