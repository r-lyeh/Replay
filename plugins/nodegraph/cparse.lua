-- cparse.lua - C (and C²: .c2) read into luaparse's tree, so a .c / .c2 file is shown as a node graph (P3.1:
-- docs/C_GAMES.md). Part of the nodegraph plugin (ours). Read-only for now: the graph shows C; edits write Lua,
-- so view.lua refuses them in a C file.
--
--   local ast, err = cparse.parse(src)      -- the same shape as luaparse.parse's (its header lists the tags)
--
-- What C becomes (every node has pos / epos / line: src:sub(pos, epos) is its text):
--   a function definition       Function{name, func = Function{params, param_types, ret_type, body}} (static: LocalFunction)
--   a declaration (int a = 1, b) Local{names, types, exprs} (one a declarator: its own initializer, or none)
--   x = e; x += e; x++;          Set{targets, exprs, op}; a call: CallStat{call}; another expression: Set{targets = {}}
--   if / else if / else          If{clauses, orelse};  while: While; do ... while: Repeat; { }: Do
--   for (init; cond; step)       Fornum{var, start, stop = cond, step} when init sets one variable, else While
--   switch                       If (a clause a case: cond its value; default: orelse)
--   return / break / continue    Return / Break / Goto{label = "continue", continue = true}; goto, labels: Goto / Label
--   struct / union / enum / typedef, a prototype, #include / #import / #define / #if...: TypeDecl{kind, name}
-- Expressions: Number, String (and 'c', f"..."), Id, Binop (assignments, `?:` as op "?" with r: Binop ":"),
--   Unop (- ! ~ * & ++ --), Call (sizeof too), Index (a.b, a->b: name; a[i]: key), Paren (a cast: cast = "T"),
--   Table ({...} initializers, (T){...} literals). true / false / NULL: True / False / Nil.
-- Types are kept as text (param_types, types, ret_type), as luaparse keeps Teal's. Comments: ast.comments, a line
-- comment's text as Lua's would be (`//@node dx=4` reads as `--@node dx=4`: the graph's tags; `///` as `---`),
-- its own in .raw. A float (code outside the flow, the graph's) is a /*@float dx= dy= ... */ comment.
local M = {}

local KEYWORDS = {}
for w in ([[if else while do for switch case default return break continue goto sizeof typedef struct union enum
  static extern const volatile register inline auto restrict signed unsigned void char short int long float double
  _Bool bool _Atomic _Thread_local _Noreturn _Alignas _Alignof _Static_assert defer]]):gmatch("%S+") do KEYWORDS[w] = true end
local SPEC = {}                                    -- (what may start or be in a declaration's specifiers)
for w in ([[static extern const volatile register inline auto restrict signed unsigned void char short int long float
  double _Bool bool _Atomic _Thread_local _Noreturn struct union enum typedef]]):gmatch("%S+") do SPEC[w] = true end
local BASE = {}                                    -- (a type itself: what a name after it can't also be)
for w in ([[void char short int long float double signed unsigned _Bool bool]]):gmatch("%S+") do BASE[w] = true end
local TYPENAMES = {}                               -- (names that are types without being declared here)
for w in ([[size_t ssize_t ptrdiff_t intptr_t uintptr_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t
  uint64_t FILE va_list string rp_world rp_node c2type wchar_t time_t clock_t
  i8 i16 i32 i64 u8 u16 u32 u64 int8 int16 int32 int64 uint8 uint16 uint32 uint64 f32 f64 flt32 flt64]]):gmatch("%S+") do TYPENAMES[w] = true end
local GENERIC = { array = true, map = true, set = true }   -- (C²'s generic types: array(T), map(K, V), set(T))
local OPS = { ">>=", "<<=", "...", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "+=", "-=", "*=",
  "/=", "%=", "&=", "|=", "^=", "..", "::" }

-- tokens: { type = "name" | "keyword" | "number" | "string" | "op" | "pp" | "eof", value, pos, epos, line }
local function num_end(src, i)                     -- a number from i (1, 0x1F, 1.5e-3f, 10ull, .5) -> its last byte
  local e
  if src:match("^0[xX]", i) then
    e = select(2, src:find("^0[xX][%x%.]*", i))
    e = select(2, src:find("^[pP][%+%-]?%d+", e + 1)) or e
  else
    e = select(2, src:find("^%d*", i))
    if src:sub(e + 1, e + 1) == "." and src:sub(e + 2, e + 2) ~= "." then e = select(2, src:find("^%.%d*", e + 1)) end   -- (0..n: a range)
    e = select(2, src:find("^[eE][%+%-]?%d+", e + 1)) or e
  end
  return select(2, src:find("^[uUlLfF]*", e + 1)) or e
end

local function lex(src)
  local toks, comments = {}, {}
  local i, n, line = 1, #src, 1
  local function add(t, v, a, b) toks[#toks + 1] = { type = t, value = v, pos = a, epos = b, line = line } end
  local function lines_in(a, b) local _, c = src:sub(a, b):gsub("\n", ""); line = line + c end
  local line_start = true                          -- (only spaces since the line's start: a # is a directive)
  while i <= n do
    local c = src:sub(i, i)
    if c == "\n" then line = line + 1; i = i + 1; line_start = true
    elseif c:match("%s") then i = i + 1
    elseif src:sub(i, i + 1) == "//" then
      local e = src:find("\n", i, true) or n + 1
      local raw = src:sub(i, e - 1)                -- (its text as the graph reads Lua's: // -> --, /// -> ---: the same
      local text = raw:gsub("^//", "--", 1):gsub("^%-%-/", "---", 1)   --  length, so its tags, //@node, read as --@node)
      comments[#comments + 1] = { text = text, raw = raw, pos = i, epos = e - 1, line = line }
      i = e
    elseif src:sub(i, i + 1) == "/*" then
      local _, e = src:find("*/", i + 2, true)
      e = e or n
      comments[#comments + 1] = { text = src:sub(i, e), pos = i, epos = e, line = line }
      lines_in(i, e)
      i = e + 1
    elseif c == "#" and line_start then            -- a directive: to its line's end (backslashes continue it)
      local a, e = i, i
      while true do
        local nl = src:find("\n", e, true) or n + 1
        e = nl
        if src:sub(nl - 1, nl - 1) ~= "\\" or nl > n then break end
        e = nl + 1
      end
      local text = src:sub(a, e - 1)
      add("pp", text, a, e - 1)
      lines_in(a, e - 1)
      i = e
    else
      line_start = false
      local s, e = src:find("^[%a_][%w_]*", i)
      if s then
        local w = src:sub(s, e)
        if (w == "f" or w == "L" or w == "u8" or w == "u" or w == "U") and src:sub(e + 1, e + 1) == '"' then   -- f"...", L"..."
          i = e + 1
        else
          add(KEYWORDS[w] and "keyword" or "name", w, s, e)
          i = e + 1
          goto continue
        end
      end
      c = src:sub(i, i)
      if c == '"' or c == "'" then
        local a = s or i
        local j = i + 1
        while j <= n do
          local d = src:sub(j, j)
          if d == "\\" then j = j + 2
          elseif d == c then break
          elseif d == "\n" then break
          else j = j + 1 end
        end
        add(c == '"' and "string" or "char", src:sub(a, j), a, j)
        i = j + 1
      else
        if c:match("%d") or (c == "." and src:sub(i + 1, i + 1):match("%d")) then s, e = i, num_end(src, i) else s = nil end
        if s then
          add("number", src:sub(s, e), s, e)
          i = e + 1
        else
          local op
          for _, o in ipairs(OPS) do if src:sub(i, i + #o - 1) == o then op = o; break end end
          op = op or c
          add("op", op, i, i + #op - 1)
          i = i + #op
        end
      end
    end
    ::continue::
  end
  toks[#toks + 1] = { type = "eof", value = "<eof>", pos = n + 1, epos = n, line = line }
  return toks, comments
end
M.lex = lex

function M.parse(src)
  local ok, toks, comments = pcall(lex, src)
  if not ok then return nil, tostring(toks) end
  local p = 1
  local types = {}                                 -- (the file's own type names: struct / union / enum / typedef)
  for k, t in ipairs(toks) do                      -- (looked for first: a type may be used before its declaration)
    if t.type == "keyword" and (t.value == "struct" or t.value == "union" or t.value == "enum") and toks[k + 1].type == "name" then
      types[toks[k + 1].value] = true
    elseif t.type == "keyword" and t.value == "typedef" then
      local depth, j = 0, k + 1                    -- (its name: the last name before its ';' at depth 0)
      local last
      while toks[j] and toks[j].type ~= "eof" do
        local v = toks[j].value
        if v == "{" or v == "(" or v == "[" then depth = depth + 1
        elseif v == "}" or v == ")" or v == "]" then depth = depth - 1
        elseif v == ";" and depth == 0 then break
        elseif toks[j].type == "name" and depth == 0 then last = v
        elseif toks[j].type == "name" and depth == 1 and toks[j - 1].value == "*" and toks[j - 2].value == "(" then last = v end
        j = j + 1
      end
      if last then types[last] = true end
    end
  end
  local function fail(msg, t)
    t = t or toks[p]
    error({ line = t.line, msg = msg .. " near '" .. tostring(t.value) .. "'" }, 0)
  end
  local function is(v, k) local t = toks[p + (k or 0)]; return t and (t.type == "op" or t.type == "keyword") and t.value == v end
  local function accept(v) if is(v) then p = p + 1; return toks[p - 1] end end
  local function expect(v, what) local t = accept(v); if not t then fail("'" .. v .. "' expected" .. (what or "")) end; return t end
  local function node(tag, first, t) t = t or {}; t.tag, t.pos, t.line = tag, first.pos, first.line; return t end
  local function finish(n) n.epos = toks[p - 1].epos; return n end
  local function is_type_name(t) return t and t.type == "name" and (types[t.value] or TYPENAMES[t.value]) end
  local function skip_attrs()                      -- C²'s [[export]], [[persist]]...
    while is("[") and is("[", 1) do
      local depth = 0
      repeat
        if is("[") then depth = depth + 1 elseif is("]") then depth = depth - 1 end
        p = p + 1
      until depth == 0 or toks[p].type == "eof"
    end
  end
  local function skip_group(open, close)           -- (balanced: from `open` past its `close`)
    local depth = 0
    repeat
      if is(open) then depth = depth + 1 elseif is(close) then depth = depth - 1 end
      if toks[p].type == "eof" then fail("'" .. close .. "' expected") end
      p = p + 1
    until depth == 0
  end

  -- does a declaration start here? (its specifiers, then a declarator)
  local function starts_decl(k, top)             -- (top: outside functions, `T *f(...)` is a function's)
    k = k or 0
    local t = toks[p + k]
    if t.type == "keyword" and SPEC[t.value] then return true end
    if is("[", k) and is("[", k + 1) then return true end
    if t.type ~= "name" then return false end
    local n1 = toks[p + k + 1]
    if is_type_name(t) and (n1.type == "name" or (n1.value == "*" and n1.type == "op") or n1.value == "(" and false) then return true end
    if n1.type == "name" then return true end      -- (`T x`: two names, a type and a name)
    if GENERIC[t.value] and n1.value == "(" then   -- (C²'s `map(K, V) m;`: the group, then a name)
      local j, d = k + 1, 0
      repeat
        local v = toks[p + j]
        if v.type == "eof" then return false end
        if v.value == "(" then d = d + 1 elseif v.value == ")" then d = d - 1 end
        j = j + 1
      until d == 0
      while toks[p + j].value == "*" do j = j + 1 end
      return toks[p + j].type == "name"
    end
    if n1.value == "*" then                        -- `T *x =` / `T **x;`: a pointer declared (not a product)
      local j = k + 1
      while toks[p + j].value == "*" do j = j + 1 end
      local nm, after = toks[p + j], toks[p + j + 1]
      return nm.type == "name" and after and (after.value == "=" or after.value == ";" or after.value == "," or after.value == "[" or after.value == ")"
                                               or (top and after.value == "("))
             and (is_type_name(t) or after.value ~= ")")
    end
    if n1.value == "(" and false then return true end
    return false
  end

  local expr, assign_expr, statement, block, initializer

  -- a type's text: specifiers (struct X { ... } skipped whole), then pointers: for casts and sizeof
  local function type_text()
    local a = toks[p]
    skip_attrs()
    local any, base = false, false
    while true do
      local t = toks[p]
      if t.type == "keyword" and (t.value == "struct" or t.value == "union" or t.value == "enum") then
        p = p + 1
        if toks[p].type == "name" then p = p + 1 end
        if is("{") then skip_group("{", "}") end
        any, base = true, true
      elseif t.type == "keyword" and SPEC[t.value] then p = p + 1; any = true; base = base or BASE[t.value]
      elseif t.type == "name" and not base and (is_type_name(t) or toks[p + 1].type == "name" or toks[p + 1].value == "*" or toks[p + 1].value == ")") then
        p = p + 1; any, base = true, true
        if is("(") and GENERIC[t.value] then skip_group("(", ")") end   -- (C²'s array(int), map(K, V), set(T))
      else break end
    end
    while is("*") or is("const") or is("volatile") or is("restrict") do p = p + 1 end
    if any and is("(") and is("*", 1) and (is(")", 2) or is("*", 2)) then   -- void (*)(void *): a function pointer's type
      skip_group("(", ")")
      if is("(") then skip_group("(", ")") end
    end
    if is("[") then skip_group("[", "]") end
    if not any then return nil end
    local text = src:sub(a.pos, toks[p - 1].epos)
    return text
  end

  -- '(' at p: a type in parentheses (a cast, sizeof's)? -> its text, past the ')'
  local function paren_type()
    if not is("(") then return nil end
    local save = p
    p = p + 1
    local t = toks[p]
    local looks = (t.type == "keyword" and SPEC[t.value]) or is_type_name(t) or
                  (t.type == "name" and (toks[p + 1].value == "*" and (toks[p + 2].value == ")" or toks[p + 2].value == "*"))) or
                  (t.type == "name" and toks[p + 1].value == ")" and toks[p + 2].value == "{")   -- (T){...}: T a type, unknown or not
    if not looks then p = save; return nil end
    local text = type_text()
    if not text or not is(")") then p = save; return nil end
    p = p + 1
    return text
  end

  local function args_list()
    local args = {}
    expect("(")
    if not is(")") then
      repeat args[#args + 1] = assign_expr() until not accept(",")
    end
    expect(")")
    return args
  end

  local function primary()
    local t = toks[p]
    if t.type == "number" then p = p + 1; return finish(node("Number", t, { raw = t.value })) end
    if t.type == "string" then                     -- ("a" "b": one string)
      p = p + 1
      while toks[p].type == "string" do p = p + 1 end
      return finish(node("String", t, { raw = src:sub(t.pos, toks[p - 1].epos) }))
    end
    if t.type == "char" then p = p + 1; return finish(node("Number", t, { raw = t.value, char = true })) end
    if t.type == "name" then
      p = p + 1
      if t.value == "true" then return finish(node("True", t)) end
      if t.value == "false" then return finish(node("False", t)) end
      if t.value == "NULL" or t.value == "nullptr" then return finish(node("Nil", t)) end
      return finish(node("Id", t, { name = t.value }))
    end
    if is("(") then
      p = p + 1
      local e = expr()
      expect(")")
      return finish(node("Paren", t, { e = e }))
    end
    if is("{") then return initializer() end
    fail("an expression expected")
  end

  local function postfix(e, first)
    while true do
      local t = toks[p]
      if is("(") then e = finish(node("Call", first, { fn = e, args = args_list() }))
      elseif is("[") then
        p = p + 1
        local k = expr()
        expect("]")
        e = finish(node("Index", first, { obj = e, key = k }))
      elseif is(".") or is("->") then
        p = p + 1
        local nm = toks[p]
        if nm.type ~= "name" and nm.type ~= "keyword" then fail("a field's name expected") end
        p = p + 1
        e = finish(node("Index", first, { obj = e, name = nm.value, arrow = t.value == "->" }))
      elseif is("++") or is("--") then
        p = p + 1
        e = finish(node("Unop", first, { op = t.value, e = e, postfix = true }))
      else return e end
    end
  end

  local function unary()
    local t = toks[p]
    if is("-") or is("+") or is("!") or is("~") or is("*") or is("&") or is("++") or is("--") then
      p = p + 1
      local e = unary()
      return finish(node("Unop", t, { op = t.value, e = e }))
    end
    if is("sizeof") or is("_Alignof") then
      p = p + 1
      local ty = paren_type()
      if ty then return finish(node("Call", t, { fn = { tag = "Id", name = t.value, pos = t.pos, epos = t.epos, line = t.line }, args = {}, type_arg = ty })) end
      local e = unary()
      return finish(node("Call", t, { fn = { tag = "Id", name = t.value, pos = t.pos, epos = t.epos, line = t.line }, args = { e } }))
    end
    if is("(") then
      local ty = paren_type()
      if ty then
        if is("{") then                            -- (T){ ... }: a compound literal
          local tb = initializer()
          tb.pos, tb.line, tb.cast = t.pos, t.line, ty
          return postfix(tb, t)
        end
        local e = unary()
        return finish(node("Paren", t, { e = e, cast = ty }))
      end
    end
    return postfix(primary(), t)
  end

  local PREC = { ["*"] = 13, ["/"] = 13, ["%"] = 13, ["+"] = 12, ["-"] = 12, [".."] = 11, ["<<"] = 11, [">>"] = 11,
    ["<"] = 10, [">"] = 10, ["<="] = 10, [">="] = 10, ["=="] = 9, ["!="] = 9, ["&"] = 8, ["^"] = 7, ["|"] = 6,
    ["&&"] = 5, ["||"] = 4 }
  local function binary(limit)
    local first = toks[p]
    local e = unary()
    while true do
      local t = toks[p]
      local pr = t.type == "op" and PREC[t.value]
      if not pr or pr <= limit then break end
      p = p + 1
      local r = binary(pr)
      e = finish(node("Binop", first, { op = t.value, l = e, r = r }))
    end
    return e
  end
  local ASSIGN = { ["="] = true, ["+="] = true, ["-="] = true, ["*="] = true, ["/="] = true, ["%="] = true,
    ["&="] = true, ["|="] = true, ["^="] = true, ["<<="] = true, [">>="] = true }
  assign_expr = function()
    local first = toks[p]
    local c = binary(3)
    if is("?") then
      p = p + 1
      local a = expr()
      local mid = toks[p]
      expect(":")
      local b = assign_expr()
      local r = node("Binop", mid, { op = ":", l = a, r = b }); r.pos = a.pos; r.epos = b.epos
      return finish(node("Binop", first, { op = "?", l = c, r = r }))
    end
    local t = toks[p]
    if t.type == "op" and ASSIGN[t.value] then
      p = p + 1
      local r = assign_expr()
      return finish(node("Binop", first, { op = t.value, l = c, r = r }))
    end
    return c
  end
  expr = function()
    local first = toks[p]
    local e = assign_expr()
    while is(",") do                               -- (the comma operator)
      p = p + 1
      local r = assign_expr()
      e = finish(node("Binop", first, { op = ",", l = e, r = r }))
    end
    return e
  end
  initializer = function()                          -- { a, .x = b, [2] = c, { ... } }
    local first = expect("{")
    local n = node("Table", first, { fields = {} })
    while not is("}") do
      local f = { pos = toks[p].pos }              -- (where it starts: removing it)
      if is(".") and toks[p + 1].type == "name" and is("=", 2) then
        f.name, f.name_pos = toks[p + 1].value, { toks[p + 1].pos, toks[p + 1].epos }
        p = p + 3
      elseif is("[") then
        local save = p
        p = p + 1
        local k = assign_expr()
        if accept("]") and accept("=") then f.key = k else p = save end
      end
      f.value = is("{") and initializer() or assign_expr()
      n.fields[#n.fields + 1] = f
      if not accept(",") then break end
    end
    expect("}")
    return finish(n)
  end

  -- a declarator after the specifiers: its name, its text's span, a function's parameters
  local function declarator()
    local stars = 0
    while is("*") or is("const") or is("volatile") or is("restrict") do if is("*") then stars = stars + 1 end; p = p + 1 end
    local name_t, params
    if is("(") and is("*", 1) then                 -- (*f)(args): a function pointer
      p = p + 1
      while is("*") do p = p + 1 end
      name_t = toks[p]
      if name_t.type ~= "name" then fail("a name expected") end
      p = p + 1
      while is("[") do skip_group("[", "]") end
      expect(")")
      if is("(") then skip_group("(", ")") end
    else
      name_t = toks[p]
      if name_t.type ~= "name" then fail("a name expected") end
      p = p + 1
    end
    if is("(") then                                -- a function: its parameters
      params = { names = {}, pos = {}, types = {}, decl = {}, lpos = toks[p].pos }   -- (decl: each one's whole text, its type too)
      p = p + 1
      if not is(")") then
        repeat
          if accept("...") then params.vararg = true; break end
          local a = toks[p]
          skip_attrs()
          local ty_start = p
          type_text()                              -- (its type; then its name, if any)
          local nm
          if is("(") and is("*", 1) then           -- void (*fn)(void *): a function pointer parameter
            p = p + 1
            while is("*") do p = p + 1 end
            if toks[p].type == "name" then nm = toks[p]; p = p + 1 end
            expect(")")
          elseif toks[p].type == "name" then nm = toks[p]; p = p + 1 end
          if is("(") then skip_group("(", ")") end   -- (a function pointer parameter's rest)
          while is("[") do skip_group("[", "]") end
          if is("=") then p = p + 1; assign_expr() end   -- (C²'s defaults)
          if nm then
            params.names[#params.names + 1] = nm.value
            params.pos[#params.names] = { nm.pos, nm.epos }
            params.decl[#params.names] = { a.pos, toks[p - 1].epos }
            params.types[#params.names] = src:sub(toks[ty_start].pos, nm.pos - 1):gsub("%s+$", "")
          elseif not (toks[ty_start].value == "void" and is(")")) then
            params.names[#params.names + 1] = "_" .. #params.names + 1
            params.pos[#params.names] = { a.pos, toks[p - 1].epos }
            params.decl[#params.names] = { a.pos, toks[p - 1].epos }
            params.types[#params.names] = src:sub(a.pos, toks[p - 1].epos)
          end
        until not accept(",")
      end
      params.epos = expect(")").epos
    end
    while is("[") do skip_group("[", "]") end
    return name_t, params, stars
  end

  -- a declaration (specifiers, declarators) at p: a function definition, a prototype, variables, a type
  local function declaration(first, top)
    skip_attrs()
    local spec_a = p
    local is_static, is_typedef, kind, tname = false, false, nil, nil
    local sbody                                    -- (a struct / union defined here: its body's fields)
    local function struct_fields(lb, rb)           -- the declarations between { and }: { name, type, name_pos, decl, ... }
      local save = p
      local out = {}
      local ok = pcall(function()
        p = lb + 1
        while p < rb do
          local a = toks[p]
          local ty = type_text()
          if not ty then error("not a field") end
          local names = {}
          repeat
            local stars = 0
            while is("*") do stars = stars + 1; p = p + 1 end
            local nm = toks[p]
            if nm.type ~= "name" then error("a field's name") end
            p = p + 1
            while is("[") do skip_group("[", "]") end
            if accept(":") then assign_expr() end    -- (a bit field's width)
            names[#names + 1] = { nm = nm, stars = stars }
          until not accept(",")
          local semi = expect(";")
          for k, x in ipairs(names) do
            out[#out + 1] = { name = x.nm.value, type = ty .. string.rep("*", x.stars), name_pos = { x.nm.pos, x.nm.epos },
                              decl = { a.pos, semi.epos }, type_pos = { a.pos, toks[p - 1].pos }, nth = k, of = #names,
                              type_text = ty }
          end
        end
      end)
      p = save
      return ok and out or nil
    end
    local function specifiers()
      local base = false                           -- (its type seen: a name after it is what's declared)
      while true do
        local t = toks[p]
        if is("[") and is("[", 1) then skip_attrs()
        elseif t.type == "keyword" and (t.value == "struct" or t.value == "union" or t.value == "enum") then
          p = p + 1
          local nm = toks[p].type == "name" and toks[p].value
          if nm then p = p + 1 end
          if is("{") then
            local lb = p
            skip_group("{", "}")
            kind, tname = t.value, nm or "(anonymous)"
            if t.value ~= "enum" then sbody = { lpos = toks[lb].pos, rpos = toks[p - 1].pos, fields = struct_fields(lb, p - 1), kind = t.value, struct_tag = nm } end
          end
          base = true
        elseif t.type == "keyword" and SPEC[t.value] then
          if t.value == "static" then is_static = true end
          if t.value == "typedef" then is_typedef = true end
          p = p + 1; base = base or BASE[t.value]
        elseif t.type == "name" and not base then
          p = p + 1; base = true
          if is("(") and GENERIC[t.value] then skip_group("(", ")") end
        else break end
      end
    end
    specifiers()
    local spec_text = src:sub(toks[spec_a].pos, toks[p - 1].epos)
    local spec_epos = toks[p - 1].epos             -- (where its type ends: void -> a type, collapse_to_function's)
    if is(";") then                                -- struct X { ... }; enum { ... };
      p = p + 1
      return finish(node("TypeDecl", first, { kind = kind or "type", name = tname or spec_text, body = sbody }))
    end
    if is_typedef then                             -- typedef ...: a type, its name last
      local nm
      repeat local t = declarator(); nm = t.value until not accept(",")
      expect(";")
      types[nm] = true
      return finish(node("TypeDecl", first, { kind = "typedef", name = nm, body = sbody }))
    end
    local name_t, params, stars = declarator()
    if params and is("{") then                     -- a function definition
      local f = node("Function", first, { params = params.names, param_pos = params.pos, param_types = params.types,
                                         vararg = params.vararg, params_epos = params.epos,
                                         param_decl = params.decl, params_lpos = params.lpos,
                                         spec_pos = { toks[spec_a].pos, spec_epos }, name = name_t.value,
                                         ret_type = spec_text .. string.rep("*", stars) })
      f.body = block()
      finish(f)
      f.named = true
      local tag = is_static and "LocalFunction" or "Function"
      return finish(node(tag, first, { name = name_t.value, name_pos = { name_t.pos, name_t.epos }, method = false, func = f, tag2 = "stat" }))
    end
    if params and (is(";") or is(",")) and top then   -- a prototype
      while accept(",") do declarator() end
      expect(";")
      return finish(node("TypeDecl", first, { kind = "prototype", name = name_t.value, name_pos = { name_t.pos, name_t.epos } }))
    end
    local n = node("Local", first, { names = {}, name_pos = {}, attribs = {}, exprs = {}, types = {}, c_decl = true })
    while true do                                  -- (each declarator: its name; its initializer, if any)
      n.names[#n.names + 1] = name_t.value
      n.name_pos[#n.names] = { name_t.pos, name_t.epos }
      n.types[#n.names] = spec_text .. string.rep("*", stars)
      if accept("=") then n.exprs[#n.names] = is("{") and initializer() or assign_expr() end
      if not accept(",") then break end
      name_t, params, stars = declarator()
    end
    expect(";")
    local ex, k = {}, 0                            -- (Lua's exprs are positional: the initialized ones, in order)
    for i = 1, #n.names do if n.exprs[i] then k = k + 1; ex[k] = n.exprs[i] end end
    if k == #n.names or k == 0 then n.exprs = ex else n.exprs = ex; n.partial = true end
    return finish(n)
  end

  local function simple_stmt(first, e)              -- an expression statement -> Set / CallStat
    if e.tag == "Call" then return finish(node("CallStat", first, { call = e })) end
    if e.tag == "Binop" and ASSIGN[e.op] then
      return finish(node("Set", first, { targets = { e.l }, exprs = { e.r }, op = e.op }))
    end
    if e.tag == "Unop" and (e.op == "++" or e.op == "--") then
      return finish(node("Set", first, { targets = { e.e }, exprs = { e }, op = e.op }))
    end
    return finish(node("Set", first, { targets = {}, exprs = { e } }))
  end

  local function body_of()                         -- a statement as a block (if (c) x;: a block of one)
    if is("{") then return block() end
    local first = toks[p]
    local b = node("Block", first, { stmts = {} })
    local s = statement()
    if s then b.stmts[1] = s end
    return finish(b)
  end

  statement = function(top)
    local first = toks[p]
    if accept(";") then return nil end
    if first.type == "pp" then                     -- #include, #define, #if...: its text
      p = p + 1
      local w, rest = first.value:match("^#%s*(%a+)%s*(.-)%s*$")
      return finish(node("TypeDecl", first, { kind = "#" .. (w or ""), name = (rest or ""):gsub("%s+", " "):sub(1, 60), directive = true }))
    end
    if is("{") then return finish(node("Do", first, { body = block() })) end
    if accept("if") then
      local n = node("If", first, { clauses = {} })
      expect("("); local c = expr(); expect(")")
      n.clauses[1] = { cond = c, body = body_of() }
      while is("else") do
        local t = toks[p]
        p = p + 1
        if accept("if") then
          expect("("); local c2 = expr(); expect(")")
          n.clauses[#n.clauses + 1] = { cond = c2, body = body_of(), line = t.line, pos = t.pos }
        else n.orelse = body_of(); n.else_line = t.line; break end
      end
      return finish(n)
    end
    if accept("while") then
      expect("("); local c = expr(); expect(")")
      return finish(node("While", first, { cond = c, body = body_of() }))
    end
    if accept("do") then
      local b = body_of()
      expect("while"); expect("("); local c = expr(); expect(")"); expect(";")
      return finish(node("Repeat", first, { body = b, cond = c, c_do = true }))
    end
    if accept("for") then
      expect("(")
      do                                           -- C²'s for-each: for (T x : items), for (auto *e : map)
        local j, d, colon = p, 0, nil
        while true do
          local v = toks[j]
          if v.type == "eof" then break end
          if v.type == "op" or v.type == "keyword" or v.type == "name" then
            if v.value == "(" or v.value == "[" or v.value == "{" then d = d + 1
            elseif v.value == ")" or v.value == "]" or v.value == "}" then
              if d == 0 then break end
              d = d - 1
            elseif d == 0 and (v.value == ";" or v.value == "?") then break
            elseif d == 0 and v.value == ":" then colon = j; break end
          end
          j = j + 1
        end
        if colon and toks[colon - 1].type == "name" then
          local nm = toks[colon - 1]
          p = colon + 1
          local e = expr()
          expect(")")
          local b = body_of()
          return finish(node("Forin", first, { names = { nm.value }, names_pos = { { nm.pos, nm.epos } }, exprs = { e }, body = b, c_foreach = true }))
        end
      end
      local var, var_pos, start, init
      if not is(";") then
        if starts_decl() then
          init = declaration(toks[p])             -- (takes its ';')
          if init.tag == "Local" and #init.names == 1 then var, var_pos, start = init.names[1], init.name_pos[1], init.exprs[1] end
        else
          local e = expr()
          expect(";")
          if e.tag == "Binop" and e.op == "=" and e.l.tag == "Id" then var, var_pos, start = e.l.name, { e.l.pos, e.l.epos }, e.r end
          init = e
        end
      else p = p + 1 end
      local cond = not is(";") and expr() or nil
      expect(";")
      local step = not is(")") and expr() or nil
      expect(")")
      local b = body_of()
      if var then
        return finish(node("Fornum", first, { var = var, var_pos = var_pos, start = start or { tag = "Nil", pos = first.pos, epos = first.epos, line = first.line },
          stop = cond or { tag = "True", pos = first.pos, epos = first.epos, line = first.line }, step = step, body = b, c_for = true }))
      end
      return finish(node("While", first, { cond = cond or { tag = "True", pos = first.pos, epos = first.epos, line = first.line }, body = b, c_for = true, init = init, step = step }))
    end
    if accept("switch") then
      expect("("); local v = expr(); expect(")")
      expect("{")
      local n = node("If", first, { clauses = {}, c_switch = true, subject = v })
      local cur
      while not is("}") do
        local t = toks[p]
        if accept("case") then
          local c = binary(3)                     -- (case 1 ... 3: a range, GNU's)
          if accept("...") then binary(3) end
          expect(":")
          cur = finish(node("Block", t, { stmts = {} }))
          n.clauses[#n.clauses + 1] = { cond = c, body = cur, line = t.line, pos = t.pos }
        elseif accept("default") then
          expect(":")
          cur = finish(node("Block", t, { stmts = {} }))
          n.orelse = cur; n.else_line = t.line
        else
          if not cur then fail("'case' expected") end
          local s = statement()
          if s then cur.stmts[#cur.stmts + 1] = s end
          cur.epos = toks[p - 1].epos
        end
      end
      expect("}")
      if #n.clauses == 0 then n.clauses[1] = { cond = v, body = n.orelse or node("Block", first, { stmts = {} }) } end
      return finish(n)
    end
    if accept("return") then
      local n = node("Return", first, { exprs = {} })
      if not is(";") then n.exprs[1] = expr() end
      expect(";")
      return finish(n)
    end
    if accept("break") then expect(";"); return finish(node("Break", first)) end
    if accept("continue") then expect(";"); return finish(node("Goto", first, { label = "continue", continue = true })) end   -- (no label: its loop's next turn)
    if accept("goto") then
      local t = toks[p]; p = p + 1; expect(";")
      return finish(node("Goto", first, { label = t.value }))
    end
    if accept("defer") then                        -- C²: defer x; (its statement, run at the scope's end)
      local s = statement()
      return finish(node("Do", first, { body = { tag = "Block", stmts = { s }, pos = s and s.pos or first.pos, epos = s and s.epos or first.epos, line = first.line }, defer = true }))
    end
    if first.type == "name" and is(":", 1) and not is(":", 2) then   -- label:
      p = p + 2
      return finish(node("Label", first, { name = first.value }))
    end
    if starts_decl(0, top) then return declaration(first, top) end
    local e = expr()
    expect(";")
    return simple_stmt(first, e)
  end

  block = function()
    local first = expect("{")
    local b = node("Block", first, { stmts = {} })
    while not is("}") do
      if toks[p].type == "eof" then fail("'}' expected (to close '{' at line " .. first.line .. ")") end
      local s = statement()
      if s then b.stmts[#b.stmts + 1] = s end
    end
    p = p + 1
    return finish(b)
  end

  local ok2, res = pcall(function()
    local first = toks[1]
    local body = node("Block", first, { stmts = {} })
    while toks[p].type ~= "eof" do
      local s = statement(true)
      if s then body.stmts[#body.stmts + 1] = s end
    end
    body.epos = #src
    return body
  end)
  if not ok2 then
    return nil, type(res) == "table" and ("line " .. res.line .. ": " .. res.msg) or tostring(res)
  end
  return { tag = "Chunk", body = res, comments = comments, pos = 1, epos = #src, line = 1, src = src, types = {}, lang = "c" }
end

function M.walk(n, fn, parent)                     -- (as luaparse.walk)
  if type(n) ~= "table" then return end
  if n.tag then fn(n, parent) end
  for k, v in pairs(n) do
    if k ~= "src" and k ~= "comments" and type(v) == "table" then
      if v.tag then M.walk(v, fn, n)
      else for _, x in pairs(v) do if type(x) == "table" then M.walk(x, fn, n) end end end
    end
  end
end
return M
