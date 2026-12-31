use "collections"
use "files"

primitive MkDocsBackend is Backend
  """
  Generates MkDocs-compatible documentation output.

  Generates mkdocs.yml configuration, module index pages, entity type pages,
  source code pages, and theme assets.
  """
  fun capabilities(): Array[BackendCapability] val =>
    """
    The site can include, link to or omit external modules.
    """
    [ExternalInclude; ExternalLink; ExternalOmit]

  fun _docs_dir(output: FilePath, name: String): FilePath ? =>
    output.join(name + "-docs")?.join("docs")?

  fun generate(
    program: DocProgram box,
    output_dir: FilePath,
    include_private: Bool)
    ?
  =>
    """
    Generate MkDocs documentation for the given program.
    """
    // Create directory structure: <name>-docs/docs/{src,assets}
    let base_name: String val = program.name + "-docs"
    let base_dir = output_dir.join(base_name)?
    base_dir.mkdir()
    let docs_dir = _docs_dir(output_dir, program.name)?
    docs_dir.mkdir()
    let src_dir = docs_dir.join("src")?
    src_dir.mkdir()
    let assets_dir = docs_dir.join("assets")?
    assets_dir.mkdir()

    // Accumulate content for mkdocs.yml nav and index.md
    let nav = recover iso String(4096) end
    let home_links = recover iso String(1024) end
    let source_entries = Array[String]

    // MkDocs emits a page for every extracted type.
    let markdown = _Markdown(program, true, false)
    for mod in program.modules.values() do
      let mod_tqfn = TQFN(mod.page_name, "-index")
      let sanitized_mod =
        PathSanitize.replace_path_separator(mod.page_name)

      // Nav: module group header and module index entry
      nav.append("- module ")
      nav.append(mod.qualified_name)
      nav.append(":\n")
      nav.append("  - Module: \"")
      nav.append(mod_tqfn)
      nav.append(".md\"\n")

      // Home page link
      home_links.append("* [")
      home_links.append(mod.qualified_name)
      home_links.append("](")
      home_links.append(mod_tqfn)
      home_links.append(".md)\n")

      // Build module page and entity nav entries
      let public_type_links = recover iso String(512) end
      let private_type_links = recover iso String(512) end

      for entity in mod.public_types.values() do
        nav.append("  - ")
        nav.append(entity.kind.keyword())
        nav.append(" ")
        nav.append(entity.name)
        nav.append(": \"")
        nav.append(entity.tqfn)
        nav.append(".md\"\n")

        public_type_links.append(markdown.type_link(entity))
        _MarkdownFile(
          docs_dir,
          entity.tqfn + ".md",
          markdown.entity_page(entity, include_private))?
      end

      for entity in mod.private_types.values() do
        nav.append("  - ")
        nav.append(entity.kind.keyword())
        nav.append(" ")
        nav.append(entity.name)
        nav.append(": \"")
        nav.append(entity.tqfn)
        nav.append(".md\"\n")

        private_type_links.append(markdown.type_link(entity))
        _MarkdownFile(
          docs_dir,
          entity.tqfn + ".md",
          markdown.entity_page(entity, include_private))?
      end

      // Write module index page
      _MarkdownFile(
        docs_dir,
        mod_tqfn + ".md",
        markdown.module_page(
          mod,
          consume public_type_links,
          consume private_type_links,
          include_private))?

      // Write source files
      for sf in mod.source_files.values() do
        let mod_src_dir = src_dir.join(sanitized_mod)?
        mod_src_dir.mkdir()
        _write_source_page(src_dir, sanitized_mod, sf)?

        source_entries.push(
          "  - " + sf.filename + " : \"" +
            markdown.source_path(sanitized_mod, sf.filename) + "\" \n")
      end
    end

    // Sort source nav entries alphabetically and append
    if source_entries.size() > 0 then
      _sort_strings(source_entries)
      nav.append("- source:\n")
      for entry in source_entries.values() do
        nav.append(entry)
      end
    end

    // Write mkdocs.yml
    _write_mkdocs_yml(base_dir, program.name, consume nav, program._project())?

    // Write index.md (home page)
    _write_home_page(docs_dir, consume home_links)?

    // Write assets
    _write_assets(assets_dir)?

  fun _write_mkdocs_yml(
    base_dir: FilePath,
    site_name: String,
    nav_entries: String val,
    project: (_Library | None))
    ?
  =>
    """
    Write the mkdocs.yml configuration file.
    """
    let content = recover iso String(2048) end
    content.append("site_name: ")
    content.append(site_name)
    match project
    | let lib: _Library =>
      match lib.site
      | let url: String => content.append("\nsite_url: " + url)
      end
    end
    content.append("\ntheme:\n")
    content.append("  name: material\n")
    content.append("  logo: assets/logo.png\n")
    content.append("  favicon: assets/logo.png\n")
    content.append("  palette:\n")
    content.append("    # Light mode\n")
    content.append("    - scheme: default\n")
    content.append("      primary: brown\n")
    content.append("      accent: amber\n")
    content.append("      toggle:\n")
    content.append("        icon: material/brightness-4\n")
    content.append("        name: Switch to dark mode\n")
    content.append("    # Dark mode\n")
    content.append("    - scheme: slate\n")
    content.append("      primary: brown\n")
    content.append("      accent: amber\n")
    content.append("      toggle:\n")
    content.append("        icon: material/brightness-4\n")
    content.append("        name: Switch to light mode\n")
    content.append("  features:\n")
    content.append("    - navigation.top\n")
    content.append("markdown_extensions:\n")
    content.append("  - pymdownx.highlight:\n")
    content.append("      anchor_linenums: true\n")
    content.append("      line_anchors: \"L\"\n")
    content.append("      use_pygments: true\n")
    content.append("  - pymdownx.superfences\n")
    content.append("  - toc:\n")
    content.append("      permalink: true\n")
    content.append("      toc_depth: 3\n")
    content.append("nav:\n")
    content.append("- ")
    content.append(site_name)
    content.append(": index.md\n")
    content.append(nav_entries)
    _MarkdownFile(base_dir, "mkdocs.yml", consume content)?

  fun _write_home_page(docs_dir: FilePath, links: String val) ? =>
    """
    Write the index.md home page.
    """
    let content = recover iso String(512) end
    content.append("---\nsearch:\n  exclude: true\n---\n")
    content.append("Modules\n\n")
    content.append(links)
    _MarkdownFile(docs_dir, "index.md", consume content)?

  fun _write_source_page(
    src_dir: FilePath,
    sanitized_mod: String,
    sf: DocSourceFile box)
    ?
  =>
    """
    Write a source code page.
    """
    let content = recover iso String(sf.content.size() + 256) end
    content.append("---\nhide:\n  - toc\nsearch:\n  exclude: true\n---\n")
    content.append("```````pony linenums=\"1\"\n")
    content.append(sf.content)
    content.append("\n```````")

    let pkg_dir = src_dir.join(sanitized_mod)?
    let filename_no_ext = _MarkdownFile.remove_ext(sf.filename)
    let out_name: String val = filename_no_ext + ".md"
    _MarkdownFile(pkg_dir, out_name, consume content)?

  fun _write_assets(assets_dir: FilePath) ? =>
    """
    Write logo PNG file.
    """
    _write_binary(assets_dir, "logo.png", _Assets.logo())?

  fun _sort_strings(entries: Array[String]) =>
    """
    Sort strings alphabetically using insertion sort.
    """
    var i: USize = 1
    while i < entries.size() do
      try
        var j = i
        while (j > 0) and
          (entries(j)?.compare(entries(j - 1)?) is Less)
        do
          let tmp = entries(j)?
          entries(j)? = entries(j - 1)?
          entries(j - 1)? = tmp
          j = j - 1
        end
      end
      i = i + 1
    end

  fun _write_binary(
    dir: FilePath,
    name: String,
    data: Array[U8] val)
    ?
  =>
    """
    Write a binary file, creating or truncating as
    needed.
    """
    let path = dir.join(name)?
    match CreateFile(path)
    | let file: File =>
      file.set_length(0)
      file.write(data)
      file.dispose()
    else
      error
    end
