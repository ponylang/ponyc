use "collections"
use "files"
use ast = "pony_compiler"

primitive CleanSourceNotFound
  """
  The source directory does not exist.
  """

primitive CleanSourceNotDirectory
  """
  The source path exists but is not a directory.
  """

primitive CleanExtNotFound
  """
  The ext directory does not exist.
  """

primitive CleanExtNotDirectory
  """
  The ext path exists but is not a directory.
  """

class val CleanFailed
  """
  An error prevented the clean from completing — the source directory
  could not be read or parsed.
  """

  let message: String val

  new val create(message': String val) =>
    message = message'

primitive Clean
  """
  Removes directories from `ext` that no code references. Liveness is
  determined by `use "ext:..."` statements in the parsed AST — the deps
  file is not consulted. A directory placed manually survives if
  referenced and is cleaned if not.

  Every package in the source directory counts, however deep it is, apart from
  those in `ext`. Reachability is transitive: if src references A and any
  package of A references B, both are live.

  If a package below the source directory, or one of a dependency, doesn't
  parse, every `ext:` in its text counts as a reference.
  """
  fun apply(
    auth: FileAuth,
    src_dir: String,
    ext_dir: String,
    module_paths: (String box | ReadSeq[String val] box))
    : (Array[String val] val | CleanSourceNotFound
      | CleanSourceNotDirectory | CleanExtNotFound
      | CleanExtNotDirectory | CleanFailed)
  =>
    """
    Returns the names of directories removed from `ext_dir`, or an error.
    """
    let src_path = FilePath(auth, src_dir)
    let ext_path = FilePath(auth, ext_dir)

    let src_info =
      try FileInfo(src_path)?
      else return CleanSourceNotFound
      end
    if not src_info.directory then
      return CleanSourceNotDirectory
    end

    let ext_info =
      try FileInfo(ext_path)?
      else return CleanExtNotFound
      end
    if not ext_info.directory then
      return CleanExtNotDirectory
    end

    let ext_canonical = _canonical(ext_path)
    let src_canonical = _canonical(src_path)
    if
      (src_canonical == ext_canonical) or
        src_canonical.at(ext_canonical + "/")
    then
      return CleanFailed("the source directory is in the ext directory")
    end

    let reachable = HashSet[String, HashEq[String]]
    let queue = Array[String val]

    let src_refs =
      match \exhaustive\
        _collect_all_ext_refs(src_path, module_paths, ext_canonical, true)
      | let refs: HashSet[String, HashEq[String]] => refs
      | let failed: CleanFailed => return failed
      end
    for ref_name in src_refs.values() do
      if not reachable.contains(ref_name) then
        reachable.set(ref_name)
        queue.push(ref_name)
      end
    end

    while queue.size() > 0 do
      try
        let name = queue.shift()?
        let pkg_path = FilePath(auth, Path.join(ext_dir, name))
        if
          try FileInfo(pkg_path)?.directory else false end
        then
          match \exhaustive\ _collect_all_ext_refs(pkg_path, module_paths)
          | let pkg_refs: HashSet[String, HashEq[String]] =>
            for ref_name in pkg_refs.values() do
              if not reachable.contains(ref_name) then
                reachable.set(ref_name)
                queue.push(ref_name)
              end
            end
          | let failed: CleanFailed => return failed
          end
        end
      else
        _Unreachable()
      end
    end

    let to_remove = Array[String val]
    try
      with d = Directory(ext_path)? do
        let entries = d.entries()?
        for entry in (consume entries).values() do
          try
            let entry_path = ext_path.join(entry)?
            if
              (try FileInfo(entry_path)?.directory else false end) and
                not reachable.contains(entry)
            then
              to_remove.push(entry)
            end
          end
        end
      end
    else
      return CleanFailed("cannot read ext directory: " + ext_dir)
    end

    let removed = recover iso Array[String val] end
    try
      with d = Directory(ext_path)? do
        for name in to_remove.values() do
          if not d.remove(name) then
            return CleanFailed("cannot remove directory: " + name)
          end
          removed.push(name)
        end
      end
    else
      return CleanFailed("cannot read ext directory: " + ext_dir)
    end
    consume removed

  fun _collect_all_ext_refs(
    root: FilePath,
    module_paths: (String box | ReadSeq[String val] box),
    except: String = "",
    root_must_parse: Bool = false)
    : (HashSet[String, HashEq[String]] | CleanFailed)
  =>
    """
    Collects the `use "ext:..."` identifiers of every package in `root`, apart
    from those in the directory with the canonical path `except`.
    """
    let dirs =
      match \exhaustive\ _package_dirs(root, except)
      | let d: Array[FilePath] => d
      | let failed: CleanFailed => return failed
      end

    let all = HashSet[String, HashEq[String]]
    if root_must_parse and (dirs.size() == 0) then
      return CleanFailed("no Pony source in directory: " + root.path)
    end

    for dir in dirs.values() do
      match \exhaustive\ _collect_ext_refs(dir, module_paths)
      | let refs: HashSet[String, HashEq[String]] => all.union(refs.values())
      | None =>
        if root_must_parse and (dir.path == root.path) then
          return CleanFailed("cannot parse source directory: " + root.path)
        end

        try _collect_ext_text(dir, all)?
        else return CleanFailed("cannot read directory: " + dir.path)
        end
      end
    end
    all

  fun _package_dirs(root: FilePath, except: String)
    : (Array[FilePath] | CleanFailed)
  =>
    """
    Every directory in `root`, itself included, that has Pony source in it.
    Follows symbolic links, as the compiler does.
    """
    let found = Array[FilePath]
    let visited = HashSet[String, HashEq[String]]
    let to_visit = Array[FilePath] .> push(root)

    while to_visit.size() > 0 do
      let dir = try to_visit.pop()? else _Unreachable(); return found end
      let canonical = _canonical(dir)
      if (canonical == except) or visited.contains(canonical) then continue end
      visited.set(canonical)

      try
        var has_source = false
        let entries = with d = Directory(dir)? do d.entries()? end
        for entry in (consume entries).values() do
          let path = dir.join(entry)?
          // A link that leads nowhere has nothing to read.
          let target = try path.canonical()? else continue end
          if FileInfo(target)?.directory then
            to_visit.push(path)
          elseif _is_source(entry) then
            has_source = true
          end
        end

        if has_source then found.push(dir) end
      else
        return CleanFailed("cannot read directory: " + dir.path)
      end
    end
    found

  fun _is_source(name: String): Bool =>
    """
    Whether the compiler reads the file `name` as a part of a package.
    """
    (Path.ext(name) == "pony") and not name.at(".")

  fun _collect_ext_text(dir: FilePath, refs: HashSet[String, HashEq[String]]) ?
  =>
    """
    Adds what comes after each `ext:` in the text of the package in `dir`.
    """
    let entries = with d = Directory(dir)? do d.entries()? end
    for entry in (consume entries).values() do
      if not _is_source(entry) then continue end

      with file = OpenFile(dir.join(entry)?) as File do
        let text: String val = file.read_string(file.size())
        if text.size() != file.size() then error end
        for part in text.split_by("ext:").slice(1).values() do
          _refs_add(refs, try part.split("\"\n\r", 2)(0)? else part end)
        end
      end
    end

  fun _refs_add(refs: HashSet[String, HashEq[String]], path: String) =>
    """
    Adds the directory in `ext` that `path`, the part after `ext:`, is in.
    """
    refs.set(try path.split_by("/", 2)(0)? else path end)

  fun _canonical(path: FilePath): String =>
    try path.canonical()?.path else path.path end

  fun _collect_ext_refs(
    dir: FilePath,
    module_paths: (String box | ReadSeq[String val] box))
    : (HashSet[String, HashEq[String]] | None)
  =>
    """
    Parses the directory at PassParse and extracts all `use "ext:..."`
    identifiers from the AST. Returns None when the directory fails to parse.
    """
    match \exhaustive\ ast.Compiler.compile(
      dir where module_search_paths = module_paths,
      limit = ast.PassParse)
    | let program: ast.Program val =>
      let refs = HashSet[String, HashEq[String]]
      match program.module()
      | let mod: ast.Module val =>
        for f in mod.files() do
          let collector = _ExtRefCollector(refs)
          f.ast.visit(collector)
        end
      end
      refs
    | let _: Array[ast.Error] val =>
      None
    end

class ref _ExtRefCollector is ast.ASTVisitor
  """
  AST visitor that collects identifiers from `use "ext:..."` statements.
  The identifier is the directory name in `ext`: the part after `ext:`, up to
  the first `/`.
  """
  let _refs: HashSet[String, HashEq[String]]

  new ref create(refs: HashSet[String, HashEq[String]]) =>
    _refs = refs

  fun ref visit(node: ast.AST box): ast.VisitResult =>
    if node.id() == ast.TokenIds.tk_use() then
      _try_collect_use(node)
    end
    ast.Continue

  fun ref _try_collect_use(node: ast.AST box) =>
    try
      let uri_node = node(1)?
      if uri_node.id() == ast.TokenIds.tk_string() then
        _try_add_ext_ref(uri_node)
      end
    end

  fun ref _try_add_ext_ref(uri_node: ast.AST box) =>
    match uri_node.token_value()
    | let uri: String val if uri.at("ext:") =>
      Clean._refs_add(_refs, uri.substring(4))
    end
