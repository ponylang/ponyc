use "collections"
use "files"

class _Markdown
  """
  Both sites use the same relative Markdown links. Starlight supplies
  the page title and resolves the links when Astro builds the site.
  """
  let _starlight: Bool
  let _links: _PageLinks
  let _sources: Map[String, String] = Map[String, String]

  new create(program: DocProgram box, private': Bool, starlight: Bool) =>
    _starlight = starlight
    let format = if starlight then _StarlightLinks else MkDocsLinkFormat end
    _links = _PageLinks(_Targets(program, private'), format)
    for mod in program.modules.values() do
      let sanitized_mod = PathSanitize.replace_path_separator(mod.page_name)
      for sf in mod.source_files.values() do
        _sources(sf.file_path) = source_path(sanitized_mod, sf.filename)
      end
    end

  fun type_link(entity: DocEntity): String =>
    let label: String = entity.kind.keyword() + " " + entity.name
    "* " + _links.link(label, entity.tqfn) + "\n"

  fun module_page(
    mod: DocModule box,
    public_type_links: String val,
    private_type_links: String val,
    include_private: Bool)
    : String val
  =>
    """
    List the module's types after its docstring.
    """
    let content = recover iso String(1024) end

    match mod.doc_string
    | let ds: String =>
      content.append(_DocLinks(ds, _links.pages, _links))
    else
      content.append("No module doc string provided for ")
      content.append(mod.qualified_name)
      content.append(".")
    end

    if public_type_links.size() > 0 then
      content.append("\n\n## Public Types\n\n")
      content.append(public_type_links)
    end

    if include_private and (private_type_links.size() > 0) then
      content.append("\n\n## Private Types\n\n")
      content.append(private_type_links)
    end

    consume content

  fun entity_page(
    entity: DocEntity box,
    include_private: Bool)
    : String val
  =>
    let content = recover iso String(2048) end
    if not _starlight then
      content.append("# ")
      content.append(entity.name)
    elseif entity.type_params.size() > 0 then
      content.append(entity.name)
    end
    content.append(
      TypeRenderer.render_type_params(
        entity.type_params,
        _links,
        false,
        include_private))
    content.append(_source_link(entity.source))

    match entity.doc_string
    | let ds: String =>
      content.append("\n")
      content.append(_DocLinks(ds, _links.pages, _links))
      content.append("\n\n")
    end

    content.append("```pony\n")
    content.append(entity.kind.keyword())
    content.append(" ")
    match entity.cap
    | let c: String =>
      content.append(c)
      content.append(" ")
    end
    content.append(entity.name)
    content.append(
      TypeRenderer.render_type_params(
        entity.type_params,
        None,
        true,
        include_private))
    content.append(
      TypeRenderer.render_provides(
        entity.provides,
        " is\n  ",
        ",\n  ",
        "",
        None,
        include_private))
    content.append("\n```\n\n")

    match entity.kind
    | EntityTypeAlias =>
      content.append(
        TypeRenderer.render_provides(
          entity.provides,
          "#### Type Alias For\n\n* ",
          "\n* ",
          "\n\n---\n\n",
          _links,
          include_private))
    else
      content.append(
        TypeRenderer.render_provides(
          entity.provides,
          "#### Implements\n\n* ",
          "\n* ",
          "\n\n---\n\n",
          _links,
          include_private))
    end

    content.append(
      _links.implementors(
        entity,
        include_private,
        "#### Known implementors\n\n",
        "* ",
        "\n---\n\n"))

    content.append(
      _render_methods(
        entity.constructors,
        "Constructors",
        include_private))
    content.append(
      _render_fields(
        entity.public_fields,
        "Public fields",
        include_private))
    content.append(
      _render_methods(
        entity.public_behaviours,
        "Public Behaviours",
        include_private))
    content.append(
      _render_methods(
        entity.public_functions,
        "Public Functions",
        include_private))
    content.append(
      _render_methods(
        entity.private_behaviours,
        "Private Behaviours",
        include_private))
    content.append(
      _render_methods(
        entity.private_functions,
        "Private Functions",
        include_private))

    consume content

  fun _render_methods(
    methods: Array[DocMethod] val,
    title: String,
    include_private: Bool)
    : String val
  =>
    """
    Render a methods section.
    """
    let result = recover iso String end
    for method in methods.values() do
      if (not include_private) and Filter.is_private(method.name) then
        continue
      end
      if result.size() == 0 then
        result.append("## " + title + "\n\n")
      end
      result.append(_render_method(method, include_private))
    end

    consume result

  fun _render_method(
    method: DocMethod box,
    include_private: Bool)
    : String val
  =>
    """
    Render a single method's documentation.
    """
    let result = recover iso String(1024) end

    result.append("### ")
    result.append(method.name)
    result.append(
      TypeRenderer.render_type_params(
        method.type_params,
        _links,
        false,
        include_private))
    result.append(_source_link(method.source))
    result.append("\n\n")

    match method.doc_string
    | let ds: String =>
      result.append(_DocLinks(ds, _links.pages, _links))
      result.append("\n\n")
    end

    result.append("```pony\n")
    result.append(method.kind.string())
    result.append(" ")

    match method.kind
    | MethodConstructor | MethodFunction =>
      match method.cap
      | let c: String =>
        result.append(c)
        result.append(" ")
      end
    end

    result.append(method.name)
    result.append(
      TypeRenderer.render_type_params(
        method.type_params,
        None,
        true,
        include_private))

    result.append("(")
    for (i, param) in method.params.pairs() do
      if i > 0 then
        result.append(",\n")
      else
        result.append("\n")
      end
      result.append("  ")
      result.append(param.name)
      result.append(": ")
      result.append(
        TypeRenderer.render(
          param.param_type,
          None,
          true,
          include_private))
      match param.default_value
      | let dv: String =>
        result.append(" = ")
        result.append(dv)
      end
    end
    result.append(")")

    match method.kind
    | MethodConstructor | MethodFunction =>
      result.append("\n: ")
      match method.return_type
      | let rt: DocType =>
        result.append(
          TypeRenderer.render(
            rt,
            None,
            true,
            include_private))
      end
      if method.is_partial then
        result.append(" ?")
      end
    end

    result.append("\n```\n")

    if method.params.size() > 0 then
      result.append("#### Parameters\n\n")
      for param in method.params.values() do
        result.append("*   ")
        result.append(param.name)
        result.append(": ")
        result.append(
          TypeRenderer.render(
            param.param_type,
            _links,
            true,
            include_private))
        match param.default_value
        | let dv: String =>
          result.append(" = ")
          result.append(dv)
        end
        result.append("\n")
      end
    end
    result.append("\n")

    match method.kind
    | MethodConstructor | MethodFunction =>
      result.append("#### Returns\n\n")
      result.append("* ")
      match method.return_type
      | let rt: DocType =>
        result.append(
          TypeRenderer.render(
            rt,
            _links,
            true,
            include_private))
      end
      if method.is_partial then
        result.append(" ?")
      end
      result.append("\n\n")
    end

    result.append("---\n\n")

    consume result

  fun _render_fields(
    fields: Array[DocField] val,
    title: String,
    include_private: Bool)
    : String val
  =>
    """
    Render a fields section.
    """
    if fields.size() == 0 then return "" end

    let result = recover iso String(1024) end
    result.append("## ")
    result.append(title)
    result.append("\n\n")

    for field in fields.values() do
      result.append("### ")
      result.append(field.kind.string())
      result.append(" ")
      result.append(field.name)
      result.append(": ")
      result.append(
        TypeRenderer.render(
          field.field_type,
          _links,
          false,
          include_private))
      result.append(_source_link(field.source))
      result.append("\n")

      match field.doc_string
      | let ds: String =>
        result.append(_DocLinks(ds, _links.pages, _links))
        result.append("\n\n")
      end

      result.append("\n\n---\n\n")
    end

    consume result

  fun _source_link(source: (DocSourceLocation | None)): String val =>
    """
    Link to the declaration in the source file.

    Returns `\n\n` when there is no source information, or no page for the
    source file. A file gets a page only if it has a type that is documented,
    but a type can inherit a method from a file that has none.
    """
    match source
    | let loc: DocSourceLocation =>
      try
        let path = _sources(loc.file_path)?
        let result = recover iso String(128) end
        let starlight = _starlight
        if starlight then
          result.append("\n\n[[Source]](")
          result.append(_StarlightLinks.destination(path))
        else
          result.append("\n<span class=\"source-link\">[[Source]](")
          result.append(_Route.markdown(path))
        end
        result.append("#L-0-")
        result.append(loc.line.string())
        result.append(if starlight then ")\n" else ")</span>\n" end)
        consume result
      else
        "\n\n"
      end
    else
      "\n\n"
    end

  fun source_path(
    sanitized_mod: String,
    filename: String)
    : String val
  =>
    """
    Build the docs-relative path for a source file.
    """
    let name = _MarkdownFile.remove_ext(filename)
    if _starlight then
      _StarlightLinks.source(sanitized_mod, name) + ".md"
    else
      "src/" + sanitized_mod + "/" + name + ".md"
    end

primitive _MarkdownFile
  fun remove_ext(filename: String): String =>
    """
    Remove the file extension from a filename.
    """
    var last_dot: USize = filename.size()
    var i: USize = 0
    while i < filename.size() do
      try if filename(i)? == '.' then last_dot = i end end
      i = i + 1
    end
    if last_dot < filename.size() then
      filename.substring(0, last_dot.isize())
    else
      filename
    end

  fun apply(
    dir: FilePath,
    name: String,
    content: String val)
    ?
  =>
    """
    Write a text file, creating or truncating as needed.
    """
    let path = dir.join(name)?
    match CreateFile(path)
    | let file: File =>
      let ok = file.set_length(0) and file.write(content)
      file.dispose()
      if (not ok) or (file.errno() isnt FileOK) then error end
    else
      error
    end
