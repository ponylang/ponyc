use "collections"
use "files"
use "pony_compiler"

type _Awaiting is (USize | _Opened | _Saved)
  """
  Why a document awaits a compilation. A `USize` is the hash of its text when it
  was saved.
  """

primitive _Opened
  """
  The document was opened.
  """

primitive _Saved
  """
  The document was saved, but the client didn't send its text.
  """

type _Reason is (_Requested | _Automatic | _Dropped)
  """
  Why the running compilation was started, or that its result doesn't count.
  """

primitive _Requested
  """
  The client opened or saved a document.
  """

primitive _Automatic
  """
  It is a recheck, or the package was outdated.
  """

primitive _Dropped
  """
  The package was removed after the compilation started.
  """

class ref CompileQueue
  """
  Which package to compile next. Only one is compiled at a time.

  Packages with opened or saved documents come first, in the order in which the
  documents were added. After them come outdated packages, which must be
  compiled again because something outside of their directory changed, such as
  their dependencies or the settings. Then come rechecks of programs whose last
  compilation failed. When a saved package was compiled, even if that failed,
  all those programs are compiled again, because they can use that package. When
  a program compiled without a saved package, only the programs that lost errors
  because of it are compiled again.

  When a compilation ends, call `finished`. Unless it returns `_Dropped`, call
  `failed` or `succeeded` with the result. Then call `start_next`.
  """
  var _compiling: (String | None) = None
  var _reason: _Reason = _Requested
  var _awaiting: Array[(String, _Awaiting)] = Array[(String, _Awaiting)]
    """
    The documents, by path, that await a compilation.
    """
  let _saved_packages: Set[String] = Set[String]
    """
    The directories of the packages with a document that was saved since the
    last compilation of the package ended.
    """
  var _outdated: Array[(String, Bool)] = Array[(String, Bool)]
    """
    The directories of the outdated packages. True if the running compilation
    started before the package was outdated, so it doesn't cover it.
    """
  var _rechecks: Array[String] = Array[String]

  fun ref opened(path: String) =>
    """
    Add an opened document. If it is already in the queue, it was saved or
    opened before, and that entry covers this one.
    """
    if not _awaiting.contains((path, _Opened), {(a, b) => a._1 == b._1 }) then
      _awaiting.push((path, _Opened))
    end

  fun ref saved(path: String, text_hash: (USize | None)) =>
    """
    Add a saved document, with the hash of its text if the client sent it.
    """
    _saved_packages.set(Path.dir(path))
    let awaiting =
      match \exhaustive\ text_hash
      | let hash: USize => hash
      | None => _Saved
      end
    for (i, (other, _)) in _awaiting.pairs() do
      if other == path then
        try _awaiting(i)? = (path, awaiting) end
        return
      end
    end
    _awaiting.push((path, awaiting))

  fun ref closed(path: String) =>
    """
    Remove a closed document, if it wasn't saved.
    """
    _remove({(other, awaiting) => (other == path) and (awaiting is _Opened) })

  fun ref outdated(dir: String) =>
    """
    Add a package that must be compiled again because something outside of its
    directory changed.
    """
    _remove_outdated(dir)
    _outdated.push((dir, _compiling isnt None))

  fun ref remove(dir: String, failed_programs: Iterator[String]) =>
    """
    Forget the package in `dir`. If it is being compiled, the result doesn't
    count. If it was saved but not compiled since, recheck `failed_programs`,
    because they can use it.
    """
    _remove({(path, _) => Path.dir(path) == dir })
    _remove_outdated(dir)
    _remove_recheck(dir)
    if _remove_saved_package(dir) then
      for program in failed_programs do _add_recheck(program) end
    end
    if is_compiling(dir) then _reason = _Dropped end

  fun ref start_next(auth: FileAuth): (String | None) =>
    """
    Return the directory of the package to compile now, or None if there is none
    or if a compilation is running. The caller must start the compilation.
    """
    if _compiling isnt None then return None end
    _reason = _Requested
    _compiling =
      try
        Path.dir(_awaiting(0)?._1)
      else
        try
          let dir = _outdated(0)?._1
          _reason = _Automatic
          dir
        else
          _next_recheck(auth)
        end
      end
    match _compiling
    | let dir: String =>
      // The compilation reads the package's files from the disk now.
      _remove({(path, _) => Path.dir(path) == dir })
      _remove_outdated(dir)
      _remove_recheck(dir)
      // It starts after the other packages were outdated, so it covers those
      // that it includes.
      for (i, (other, _)) in _outdated.pairs() do
        try _outdated(i)? = (other, false) end
      end
    end
    _compiling

  fun ref _next_recheck(auth: FileAuth): (String | None) =>
    """
    Remove and return the first program to recheck, or None if there is none.
    Skips programs whose directory doesn't exist anymore.
    """
    try
      while true do
        let dir = _rechecks.shift()?
        if FilePath(auth, dir).exists() then
          _reason = _Automatic
          return dir
        end
      end
    end

  fun ref finished(): _Reason =>
    """
    The running compilation ended. Return why it was started, or that its result
    doesn't count.
    """
    _compiling = None
    _reason = _Requested

  fun ref failed(dir: String, failed_programs: Iterator[String]) =>
    """
    The package in `dir` didn't compile. Remove its opened documents. Its saved
    documents stay, because there is no compiled text to compare with. If the
    package was saved before, recheck the other `failed_programs`.
    """
    _remove({(path, awaiting) =>
      (Path.dir(path) == dir) and (awaiting is _Opened)
    })
    if _remove_saved_package(dir) then
      for program in failed_programs do
        if program != dir then _add_recheck(program) end
      end
    end

  fun ref succeeded(
    packages: Array[Module val] box,
    failed_programs: Iterator[String],
    changed_programs: Array[String])
  =>
    """
    A program with these packages compiled. Remove the documents whose text it
    has. If one of the packages was saved before, recheck `failed_programs`. If
    not, recheck only `changed_programs`.
    """
    var is_saved_package = false
    for package in packages.values() do
      _remove_recheck(package.path)
      if not _outdated.contains(
        (package.path, true), {(a, b) => (a._1 == b._1) and (a._2 == b._2) })
      then
        _remove_outdated(package.path)
      end
      _remove({(path, awaiting) =>
        try
          let file = package.find_file(path) as SourceFile val
          match \exhaustive\ awaiting
          | _Opened => true
          | _Saved => false
          | let text_hash: USize => file.hash() == text_hash
          end
        else
          false
        end
      })
      if _remove_saved_package(package.path) then is_saved_package = true end
    end
    let rechecks =
      if is_saved_package then
        failed_programs
      else
        changed_programs.values()
      end
    for dir in rechecks do _add_recheck(dir) end

  fun ref _remove_saved_package(dir: String): Bool =>
    """
    Return whether the package in `dir` was saved since the last call.
    """
    let is_saved = _saved_packages.contains(dir)
    _saved_packages.unset(dir)
    is_saved

  fun ref _remove_outdated(dir: String) =>
    let kept = Array[(String, Bool)]
    for (other, is_newer) in _outdated.values() do
      if other != dir then kept.push((other, is_newer)) end
    end
    _outdated = kept

  fun ref _remove_recheck(dir: String) =>
    try _rechecks.delete(_find_recheck(dir)?)? end

  fun ref _add_recheck(dir: String) =>
    try _find_recheck(dir)? else _rechecks.push(dir) end

  fun is_compiling(dir: String): Bool =>
    """
    Return whether the package in `dir` is being compiled.
    """
    match _compiling
    | let compiling: String => compiling == dir
    else
      false
    end

  fun expected(): Set[String] =>
    """
    Return the packages that are compiling or waiting for compilation.
    Use one snapshot for a batch of requests.
    """
    let dirs = Set[String]
    match _compiling
    | let dir: String => dirs.set(dir)
    end
    for (path, _) in _awaiting.values() do dirs.set(Path.dir(path)) end
    for (dir, _) in _outdated.values() do dirs.set(dir) end
    for dir in _rechecks.values() do dirs.set(dir) end
    dirs

  fun is_expected(
    dir: String,
    snapshot: (Set[String] box | None) = None)
    : Bool
  =>
    """
    Return whether the package in `dir` is being compiled or will be.
    """
    match snapshot
    | let dirs: Set[String] box => return dirs.contains(dir)
    end
    is_compiling(dir) or _is_awaiting(dir) or
      _outdated.contains((dir, true), {(a, b) => a._1 == b._1 }) or
      try _find_recheck(dir)?; true else false end

  fun _is_awaiting(dir: String): Bool =>
    for (path, _) in _awaiting.values() do
      if Path.dir(path) == dir then return true end
    end
    false

  fun ref _remove(is_removed: {(String, _Awaiting): Bool}) =>
    let kept = Array[(String, _Awaiting)]
    for (path, awaiting) in _awaiting.values() do
      if not is_removed(path, awaiting) then kept.push((path, awaiting)) end
    end
    _awaiting = kept

  fun _find_recheck(dir: String): USize ? =>
    _rechecks.find(dir where predicate = {(a, b) => a == b })?
