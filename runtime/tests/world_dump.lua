-- world_dump.lua - a world's data as one line of text, every number to the bit (%.17g), keys sorted: two worlds
-- compared by their dumps (runtime/tests/run.lua "pong in C²": games/pong.lua against games/pong.c2).
--   dofile('runtime/tests/world_dump.lua')(w, "/objects/**")
return function(w, pattern)
  local out = {}
  local function val(v)
    local t = type(v)
    if t == "number" then return string.format("%.17g", v) end
    if t == "string" then return string.format("%q", v) end
    if t ~= "table" then return tostring(v) end
    local keys = {}
    for k in pairs(v) do keys[#keys + 1] = k end
    table.sort(keys, function(a, b) return tostring(a) < tostring(b) end)
    local parts = {}
    for _, k in ipairs(keys) do parts[#parts + 1] = tostring(k) .. "=" .. val(v[k]) end
    return "{" .. table.concat(parts, ",") .. "}"
  end
  for _, n in ipairs(w:select(pattern or "/**")) do
    local c = {}
    for k, v in pairs(n.c) do if not (type(v) == "table" and next(v) and type(select(1, next(v))) == "string" and select(1, next(v)):match("^__")) then c[k] = v end end
    out[#out + 1] = n.path .. val(c)
  end
  return table.concat(out, ";")
end
