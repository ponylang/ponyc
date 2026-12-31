use "collections"

class val _Library
  let site: (String | None)
  let _aliases: Map[String, String] val
  let _external: Map[String, _External] val

  new val create(
    site': (String | None),
    external: Map[String, _External] val,
    aliases: Map[String, String] val)
  =>
    site = site'
    _aliases = aliases
    _external = external

  fun destination(tqfn: String, authored: Bool = false): (String | None) ? =>
    """
    Return a new filename for a renamed local page, a URL for a published
    page or None for an excluded page without a URL. Raise an error if the
    link needs no change.
    """
    let split =
      if tqfn.at("--index", -7) then tqfn.size().isize() - 6
      else tqfn.rfind("-")? + 1 end
    var key: String = tqfn.substring(0, split)
    if authored then
      try
        let page = _aliases(key)?
        key = TQFN(page, "")
        if not _external.contains(key) then
          return TQFN(page, tqfn.substring(split)) + ".md"
        end
      end
    end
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

class val _LibraryLinks is LinkFormat
  let _format: LinkFormat
  let _library: _Library

  new val create(format: LinkFormat, library: _Library) =>
    _format = format
    _library = library

  fun link(name: String, tqfn: String): String =>
    try
      match _library.destination(tqfn)?
      | let url: String if _format isnt InfoLinkFormat =>
        "[" + name + "](" + url + ")"
      else
        name
      end
    else
      _format.link(name, tqfn)
    end

  fun open_bracket(): String => _format.open_bracket()
  fun close_bracket(): String => _format.close_bracket()
  fun capability(name: String): String => _format.capability(name)

primitive _DocLinks
  fun apply(text: String, library: (_Library | None)): String =>
    if not text.contains("](") then return text end
    match library
    | let lib: _Library =>
      let result = recover iso String(text.size()) end
      var fence: String = ""
      for (i, line) in text.split("\n").pairs() do
        if i > 0 then result.push('\n') end
        let trimmed: String = line.clone() .> lstrip()
        if fence != "" then
          result.append(line)
          if trimmed.at(fence) then
            let rest = trimmed.substring(_run(trimmed)) .> strip()
            if rest.size() == 0 then fence = "" end
          end
        elseif trimmed.at("~~~") or trimmed.at("```") then
          fence = trimmed.substring(0, _run(trimmed))
          result.append(line)
        elseif line.at("    ") or line.at("\t") then
          result.append(line)
        else
          result.append(_line(line, lib))
        end
      end
      consume result
    else
      text
    end

  fun _run(text: String): ISize =>
    let marker: String = text.substring(0, 1)
    var i: ISize = 1
    while text.at(marker, i) do i = i + 1 end
    i

  fun _line(line: String, lib: _Library): String =>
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
      elseif line.at("[", i) and ((i == 0) or not line.at("!", i - 1)) then
        try
          let label = line.find("]", i + 1)?
          if not line.at("(", label + 1) then error end
          let close = line.find(")", label + 2)?
          let url: String = line.substring(label + 2, close)
          let path = url.split("#?", 2)(0)?
          let page: String =
            if path.at("./") then path.substring(2) else path end
          if (not page.at(".md", -3)) or page.contains("/") then error end
          let target = lib.destination(page.substring(0, -3), true)?
          result.append(line.substring(start, i))
          match target
          | let base: String =>
            result.append(line.substring(i, label + 2))
            result.append(base)
            result.append(url.substring(path.size().isize()))
            result.push(')')
          else
            result.append(line.substring(i + 1, label))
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
