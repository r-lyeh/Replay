require "plugins.reflow"
local config = require "core.config"
local command = require "core.command"
local DocView = require "core.docview"

config.autowrap_files = { "%.md$", "%.txt$" }


local on_text_input = DocView.on_text_input

local function in_fence(doc, line)                 -- (inside a ``` code block: lines left as they are)
  local n = 0
  for l = 1, line - 1 do if doc.lines[l]:match("^%s*```") or doc.lines[l]:match("^%s*~~~") then n = n + 1 end end
  return n % 2 == 1
end

DocView.on_text_input = function(self, ...)
  local l0 = self.doc:get_selection()
  local before = #self.doc.lines[l0]               -- (its length before: wrapped only when this keystroke takes it past the limit)
  on_text_input(self, ...)

  -- early-exit if the filename does not match a file type pattern
  local filename = self.doc.filename or ""
  local matched = false
  for _, ptn in ipairs(config.autowrap_files) do
    if filename:match(ptn) then
      matched = true
      break
    end
  end
  if not matched then return end

  -- do automatic reflow on line if we're typing at the end of the line and have
  -- reached the line limit
  local line, col = self.doc:get_selection()
  local text = self.doc:get_text(line, 1, line, math.huge)
  if line == l0 and before - 1 < config.line_limit and #text >= config.line_limit and col > #text   -- (a line already long is left long:
     and not text:match("^%s*|") and not text:match("^%s*#") and not in_fence(self.doc, line) then    --  tables, headings, code too)
    command.perform("doc:select-lines")
    command.perform("reflow:reflow")
    command.perform("doc:move-to-next-char")
    command.perform("doc:move-to-previous-char")
  end
end
