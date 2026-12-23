use "collections"
use "files"

class ref ClientPaths
  """
  Converts between a client's URIs and the compiler's paths.

  When a client opens a project through a symlink, it identifies files by the
  path it opened. It treats a URI with the compiler's path as a different
  document. So an open document is always identified by a URI it is open under.
  Any other file is identified by the client's path of its workspace folder. If
  it isn't in one, the path of an open document can show how the client reaches
  it.
  """
  let _folders: Map[String, String] = Map[String, String]
    """
    The client's path of each workspace folder, by the compiler's path.
    """
  let _open_paths: Map[String, String] = Map[String, String]
    """
    The compiler's path of each open document, by URI.
    """
  let _open_uris: Map[String, Array[String]] = Map[String, Array[String]]
    """
    The URIs of each open document, by the compiler's path. A file can be open
    under more than one URI, through a symlink or with a different
    percent-encoding.
    """
  let _linked_dirs: Map[String, Array[(String, String)]] =
    Map[String, Array[(String, String)]]
    """
    By URI, the directories that contain the open document and have a different
    path for the client: the compiler's path and the client's of each.
    """

  fun ref clear_folders() =>
    """
    Remove all workspace folders.
    """
    _folders.clear()

  fun ref add_folder(path: String, client_path: String) =>
    """
    Record the compiler's path and the client's path of a workspace folder.
    """
    _folders(path) = client_path

  fun ref open(uri: String): String =>
    """
    Record that the client has a document open under `uri`, and return the
    compiler's path for it.
    """
    let path = CompilerPath.from_uri(uri)
    if try _open_paths(uri)? == path else false end then
      return path
    end

    close(uri)
    _open_paths(uri) = path
    try
      _open_uris(path)?.push(uri)
    else
      _open_uris(path) = [uri]
    end
    _linked_dirs(uri) =
      _find_linked_dirs(Path.dir(path), Path.dir(Uris.to_path(uri)))
    path

  fun ref close(uri: String): String =>
    """
    Record that the client closed the document under `uri`, and return the
    compiler's path for it.
    """
    try _linked_dirs.remove(uri)? end
    let path =
      try
        _open_paths.remove(uri)?._2
      else
        return CompilerPath.from_uri(uri)
      end
    try
      let uris = _open_uris(path)?
      uris.delete(uris.find(uri where predicate = {(a, b) => a == b })?)?
      if uris.size() == 0 then
        _open_uris.remove(path)?
      end
    else
      // `open` adds a URI to both maps.
      _Unreachable()
    end
    path

  fun is_open(path: String): Bool =>
    """
    Return whether the document at the compiler's `path` is open under any URI.
    """
    _open_uris.contains(path)

  fun from_uri(uri: String): String =>
    """
    Return the compiler's path for the document at a client's `uri`.
    """
    try
      _open_paths(uri)?
    else
      CompilerPath.from_uri(uri)
    end

  fun to_client(path: String): String =>
    """
    Return the client's path for the compiler's `path`. If it is in a workspace
    folder, the nearest one is used. Otherwise, the nearest directory is used
    that the client reaches through a symlink for an open document. If there is
    none, `path` is unchanged.
    """
    var dir = path
    while true do
      try
        return Path.join(_folders(dir)?, Path.rel(dir, path)?)
      end
      let parent = Path.dir(dir)
      if parent == dir then
        break
      end
      dir = parent
    end

    var nearest = ("", "")
    for linked_dirs in _linked_dirs.values() do
      for (linked_dir, client_dir) in linked_dirs.values() do
        if CompilerPath.contains(linked_dir, path) and
          ((linked_dir.size() > nearest._1.size()) or
            ((linked_dir == nearest._1) and (client_dir < nearest._2)))
        then
          nearest = (linked_dir, client_dir)
        end
      end
    end
    if nearest._1.size() > 0 then
      try return Path.join(nearest._2, Path.rel(nearest._1, path)?) end
    end
    path

  fun to_uri(path: String): String =>
    """
    Return the URI for the compiler's `path`. If the document is open, this is a
    URI it is open under: the one with the client's path if it is open there,
    otherwise the one that has been open longest.
    """
    let uri = Uris.from_path(to_client(path))
    try
      let open_uris = _open_uris(path)?
      if open_uris.contains(uri, {(a, b) => a == b }) then
        uri
      else
        open_uris(0)?
      end
    else
      uri
    end

  fun all_uris(path: String): Array[String] val =>
    """
    Return every URI the document at the compiler's `path` is open under, or the
    one from `to_uri` if it isn't open.
    """
    let uris = recover trn Array[String] end
    try
      for uri in _open_uris(path)?.values() do uris.push(uri) end
    else
      uris.push(to_uri(path))
    end
    consume uris

  fun _find_linked_dirs(dir: String, client_dir: String)
    : Array[(String, String)]
  =>
    """
    Return `dir` and the directories above it, up to the first one that has the
    same path for the client or that the client's path doesn't go through: the
    compiler's path and the client's of each. `client_dir` is the client's path
    of `dir`.
    """
    let linked_dirs = Array[(String, String)]
    var pair = (dir, client_dir)
    while pair._1 != pair._2 do
      linked_dirs.push(pair)
      let parent = Path.dir(pair._1)
      let client_parent = Path.dir(pair._2)
      if (client_parent == pair._2) or
        (CompilerPath.of_dir(client_parent) != parent)
      then
        break
      end
      pair = (parent, client_parent)
    end
    linked_dirs
