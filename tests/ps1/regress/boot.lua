-- The release's program in PCSX-Redux, seen each field (tests/ps1/regress/full.py: boot): its picture's size and a hash of it, the DMA's interrupts,
-- and a button held from one field to another. A line a field in fields.txt: field, width, height, hash, not black, DICR
local ffi = require('ffi')
PCSX.settings.spu.Mute = true
PCSX.settings.emulator.Mcd1Inserted = false
PCSX.settings.emulator.Mcd2Inserted = false
for port = 1, 2 do PCSX.settings.pads[port].PadType = 'Keyboard' end    -- (a keyboard, which it has none of: else it plays with the Mac's own gamepad)
local hardware = ffi.cast('uint32_t*', ffi.cast('uint8_t*', PCSX.getScratchPtr()) + 0x1000)
local events, next_one, field = {EVENTS}, 1, 0
local out = io.open('fields.txt', 'w')
listener = PCSX.Events.createEventListener('GPU::Vsync', function()
  field = field + 1
  while events[next_one] and events[next_one][1] <= field do
    local pad = PCSX.SIO0.slots[1].pads[1]
    if events[next_one][3] then pad.setOverride(events[next_one][2]) else pad.clearOverride(events[next_one][2]) end
    next_one = next_one + 1
  end
  if field <= FIRST or field >= LAST - 120 then
    local shot = PCSX.GPU.takeScreenShot()
    local data = tostring(shot.data)
    local words, hash, light = ffi.cast('const uint16_t*', data), 0, 0
    for i = 0, #data / 2 - 1 do
      local pixel = bit.band(words[i], 0x7FFF)
      hash = bit.bxor(bit.rol(hash, 5), pixel) * 1
      if pixel ~= 0 then light = light + 1 end
    end
    out:write(string.format('%d %d %d %08x %d %08x\n', field, shot.width, shot.height, bit.band(hash, 0xFFFFFFFF) % 0x100000000, light, tonumber(hardware[0xF4 / 4])))
  end
  if field == LAST then
    out:close()
    PCSX.quit(0)
  end
end)
