use "collections"

class val _Library
  let pages: Set[String] val
  let site: (String | None)
  let _aliases: Map[String, String] val
  let _external: Map[String, _External] val

  new val create(
    site': (String | None),
    external: Map[String, _External] val,
    aliases: Map[String, String] val,
    pages': Set[String] val)
  =>
    pages = pages'
    site = site'
    _aliases = aliases
    _external = external

  fun _split(tqfn: String): ISize ? =>
    if tqfn.at("--index", -7) then tqfn.size().isize() - 6
    else tqfn.rfind("-")? + 1 end

  fun current(tqfn: String): String =>
    // Resolve an authored filename before checking the filtered inventory.
    try
      let split = _split(tqfn)?
      TQFN(_aliases(tqfn.substring(0, split))?, tqfn.substring(split))
    else tqfn end

  fun excluded(index: String): Bool =>
    _external.contains(index.substring(0, -6))

  fun destination(tqfn: String): (String | None) ? =>
    // A local page has no entry. An external page can have no published URL.
    let split = _split(tqfn)?
    let key: String = tqfn.substring(0, split)
    let package = _external(key)?
    match package.site
    | let base: String =>
      let page = TQFN(package.name, tqfn.substring(split))
      // The manifest doesn't say which backend published the page.
      for c in page.values() do
        if not _Route.safe(c) then return None end
      end
      base + page + "/"
    end

primitive _DocLinks
  fun apply(
    text: String,
    pages: _Pages,
    action: (_PageLinks | Array[String]))
    : String
  =>
    if not text.contains("](") then return text end
    let result = recover iso String(text.size()) end
    let blocks = _CodeBlocks
    for (i, line) in text.split("\n").pairs() do
      if i > 0 then result.push('\n') end
      if blocks(line) then result.append(line)
      else result.append(_line(line, pages, action)) end
    end
    consume result

  fun _line(line: String, pages: _Pages, action: (_PageLinks | Array[String]))
    : String
  =>
    let result = recover iso String(line.size()) end
    var start: ISize = 0
    var i: ISize = 0
    while i < line.size().isize() do
      if line.at("\\", i) then
        i = i + 2
        continue
      elseif line.at("`", i) then
        var end' = i + 1
        while line.at("`", end') do end' = end' + 1 end
        try
          i = line.find(line.substring(i, end'), end')? + (end' - i)
          continue
        end
      elseif line.at("![", i) then
        i = i + 2
        continue
      elseif line.at("[", i) then
        try
          let label = line.find("]", i + 1)?
          if not line.at("(", label + 1) then error end
          let close = line.find(")", label + 2)?
          let url: String = line.substring(label + 2, close)
          let name: String = line.substring(i + 1, label)
          let target = pages.authored(url)?
          match \exhaustive\ action
          | let missing: Array[String] =>
            if target is None then missing.push(url) end
          | let links: _PageLinks =>
            result.append(line.substring(start, i))
            match target
            | (let page: String, let suffix: String) =>
              result.append(links.authored(name, url, page, suffix))
            else
              result.append(name)
            end
          end
          start = close + 1
          i = start
          continue
        end
      end
      i = i + 1
    end
    result.append(line.substring(start))
    consume result

class _CodeBlocks
  // Each list level records its content indentation. A zero marks a quote.
  embed _levels: Array[USize] = Array[USize]
  var _fence: String = ""

  fun ref apply(line: String): Bool =>
    let body = _content(line)
    if body.at("    ") or body.at("\t") then return true end
    let trimmed: String = body.clone() .> lstrip()
    if _fence != "" then
      if trimmed.at(_fence) then
        let tail = trimmed.substring(_run(trimmed)) .> strip()
        if tail.size() == 0 then _fence = "" end
      end
      return true
    end
    if trimmed.at("~~~") or trimmed.at("```") then
      let n = _run(trimmed)
      if trimmed.at("`") and trimmed.substring(n).contains("`") then
        return false
      end
      _fence = trimmed.substring(0, n)
      return true
    end
    false

  fun ref _content(line: String): String =>
    // Match the opening containers first. Inside a fence any additional
    // quote or list markers are part of the example.
    var rest = line
    var matched: USize = 0
    for level in _levels.values() do
      let n = _spaces(rest)
      if level == 0 then
        if (n > 3) or not rest.at(">", n.isize()) then break end
        rest = _quote(rest, n)
      elseif n >= level then
        rest = rest.substring(level.isize())
      elseif n == rest.size() then
        return ""
      else
        break
      end
      matched = matched + 1
    end
    if matched < _levels.size() then
      _levels.truncate(matched)
      _fence = ""
    end
    if _fence != "" then return rest end
    while rest.size() > 0 do
      let n = _spaces(rest)
      if n > 3 then break end
      if rest.at(">", n.isize()) then
        _levels.push(0)
        rest = _quote(rest, n)
      else
        let marker = _list_marker(rest.substring(n.isize()))
        if marker == 0 then break end
        _levels.push(n + marker.usize())
        rest = rest.substring(n.isize() + marker)
      end
    end
    rest

  fun _quote(line: String, n: USize): String =>
    let skip: ISize = if line.at("> ", n.isize()) then 2 else 1 end
    line.substring(n.isize() + skip)

  fun _spaces(line: String): USize =>
    var count: USize = 0
    for c in line.values() do
      if c != ' ' then break end
      count = count + 1
    end
    count

  fun _list_marker(line: String): ISize =>
    var n: ISize = 0
    if line.at("- ") or line.at("* ") or line.at("+ ") then
      n = 1
    else
      for c in line.values() do
        if (c < '0') or (c > '9') then break end
        n = n + 1
      end
      if (n == 0) or (n > 9) or
        not (line.at(". ", n) or line.at(") ", n))
      then
        return 0
      end
      n = n + 1
    end
    let padding = _spaces(line.substring(n))
    if padding > 4 then n + 1 else n + padding.isize() end

  fun _run(text: String): ISize =>
    let marker: String = text.substring(0, 1)
    var i: ISize = 1
    while text.at(marker, i) do i = i + 1 end
    i
