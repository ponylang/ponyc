use "collections"

primitive _Targets
  fun apply(program: DocProgram box, private': Bool): _Pages =>
    let pages = recover iso Set[String] end
    for mod in program.modules.values() do
      pages.set(TQFN(mod.page_name, "-index"))
      for e in mod.public_types.values() do pages.set(e.tqfn) end
      if private' then
        for e in mod.private_types.values() do pages.set(e.tqfn) end
      end
    end
    _Pages(consume pages, program._project(), program._index())

class val _Pages
  let implementors: _Matches
  let _library: (_Library | None)
  let _pages: Set[String] val

  new val create(
    pages: Set[String] val,
    library: (_Library | None),
    matches: _Matches)
  =>
    implementors = matches
    _library = library
    _pages = pages

  fun local(page: String): Bool => _pages.contains(page)

  fun _exists(tqfn: String): Bool =>
    if _pages.contains(tqfn) then return true end
    match _library
    | let lib: _Library => lib.pages.contains(tqfn)
    else false end

  fun destination(tqfn: String): (String | None) =>
    if not _exists(tqfn) then return None end
    match _library
    | let lib: _Library => try return lib.destination(tqfn)? end
    end
    tqfn

  // Ordinary Markdown raises an error. A missing API page returns None.
  fun authored(url: String): ((String, String) | None) ? =>
    let path = url.split("#?", 2)(0)?
    let page: String = if path.at("./") then path.substring(2) else path end
    if (not page.at(".md", -3)) or page.contains("/") or page.contains(":")
    then
      error
    end
    let old: String = page.substring(0, -3)
    if not old.at("--index", -7) then
      let split = old.rfind("-")?
      let start = split + (if old.at("_", split + 1) then 2 else 1 end)
      let c = old(start.usize())?
      if (split == 0) or (c < 'A') or (c > 'Z') then error end
      for byte in old.substring(start + 1).values() do
        if not (((byte >= 'a') and (byte <= 'z')) or
          ((byte >= 'A') and (byte <= 'Z')) or
          ((byte >= '0') and (byte <= '9')))
        then
          error
        end
      end
    end
    let target =
      match _library
      | let lib: _Library => lib.current(old)
      else old
      end
    match destination(target)
    | let page': String => (page', url.substring(path.size().isize()))
    else
      if not old.at("--index", -7) then
        let key: String = old.substring(0, old.rfind("-")? + 1)
        if not _known_module(key) then error end
      end
      None
    end

  fun _known_module(key: String): Bool =>
    match _library
    | let lib: _Library =>
      let index = lib.current(key + "-index")
      _pages.contains(index) or lib.excluded(index)
    else
      _pages.contains(key + "-index")
    end

class val _PageLinks is LinkFormat
  let pages: _Pages
  let _format: LinkFormat

  new val create(pages': _Pages, format: LinkFormat) =>
    pages = pages'
    _format = format

  fun link(name: String, tqfn: String): String =>
    match pages.destination(tqfn)
    | let dest: String =>
      if pages.local(dest) then return _format.link(name, dest) end
      if _format isnt InfoLinkFormat then
        return "[" + name + "](" + dest + ")"
      end
    end
    name

  fun implementors(
    entity: DocEntity box,
    include_private: Bool,
    heading: String,
    bullet: String,
    ending: String)
    : String
  =>
    let result = recover iso String end
    for e in pages.implementors(entity.tqfn).values() do
      if (not include_private) and Filter.is_private(e.name) then continue end
      if not pages.local(e.tqfn) then continue end
      if result.size() == 0 then result.append(heading) end
      result
        .> append(bullet)
        .> append(_implementor_link(e.tqfn))
        .> push('\n')
    end
    if result.size() > 0 then result.append(ending) end
    consume result

  fun _implementor_link(tqfn: String): String =>
    if _format is InfoLinkFormat then
      // A colon ends the label in an Info cross-reference.
      let label: String = tqfn.clone() .> replace(":", "-")
      InfoLinkFormat.link(label, tqfn)
    else
      _format.link(_MarkdownLabel(tqfn, _format is _StarlightLinks), tqfn)
    end

  fun open_bracket(): String => _format.open_bracket()
  fun close_bracket(): String => _format.close_bracket()
  fun capability(name: String): String => _format.capability(name)

  fun authored(label: String, url: String, target: String, suffix: String)
    : String
  =>
    if _format is InfoLinkFormat then return "[" + label + "](" + url + ")" end
    let path =
      if not pages.local(target) then target
      elseif _format is _StarlightLinks then
        _StarlightLinks.destination(_StarlightLinks.slug(target)) + ".md"
      else _Route.markdown(target) + ".md" end
    "[" + label + "](" + path + suffix + ")"

primitive _MarkdownLabel
  fun apply(name: String, starlight: Bool): String =>
    let result = recover iso String(name.size()) end
    for c in name.values() do
      match c
      | '\\' | '[' | ']' | '*' | '_' | '`' => result.push('\\')
      // MkDocs displays the backslash before an escaped tilde.
      | '~' => if starlight then result.push('\\') end
      | '<' => result.append("&lt;"); continue
      | '&' => result.append("&amp;"); continue
      end
      result.push(c)
    end
    consume result
