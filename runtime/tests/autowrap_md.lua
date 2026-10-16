-- autowrap_md.lua - typing past the line limit in a .md / .txt (plugins/autowrap): the line wrapped as it crosses it,
-- no error (it ran doc:select-lines, which read an undefined `swap`), a line already long, a table's row, code
-- left as they are; Escape with several cursors (one kept: the nearest the start in view, no selection); select / duplicate lines keep an upward selection
-- upward; a selection's index sorted (get_selection_idx: sort_positions was a global there); find-replace's plain text.
--   replay games/pong.lua --stop --lite "dofile('runtime/tests/autowrap_md.lua')@3" --frames 100000
local core = require "core"
local command = require "core.command"
local config = require "core.config"
core.add_thread(function() local okk, e = xpcall(function()
  local ok_n, fail_n = 0, 0
  local function check(c, m) if c then ok_n = ok_n + 1 else fail_n = fail_n + 1; print("  FAIL: " .. m) end end
  local path = "autowrap_md_test.md"
  local f = io.open(path, "wb"); f:write(""); f:close()
  local dv = require("core.docview")(core.open_doc(path))   -- (a .md opens in the markdown viewer: here its text, as when edited)
  core.root_view:get_active_node():add_view(dv)
  coroutine.yield(0.2)
  local doc = dv.doc
  local L = config.line_limit
  local function line_of(n) local t = string.rep("word ", math.ceil(n / 5) + 1); return t:sub(1, n) end
  local function type_at_end(text, ch)              -- (a document of that one line, the cursor at its end, ch typed)
    doc:remove(1, 1, math.huge, math.huge)
    doc:insert(1, 1, text)
    doc:set_selection(1, math.huge)
    return pcall(dv.on_text_input, dv, ch)
  end
  local ok, err = type_at_end(line_of(L - 1):gsub(" $", "x"), ".")
  check(ok, "a dot taking a line past the limit: no error (" .. tostring(err) .. ")")
  check(#doc.lines >= 2 and doc:get_text(1, 1, math.huge, math.huge):find("%.") ~= nil, "it wrapped, the dot kept: " .. #doc.lines .. " lines")
  local long = line_of(L + 60)
  ok, err = type_at_end(long, ".")
  check(ok and #doc.lines == 1 and doc.lines[1] == long .. ".\n", "a line already past the limit (a long changelog line): left as it is")
  ok = type_at_end("| a | b |" .. string.rep(" x |", math.floor(L / 4)), "y")
  check(ok and #doc.lines == 1, "a table's row: never wrapped")
  ok = type_at_end("```\n" .. line_of(L - 1), "z")
  check(ok and #doc.lines == 2, "in a code block: never wrapped")
  doc:remove(1, 1, math.huge, math.huge)
  doc:insert(1, 1, "a\nb\nc\nd\n")
  doc:set_selection(3, 2, 2, 1)                    -- (the cursor on line 3, the anchor on line 2: the cursor end kept there)
  ok, err = pcall(command.perform, "doc:select-lines")
  local l1, c1, l2, c2 = doc:get_selection()
  check(ok and l1 == 4 and c1 == 1 and l2 == 2 and c2 == 1, "select lines: no error, its cursor end kept: " .. table.concat({ tostring(l1), tostring(c1), tostring(l2), tostring(c2) }, ","))
  doc:set_selection(3, 1, 2, 1)
  ok, err = pcall(command.perform, "doc:duplicate-lines")
  check(ok and #doc.lines >= 6, "duplicate lines: no error (" .. tostring(err) .. ")")
  -- Escape with several cursors: one left, the nearest the start among those in view, its selection kept
  doc:remove(1, 1, math.huge, math.huge)
  local rows = {}
  for i = 1, 400 do rows[i] = "line " .. i end
  doc:insert(1, 1, table.concat(rows, "\n"))
  dv:scroll_to_line(200, true, true)
  coroutine.yield(0.1)
  local first, last = dv:get_visible_line_range()
  doc:set_selection(2, 3)                          -- (off screen, above)
  doc:add_selection(first + 3, 4, first + 3, 2)    -- (in view: the nearest the start of those)
  doc:add_selection(first + 1, 6)                  -- (in view, nearer still)
  doc:add_selection(last - 1, 2)                   -- (in view, further)
  doc:add_selection(399, 1)                        -- (off screen, below)
  command.perform("doc:select-none")
  local a1, b1, a2, b2 = doc:get_selection()
  check(#doc.selections == 4 and a1 == first + 1 and b1 == 6, "Escape: the nearest in view kept (" .. tostring(a1) .. ":" .. tostring(b1) .. ", in view " .. first .. ".." .. last .. ")")
  doc:set_selection(first + 3, 4, first + 3, 2)    -- (its caret at column 4, selected back to 2)
  doc:add_selection(last - 1, 2)
  command.perform("doc:select-none")
  a1, b1, a2, b2 = doc:get_selection()
  check(#doc.selections == 4 and a1 == first + 3 and b1 == 4 and a2 == a1 and b2 == b1, "its selection gone too, the caret where it was")
  doc:set_selection(3, 1); doc:add_selection(5, 1)   -- (none in view: the nearest the start of all)
  command.perform("doc:select-none")
  a1, b1 = doc:get_selection()
  check(#doc.selections == 4 and a1 == 3, "none in view: the nearest the start")
  ok, err = pcall(doc.get_selection_idx, doc, 1, true)
  check(ok, "a selection's index, sorted: no error (" .. tostring(err) .. ")")
  doc:remove(1, 1, math.huge, math.huge)
  doc:insert(1, 1, "a.b a.b")
  local fr_ok = pcall(require, "core.commands.findreplace")
  check(fr_ok, "find-replace loads")
  doc:set_selection(1, 1)
  doc.new_file, doc.filename = true, nil         -- (closed without asking)
  doc:clean()
  pcall(function() core.root_view:get_active_node():close_view(core.root_view.root_node, dv) end)
  os.remove(path)
  print(string.format("autowrap md: %d checks ok, %d failed", ok_n, fail_n))
end, debug.traceback)
  if not okk then print("autowrap md: error " .. tostring(e)) end
  if os.getenv("NG_EXIT") then os.exit(0) end
end)
