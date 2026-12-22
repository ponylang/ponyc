use "collections"
use "files"
use "json"

class val ShownDiagnostics
  """
  The diagnostics of a document that the client shows.
  """
  let diagnostics: JSONArray
  let program_dir: String
    """
    The directory of the program that the diagnostics are from.
    """
  let uris: Array[String] val

  new val create(
    diagnostics': JSONArray,
    program_dir': String,
    uris': Array[String] val)
  =>
    diagnostics = diagnostics'
    program_dir = program_dir'
    uris = uris'

class ref PublishedDiagnostics
  """
  The diagnostics that the client shows, by the compiler's path of the document.

  A client keeps showing a document's diagnostics until the server publishes
  new ones to the same URI, even after the client closes the document.
  """
  let _shown: Map[String, ShownDiagnostics] = Map[String, ShownDiagnostics]

  fun apply(path: String): ShownDiagnostics ? =>
    """
    Return what the client shows for a document. Errors if it shows nothing.
    """
    _shown(path)?

  fun paths_for(program_dir: String): Array[String] =>
    """
    Return the compiler's path of each document that shows diagnostics from the
    program in `program_dir`, or that shows any and is in that directory.
    """
    let paths = Array[String]
    for (path, shown) in _shown.pairs() do
      if (shown.program_dir == program_dir) or (Path.dir(path) == program_dir)
      then
        paths.push(path)
      end
    end
    paths

  fun paths_in(dir: String): Array[String] =>
    """
    Return the compiler's path of each document in the directory `dir` that
    shows diagnostics.
    """
    let paths = Array[String]
    for path in _shown.keys() do
      if Path.dir(path) == dir then paths.push(path) end
    end
    paths

  fun ref update(path: String, shown: ShownDiagnostics): Array[String] =>
    """
    Record what the client shows for a document now. Return the other URIs that
    still show earlier diagnostics of it. The caller must clear those, because
    they are no longer recorded.
    """
    let others = Array[String]
    try
      for uri in _shown(path)?.uris.values() do
        if not shown.uris.contains(uri, {(a, b) => a == b }) then
          others.push(uri)
        end
      end
    end
    if shown.diagnostics.size() > 0 then
      _shown(path) = shown
    else
      try _shown.remove(path)? end
    end
    others
