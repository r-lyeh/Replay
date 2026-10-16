-- content_games.lua - the content browser as Replay's home (plugins/content): games' pictures, the [ + ] of games/,
-- new games. Started with no game, in a folder with a games/ (the home: replay.c):
--   cd <a folder with games/> && replay --lite "dofile(REPLAY_ROOT .. '/runtime/tests/content_games.lua')@3" --frames 100000
-- (its new games and pictures go into a games/ of its own, in the temp folder.)
-- Checks: the home opened the content browser on games/; a picture set (lite_set_thumb: what the editor calls while a
-- game plays) lands in that folder's .thumbnails.lua, reads back, decodes, and the browser draws it; games/ has its
-- [ + ] first, its menu; new games: a folder game (the host knows it's a game), a .lua one (it loads), a .c2 one
-- (C² compiles it), each named after what was typed; the window's place (the workspace's). Prints a line per check; NG_EXIT exits.
local core = require "core"
core.add_thread(function() local okt, errt = pcall(function()
  for _ = 1, 5 do coroutine.yield() end
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local thumbs = require "plugins.content.thumbs"

  -- the home: no game given, the content browser on games/
  check(host_call("home?") == "yes", "the home: host_call home? is " .. tostring(host_call("home?")))
  local v
  for _, view in ipairs(core.root_view.root_node:get_children()) do if view.get_name and tostring(view:get_name()):match("^Content: ") then v = view end end
  local CView = v and getmetatable(v)              -- (plugins/content/editor.lua's view: the plugin loads it)
  check(v and v.dir:match("/games$"), "the content browser, on games/: " .. tostring(v and v.dir))
  -- the rest in a games/ of its own (a temp folder: the real games/ untouched)
  local tmp = (os.getenv("TMPDIR") or os.getenv("TEMP") or "/tmp"):gsub("[/\\]$", "") .. "/content_games_" .. os.time() .. "_" .. math.random(1, 1000000)
  system.mkdir(tmp)
  local dir = tmp .. "/games"
  system.mkdir(dir)
  if v then v:go(dir) end

  -- a picture, as the editor sets it while a game plays (a JPG, base64)
  local root = REPLAY_ROOT or "."
  local f = io.open(root .. "/runtime/tests/data/thumb.jpg", "rb")
  local jpg = f and f:read("*a"); if f then f:close() end
  check(jpg and #jpg > 100, "a JPG to use: runtime/tests/data/thumb.jpg")
  local B = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
  local function b64(s)
    return ((s:gsub(".", function(x)
      local r, b = "", x:byte()
      for i = 8, 1, -1 do r = r .. (b % 2 ^ i - b % 2 ^ (i - 1) > 0 and "1" or "0") end
      return r
    end) .. "0000"):gsub("%d%d%d?%d?%d?%d?", function(x)
      if #x < 6 then return "" end
      local c = 0
      for i = 1, 6 do c = c + (x:sub(i, i) == "1" and 2 ^ (6 - i) or 0) end
      return B:sub(c + 1, c + 1)
    end) .. ({ "", "==", "=" })[#s % 3 + 1])
  end
  local enc = b64(jpg or "")
  lite_set_thumb(dir, "pong.lua", enc)
  lite_set_thumb(dir, "pong_c2", enc)
  local tf = io.open(dir .. "/.thumbnails.lua", "rb")
  local text = tf and tf:read("*a"); if tf then tf:close() end
  check(text and text:find('["pong.lua"]', 1, true) and text:find('["pong_c2"]', 1, true), "the pictures in games/.thumbnails.lua")
  local back = thumbs.read(dir)
  check(back["pong.lua"] == enc and back["pong_c2"] == enc, "read back the same")
  local img = thumbs.image(dir, "pong.lua")
  local w, h = 0, 0
  if img then w, h = img:get_size() end
  check(img and w == 64 and h == 40, "decoded (renderer.image.decode, base64): " .. w .. " x " .. h)
  local bad = renderer.image.decode("not an image")
  check(bad == nil, "something else: no image")

  -- new games
  local pf = CView.make_game(dir, "folder", "my_world")
  check(pf and host_call("is_game " .. pf) == "yes", "a new game folder: a game (" .. tostring(pf) .. ")")
  local tt = io.open(pf .. "/objects/title/text.lua"); local title = tt and tt:read("*a"); if tt then tt:close() end
  check(title and title:find("my_world", 1, true), "named: its title")
  local pl = CView.make_game(dir, "lua", "my_game")
  local fn, lerr = loadfile(pl or "")
  check(pl and pl:match("my_game%.lua$") and fn, "a new .lua game, it loads (" .. tostring(lerr) .. ")")
  local pc = CView.make_game(dir, "c2", "my_c2")
  local cf = io.open(pc or ""); local csrc = cf and cf:read("*a"); if cf then cf:close() end
  local c2 = require "c2"
  c2.import_dir(root .. "/runtime/c2")             -- (#import "replay": as runtime/cgame.lua does)
  local k, cerr = c2.compile(csrc or "", "my_c2.c2")
  check(pc and k and csrc:find("'my_c2'", 1, true), "a new .c2 game, C² compiles it (" .. tostring(cerr) .. ")")
  local pt = CView.make_game(dir, "tl", "my_teal")
  local ph = CView.make_game(dir, "hurdy", "my_hurdy")
  check(pt and pt:match("my_teal%.tl$") and ph and ph:match("my_hurdy%.hurdy$"), "a new .tl game, a new .hurdy game: " .. tostring(pt) .. ", " .. tostring(ph))
  local again, aerr = CView.make_game(dir, "lua", "my_game")
  check(again == nil and aerr:find("already"), "a name taken: not made (" .. tostring(aerr) .. ")")
  local none = CView.make_game(dir, "lua", "a/b")
  check(none == nil, "not a name: not made")
  -- the [ + ]: games/ starts with it, its menu
  v:refresh()
  core.redraw = true
  for _ = 1, 3 do coroutine.yield() end
  local plus
  for _, hh in ipairs(v.hits or {}) do if hh.what == "plus" then plus = hh end end
  check(v:has_plus() and plus, "games/: a [ + ] tile")
  local first
  for _, hh in ipairs(v.hits or {}) do if hh.what == "tile" and (not first or hh.y < first.y or (hh.y == first.y and hh.x < first.x)) then first = hh end end
  check(plus and first and (plus.y < first.y or plus.x < first.x), "first, before the games")
  local items = {}
  for _, it in ipairs(v:plus_items()) do if it.text then items[#items + 1] = it.text end end
  check(table.concat(items, ", ") == "New game folder..., New Lua game..., New C² game..., New Teal game..., New Hurdy game..., New folder..., New file..., New asset", "its menu: " .. table.concat(items, ", "))
  local sub = dir .. "/art"                        -- (any other folder: a [ + ] too, folders and files)
  system.mkdir(sub)
  v:go(sub)
  local items2 = {}
  for _, it in ipairs(v:plus_items()) do if it.text then items2[#items2 + 1] = it.text end end
  check(v:has_plus() and table.concat(items2, ", ") == "New folder..., New file..., New asset", "another folder: a [ + ] (" .. table.concat(items2, ", ") .. ")")
  local made                                       -- (New asset > Particle editor: its starter effect.pfx, here)
  for _, it in ipairs(v:asset_items()) do if it.info == "effect.pfx" then it.command(); made = true end end
  local pfx = io.open(sub .. "/effect.pfx", "rb"); local ptext = pfx and pfx:read("*a"); if pfx then pfx:close() end
  check(made and ptext and #ptext > 10, "New asset: a plugin's starter file here (effect.pfx, " .. tostring(ptext and #ptext) .. " bytes)")
  local vn = core.root_view.root_node:get_node_for_view(v)   -- (the browser's tab to the front again: its pictures drawn)
  if vn then vn:set_active_view(v) end
  for _, f in ipairs(system.list_dir(sub) or {}) do if f ~= "." then os.remove(sub .. "/" .. f) end end   -- (art/ empty again)
  v:go(dir)

  -- a folder's previews, cached: a picture in art/, browsed, kept in art/.thumbnails.lua; games/ shows art/'s mosaic
  local src = io.open(root .. "/runtime/tests/data/thumb.jpg", "rb"); local bytes = src:read("*a"); src:close()
  local o = io.open(sub .. "/pic.jpg", "wb"); o:write(bytes); o:close()
  local serial0 = thumbs.serial(sub)               -- (its folder's tile asks before: an empty mosaic, kept by this number)
  v:go(sub)
  local t0 = system.get_time()
  repeat
    coroutine.yield(); core.redraw = true
    thumbs.flush(true)
  until system.get_file_info(sub .. "/.thumbnails.lua") or system.get_time() - t0 > 10
  local ce = thumbs.read(sub)["pic.jpg"]
  check(type(ce) == "table" and ce.w == 64 and ce.h == 40 and ce.m and system.get_file_info(sub .. "/.thumbnails.lua"), "a preview cached in art/.thumbnails.lua: " .. tostring(ce and ce.w) .. " x " .. tostring(ce and ce.h))
  check(thumbs.serial(sub) ~= serial0, "the folder's pictures written: a new serial (its mosaic made again)")
  local mo = thumbs.mosaic(sub, 4)
  check(#mo == 1, "art/'s mosaic, for its folder's tile: " .. #mo .. " picture(s)")
  v:go(dir)
  local tl
  for _, e in ipairs(v.items) do if e.name == "my_game.lua" then tl = v:tip_lines(e) end end
  local tt = {}
  for _, l in ipairs(tl or {}) do tt[#tt + 1] = l[1] end
  local tips = table.concat(tt, " | ")
  check(tips:find("A new world", 1, true) and tips:find("a Lua game", 1, true) and tips:find("lines", 1, true), "a game's tooltip: " .. tips)

  -- Play: the game here (this editor, the browser's tab kept), its file in a tab
  host_call("play_game " .. pl)
  local t0 = system.get_time()
  repeat coroutine.yield() until (host_world_file() or ""):find("my_game.lua", 1, true) or system.get_time() - t0 > 10
  for _ = 1, 10 do coroutine.yield() end
  check((host_world_file() or ""):find("my_game.lua", 1, true), "Play: the game loaded here: " .. tostring(host_world_file()))
  local has_content, has_file = false, false
  for _, view in ipairs(core.root_view.root_node:get_children()) do
    if view == v then has_content = true end
    if view.doc and view.doc.filename and view.doc.filename:find("my_game.lua", 1, true) then has_file = true end
  end
  check(has_content and has_file, "the browser's tab kept, the game's file in a tab: " .. tostring(has_content) .. ", " .. tostring(has_file))
  host_call("thumb_again " .. pl)                  -- (its picture, asked for: at 3 s of play; square)
  t0 = system.get_time()
  repeat coroutine.yield() until thumbs.read(dir)["my_game.lua"] or system.get_time() - t0 > 15
  local gi = thumbs.image(dir, "my_game.lua")
  local gw, gh = 0, 0
  if gi then gw, gh = gi:get_size() end
  check(gi and gw == gh and gw > 32 and gw <= 256, "its picture, taken playing: square, " .. gw .. " x " .. gh)

  -- the window's place (lite's workspace keeps it): told; set back only in a person's run (a test's stays as it is)
  local win = host_call("window?") or ""
  check(win:match("^%-?%d+ %-?%d+ %d+ %d+ [01]"), "the window's place: " .. win)
  print(string.format("content games: %d checks ok, %d failed", ok_n, fail_n))
  end)
  if not okt then print("content games: 0 checks ok, 1 failed: " .. tostring(errt)) end
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
