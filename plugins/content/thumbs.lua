-- thumbs.lua - a folder's pictures: <folder>/.thumbnails.lua, a file a folder (the workspace stays small; a folder
-- carries its pictures with it). Two kinds of entries, by name:
--   ["pong.lua"] = "<JPG, base64>"     a game's picture: the editor takes it while it plays (replay.c thumb_capture,
--                                      3 s into a play when it has none) -> lite_set_thumb (data/replay.lua) -> M.set
--   ["ship.png"] = { m = <its mtime>, s = <px>, d = "<PUG, base64>", w =, h =, info =, sk = }
--                                      a file's preview as the content browser made it (a texture, a model: its
--                                      plugin's): kept while the file is unchanged, so a folder isn't drawn again
--                                      every visit (M.cache: written a second later, all of a folder's at once)
-- The browser draws them (M.image), and a folder's tile shows a mosaic of what's inside (M.mosaic).
local M = {}
local FILE = ".thumbnails.lua"

local cache = {}                                   -- dir -> { mtime, t, serial }
local serials = 0                                  -- (one counter for all: a folder read again never gets an old number)
local pending = {}                                 -- dir -> { [name] = entry }: cached previews not written yet
local function path_of(dir) return (tostring(dir):gsub("[/\\]+$", "")) .. "/" .. FILE end

local function load(dir)                           -- -> { [name] = entry } (empty when none), as on disk
  local p = path_of(dir)
  local info = system and system.get_file_info and system.get_file_info(p)
  local mtime = info and info.modified or false
  local c = cache[dir]
  if c and c.mtime == mtime then return c.t end
  local t = {}
  if mtime ~= false or not (system and system.get_file_info) then
    local fn = loadfile(p, "t", {})
    local ok, r = pcall(fn or error)
    if fn and ok and type(r) == "table" then
      for k, v in pairs(r) do
        if type(k) == "string" and (type(v) == "string" or (type(v) == "table" and type(v.d) == "string")) then t[k] = v end
      end
    end
  end
  serials = serials + 1
  cache[dir] = { mtime = mtime, t = t, serial = serials }
  return t
end
function M.read(dir)                               -- -> { [name] = entry }: on disk, and what's waiting to be
  local t = load(dir)
  local p = pending[dir]
  if not p then return t end
  local all = {}
  for k, v in pairs(t) do all[k] = v end
  for k, v in pairs(p) do all[k] = v end
  return all
end
function M.serial(dir)                             -- (changed on disk, or previews waiting: a new number)
  load(dir)
  return cache[dir].serial + (pending[dir] and 0.5 or 0)
end

local function ser(v)
  if type(v) == "string" then return string.format("%q", v) end
  local keys = {}
  for k in pairs(v) do keys[#keys + 1] = k end
  table.sort(keys)
  local out = {}
  for _, k in ipairs(keys) do
    local x = v[k]
    out[#out + 1] = k .. " = " .. (type(x) == "string" and string.format("%q", x) or tostring(x))
  end
  return "{ " .. table.concat(out, ", ") .. " }"
end
function M.write(dir, t)
  local keys = {}
  for k in pairs(t) do keys[#keys + 1] = k end
  table.sort(keys)
  local out = { "-- pictures of what's here: games' (taken while they play), files' previews (the content browser's)\nreturn {\n" }
  for _, k in ipairs(keys) do out[#out + 1] = string.format("  [%q] = %s,\n", k, ser(t[k])) end
  out[#out + 1] = "}\n"
  local p = path_of(dir)
  local tmp = p .. ".tmp"
  local f = io.open(tmp, "wb")
  if not f then return false end
  f:write(table.concat(out)); f:close()
  os.remove(p)
  local ok = os.rename(tmp, p)
  cache[dir] = nil
  return ok and true or false
end

local function update(dir, changes)                -- (what's on disk now, these on top: never a stale copy)
  local t = {}
  for k, v in pairs(load(dir)) do t[k] = v end
  for k, v in pairs(changes) do if v == false then t[k] = nil else t[k] = v end end
  return M.write(dir, t)
end
function M.set(dir, key, b64) return update(dir, { [key] = b64 }) end   -- a game's picture

-- a file's preview, cached: entry = { m = mtime, s = px, d = b64, w, h, info, sk }; written by M.flush
function M.cache(dir, key, entry)
  pending[dir] = pending[dir] or {}
  pending[dir][key] = entry
  M.dirty_at = M.dirty_at or system.get_time()
end
function M.cached(dir, key, mtime, px)            -- -> its entry, if made from the file as it is, big enough
  local v = M.read(dir)[key]
  if type(v) == "table" and v.m == mtime and (v.s or 0) >= px then return v end
end
function M.flush(force)                            -- (a second after the first waiting one: a folder's in one write)
  if not M.dirty_at then return end
  if not force and system.get_time() - M.dirty_at < 1 then return end
  M.dirty_at = nil
  local p = pending
  pending = {}
  for dir, ch in pairs(p) do
    local fresh = {}
    for k, v in pairs(ch) do fresh[k] = v end
    for k, v in pairs(load(dir)) do               -- (files gone since: their previews dropped)
      if type(v) == "table" and fresh[k] == nil and not system.get_file_info((tostring(dir):gsub("[/\\]+$", "")) .. "/" .. k) then fresh[k] = false end
    end
    update(dir, fresh)
  end
end

local imgs = {}                                    -- dir .. "/" .. key -> { b64, img }
function M.image(dir, key)                         -- -> a renderer image, or nil
  local v = M.read(dir)[key]
  local b64 = type(v) == "table" and v.d or v
  if type(b64) ~= "string" then return nil end
  local id = dir .. "/" .. key
  local c = imgs[id]
  if c and c.b64 == b64 then return c.img end
  local img = renderer.image.decode(b64, "base64")
  imgs[id] = { b64 = b64, img = img }
  return img
end

-- a folder's mosaic: up to n (4) pictures of what's inside it (its games first, then its files' previews; by name)
function M.mosaic(dir, n)
  local t = M.read(dir)
  local names = {}
  for k in pairs(t) do names[#names + 1] = k end
  table.sort(names, function(a, b)
    local ga, gb = type(t[a]) == "string", type(t[b]) == "string"
    if ga ~= gb then return ga end
    return a:lower() < b:lower()
  end)
  local out = {}
  for _, k in ipairs(names) do
    if #out >= (n or 4) then break end
    local img = M.image(dir, k)
    if img then out[#out + 1] = img end
  end
  return out
end
function M.forget() cache, imgs = {}, {} end
return M
