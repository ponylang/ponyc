use "files"
use json = "json"

primitive StarlightBackend is Backend
  """
  Write a Starlight project that Astro can build or serve.
  """
  fun capabilities(): Array[BackendCapability] val =>
    """
    The site can include, link to or omit external modules.
    """
    [ExternalInclude; ExternalLink; ExternalOmit]

  fun generate(
    program: DocProgram box,
    output_dir: FilePath,
    include_private: Bool)
    ?
  =>
    """
    Generate the project in `<program>-starlight` under `output_dir`.
    """
    let root = output_dir.join(program.name + "-starlight")?
    let src = root.join("src")?
    let pages = src.join("content")?.join("docs")?
    if not pages.mkdir() then error end

    let markdown = _Markdown(program, include_private, true)
    let home = recover iso String end
    var sidebar = json.JSONArray
    var sources = json.JSONArray
    for mod in program.modules.values() do
      let index = _StarlightLinks.slug(TQFN(mod.page_name, "-index"))
      let target = _StarlightLinks.destination(index)
      let module_label: String =
        mod.qualified_name.clone()
          .> replace("\\", "\\\\")
          .> replace("[", "\\[")
          .> replace("]", "\\]")
      home.append("* [" + module_label + "](" + target + ".md)\n")
      var items = json.JSONArray.push(_item("Module", index))
      let public_links = recover iso String end
      let private_links = recover iso String end
      for entity in mod.public_types.values() do
        public_links.append(markdown.type_link(entity))
        items = items.push(_entity(pages, markdown, entity, include_private)?)
      end
      if include_private then
        for entity in mod.private_types.values() do
          private_links.append(markdown.type_link(entity))
          items = items.push(_entity(pages, markdown, entity, true)?)
        end
      end
      let title: String = "module " + mod.qualified_name
      let body =
        markdown.module_page(
          mod,
          consume public_links,
          consume private_links,
          include_private)
      _MarkdownFile(pages, index + ".md", _header(title) + body)?
      sidebar = sidebar.push(_group(title, items))

      let folder = PathSanitize.replace_path_separator(mod.page_name)
      for sf in mod.source_files.values() do
        let name = _MarkdownFile.remove_ext(sf.filename)
        let slug = _StarlightLinks.source(folder, name)
        if not pages.join(Path.dir(slug))?.mkdir() then error end
        _MarkdownFile(pages, slug + ".md", _source(sf))?
        let label: String = mod.qualified_name + "/" + sf.filename
        sources = sources.push(_item(label, slug))
      end
    end

    if sources.size() > 0 then
      sidebar = sidebar.push(_group("Source", sources))
    end
    _MarkdownFile(pages, "index.md", _header("Modules") + consume home)?
    var site = json.JSONObject
      .update("title", program.name)
      .update("sidebar", sidebar)
    match program._project()
    | let lib: _Library =>
      match lib.site
      | let url: String => site = site.update("url", url)
      end
    end
    _MarkdownFile(root, "site.json", site.pretty_print())?
    _MarkdownFile(root, "package.json", _StarlightProject.package_json())?
    _MarkdownFile(root, "astro.config.mjs", _StarlightProject.config())?
    _MarkdownFile(src, "content.config.ts", _StarlightProject.collection())?

  fun _header(title: String, extra: String = ""): String =>
    "---\ntitle: " + json.JSONPrinter.print(title) + "\n" + extra + "---\n\n"

  fun _item(label: String, slug: String): json.JSONObject =>
    json.JSONObject.update("label", label).update("slug", slug)

  fun _group(label: String, items: json.JSONArray): json.JSONObject =>
    json.JSONObject.update("label", label)
      .update("collapsed", true)
      .update("items", items)

  fun _entity(
    pages: FilePath,
    markdown: _Markdown,
    entity: DocEntity,
    include_private: Bool)
    : json.JSONObject ?
  =>
    let title: String = entity.kind.keyword() + " " + entity.name
    let slug = _StarlightLinks.slug(entity.tqfn)
    _MarkdownFile(
      pages,
      slug + ".md",
      _header(title) + markdown.entity_page(entity, include_private))?
    _item(title, slug)

  fun _source(sf: DocSourceFile): String =>
    // Docstrings can contain fenced examples, including nested fences.
    var longest: USize = 2
    var run: USize = 0
    for byte in sf.content.values() do
      if byte == '`' then
        run = run + 1
        longest = longest.max(run)
      else
        run = 0
      end
    end
    let fence: String = "`" * (longest + 1)
    let page = recover iso String(sf.content.size() + 256) end
    let extra = "pagefind: false\ntableOfContents: false\n"
    page.append(_header(sf.filename, extra))
    page.append(fence)
    page.append("pony source\n")
    page.append(sf.content)
    page.append("\n")
    page.append(fence)
    page.append("\n")
    consume page

primitive _StarlightLinks is LinkFormat
  fun link(name: String, tqfn: String): String =>
    MkDocsLinkFormat.link(name, destination(slug(tqfn)))

  fun destination(path: String): String =>
    path.clone() .> replace("~", "%")

  fun open_bracket(): String => MkDocsLinkFormat.open_bracket()

  fun close_bracket(): String => MkDocsLinkFormat.close_bracket()

  fun capability(name: String): String => MkDocsLinkFormat.capability(name)

  fun source(folder: String, name: String): String =>
    // Starlight drops a trailing /index when it builds a route.
    let file = if name == "index" then "~69ndex" else slug(name) end
    "src/" + slug(folder) + "/" + file

  fun slug(name: String): String =>
    // Each segment must work as a Markdown link, a literal glob pattern
    // and a URL. Escape the marker too so two names cannot share a page.
    let hex = "0123456789ABCDEF"
    let result = recover iso String(name.size()) end
    for c in name.values() do
      if _Route.safe(c) then
        result.push(c)
      else
        result.push('~')
        try
          result.push(hex(c.usize() >> 4)?)
          result.push(hex(c.usize() and 15)?)
        else
          _Unreachable()
        end
      end
    end
    consume result
