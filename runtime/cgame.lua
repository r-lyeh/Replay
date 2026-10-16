-- cgame.lua - games in C² (docs/C_GAMES.md), compiled by the host's C² (editor/c2_lua.c). Two kinds of .c2 file:
--   - a game script (it defines setup), as a .lua one: setup(w) builds the world (rp_spawn: nodes and their data,
--     as Lua data; rp_system: its systems), and each system is a code leaf at /systems/<name>,
--     { __c2 = "c2: <file>\n<name>\n<requires>" }, calling the file's <name>_run(w, n, dt) (once a tick a live
--     node with the requires), <name>_tick(w, dt) (once a tick), <name>_on_key(w, key, down, player);
--   - a system of its own (a folder world's systems/<name>/system.c2, { __c2 = its text }): run, tick, on_key,
--     and const char *requires(void) ("transform vel").
-- ecs.languages.c2 is this module's translate: the text compiled (once a text: compiles are kept by it; errors
-- "pong.c2:12: ..."), into the Lua that calls in.
local M = {}
local ecs = require "ecs"
local okc, c2 = pcall(require, "c2")
local kernels = {}                                 -- a game's name ("pong.c2") -> its compiled file
M.kernels = kernels
local by_text, leaves = {}, {}                     -- (a text -> { k, id }; an id -> its compiled system file)

local here = (debug and debug.getinfo and (debug.getinfo(1, "S").source or ""):match("^@(.*[/\\])")) or "runtime/"
if okc and type(c2) == "table" and c2.import_dir then c2.import_dir(here .. "c2") end   -- (#import "replay": runtime/c2/replay.c2)

-- the host calls these (editor/c2_lua.c rp_*: protected; registry "c2.rp.lua")
local H = {}
local function data_of(text)                       -- Lua data, read with no environment: data only
  if text == nil then return nil end
  local f, err = load("return " .. text, "=data", "t", {})
  if not f then error("rp_spawn: not Lua data: " .. tostring(err), 0) end
  local ok, v = pcall(f)
  if not ok or type(v) ~= "table" then error("rp_spawn: data must be a table: " .. tostring(v), 0) end
  return v
end
function H.node(w, path) return w:node(path) end
function H.spawn(w, path, text) return w:spawn(path, data_of(text)) end
function H.remove(w, path) w:remove(path) end
local building                                     -- (the game file whose setup runs: its systems are its, whatever
function H.system(w, file, name, requires)         --  name its program was first compiled under: Play's check, '?')
  file = building or file
  w:spawn("/systems/" .. name, { system = { __c2 = "c2: " .. file .. "\n" .. name .. "\n" .. (requires or "") } })
end
function H.query(w, comps)
  local t = {}
  for c in comps:gmatch("[^%s,]+") do t[#t + 1] = c end
  return w:query(table.unpack and table.unpack(t) or unpack(t))
end
function H.select(w, pattern) return w:select(pattern) end
function H.children(w, path) return w:children(path) end
function H.player(w, p) return (w.players or { true })[p] and true or false end
function H.log(w, text) local dd = ecs.code_globals.dd; if dd and dd.log then dd.log(text) else print(text) end end
function H.online(w) return w.net ~= nil end
function H.peer(w) return w.peer or 0 end
function H.owns(w, path) return w:owns(path) end
function H.now(w) return w.net and w.net:now() or w.time or 0 end
function H.as_seen(w, path, t, ours)                -- (a node of what they saw: { c = its components, path })
  local as = w.net and w.net:as_seen(path, t, ours)
  return as and { c = as, path = path } or nil
end
if okc then debug.getregistry()["c2.rp.lua"] = H end

local function exported(k, name)
  for _, f in ipairs(k.functions) do if f == name then return true end end
  return false
end
local function call(file, fn, ...)
  local k = kernels[file]
  if not k then error(file .. ": not loaded (its game script runs first)", 0) end
  k[fn](...)
end
local function after(w) if okc and c2.rp_added() then w:refresh() end end   -- (a component made by a set: its systems)

-- a system leaf -> what ecs.system tables are: { requires, run, on_key }, or function(w, dt)
function M.system(file, name, requires)
  local k = kernels[file]
  if not k then error(file .. ": not loaded (its game script runs first)", 0) end
  local req = {}
  for c in (requires or ""):gmatch("[^%s,]+") do req[#req + 1] = c end
  local run, tick, key = name .. "_run", name .. "_tick", name .. "_on_key"
  local has_run, has_tick, has_key = exported(k, run), exported(k, tick), exported(k, key)
  if has_tick and not has_run and not has_key then
    return function(w, dt) call(file, tick, w, dt); after(w) end
  end
  local def = { requires = req }
  if has_run then def.run = function(w, n, dt) call(file, run, w, n, dt); after(w) end end
  if has_tick then error(file .. ": " .. tick .. " with " .. (has_run and run or key) .. ": one system, one of them (P2.1)", 0) end
  if has_key then def.on_key = function(w, kname, down, player) call(file, key, w, kname, down, player or 1); after(w) end end
  if not has_run and not has_key then error(file .. ": no " .. run .. ", " .. tick .. " or " .. key, 0) end
  return def
end

-- a system file of its own (systems/<name>/system.c2): run / tick / on_key, requires()
function M.leaf(id)
  local k = leaves[id]
  if not k then error("system " .. tostring(id) .. ": not compiled", 0) end
  local has = function(f) return exported(k, f) end
  local req = {}
  if has("requires") then for c in tostring(k.requires() or ""):gmatch("[^%s,]+") do req[#req + 1] = c end end
  if has("tick") and not has("run") and not has("on_key") then
    return function(w, dt) k.tick(w, dt); after(w) end
  end
  if has("tick") then error("a system: tick, or run and on_key (not both)", 0) end
  local def = { requires = req }
  if has("run") then def.run = function(w, n, dt) k.run(w, n, dt); after(w) end end
  if has("on_key") then def.on_key = function(w, key, down, player) k.on_key(w, key, down, player or 1); after(w) end end
  if not def.run and not def.on_key then error("a system: run, tick or on_key", 0) end
  return def
end

-- the whole script: its world
function M.world(file)
  local k = kernels[file]
  if not k then error(file .. ": not compiled", 0) end
  if not exported(k, "setup") then error(file .. ": no setup(rp_world *w)", 0) end
  local w = ecs.world()
  local was = building
  building = file
  local ok, err = pcall(k.setup, w)
  building = was
  if not ok then error(err, 0) end
  w:refresh()
  return w
end

-- ecs.languages.c2: a script's text or a system leaf -> Lua source | nil, error
function M.translate(src, name)
  local file, fn, req = src:match("^c2: ([^\n]*)\n([^\n]*)\n?(.*)$")
  if file then return string.format("return c2game.system(%q, %q, %q)", file, fn, req) end
  if not okc then return nil, name .. ": games in C² need the host's C² (require \"c2\")" end
  local seen = by_text[src]
  local k = seen and seen.k
  if not k then
    local err
    k, err = c2.compile(src, name:match("%.c2$") and name or (name .. ".c2"))   -- (.c2: its language)
    if not k then return nil, err end
    seen = { k = k }
    by_text[src] = seen
  end
  if exported(k, "setup") then                     -- a game script
    kernels[name] = k                              -- (compiled again: the game's systems call the new code)
    return string.format("return require('cgame').world(%q)", name)
  end
  if not seen.id then seen.id = #leaves + 1; leaves[seen.id] = k end   -- a system of its own
  return string.format("return c2game.leaf(%d)", seen.id)
end

ecs.code_globals.c2game = M                        -- (a leaf's Lua: c2game.system(...), in the systems' sandbox)
return M
