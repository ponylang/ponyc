use "files"

primitive CompilerPath
  """
  Paths as the compiler reports them.

  Except on Windows, the compiler resolves symlinks in the path of a package's
  directory. A file's path is that directory and the file's name. The server
  uses these paths for its state, so a path from a client has to be converted
  first.
  """

  fun of_dir(dir: String): String =>
    """
    Return the compiler's path for an absolute directory path. If the directory
    doesn't exist, only its existing parents are resolved.
    """
    let cleaned = Path.clean(dir)
    try
      Path.canonical(cleaned)?
    else
      let parent = Path.dir(cleaned)
      if parent == cleaned then
        cleaned
      else
        Path.join(of_dir(parent), Path.base(cleaned))
      end
    end

  fun contains(dir: String, path: String): Bool =>
    """
    Return whether `path` is the directory `dir` or in it. Both are paths from
    the compiler.
    """
    try
      let relative = Path.rel(dir, path)?
      (relative != "..") and (not relative.at("../"))
    else
      false
    end

  fun from_uri(uri: String): String =>
    """
    Return the compiler's path for the document at a client's `uri`. A URI that
    doesn't name an absolute path, such as `untitled:Untitled-1`, is returned as
    `Uris.to_path` returns it.
    """
    let path = Uris.to_path(uri)
    if Path.is_abs(path) then
      Path.join(of_dir(Path.dir(path)), Path.base(path))
    else
      path
    end
