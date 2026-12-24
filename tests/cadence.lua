-- SPDX-License-Identifier: GPL-3.0-or-later
-- The same counters that the player reports, from mpv alone: CADENCE_FILE, CADENCE_SECONDS.
local names = { "frame-drop-count", "decoder-frame-drop-count", "mistimed-frame-count", "vo-delayed-frame-count" }
local function read()
  local values = {}
  for i, name in ipairs(names) do values[i] = mp.get_property_number(name, 0) end
  return values
end
mp.add_timeout(4, function()
  local before = read()
  mp.add_timeout(tonumber(os.getenv("CADENCE_SECONDS")), function()
    local file = io.open(os.getenv("CADENCE_FILE"), "w")
    for i, value in ipairs(read()) do file:write(names[i], " ", value - before[i], "\n") end
    for _, name in ipairs { "vsync-jitter", "estimated-display-fps", "hwdec-current", "video-target-params/gamma",
      "video-target-params/primaries", "video-target-params/max-luma" } do
      file:write(name, " ", mp.get_property(name) or "-", "\n")
    end
    file:close()
    mp.command("quit")
  end)
end)
