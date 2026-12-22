use "collections"

class ref PublishedDiagnostics
  """
  The URIs that show diagnostics in the client, by the compiler's path of the
  document.

  A client keeps showing a document's diagnostics until the server publishes
  new ones to the same URI, even after the client closes the document.
  """
  let _uris: Map[String, Array[String] val] = Map[String, Array[String] val]

  fun paths(): Iterator[String]^ =>
    """
    Return the compiler's path of each document that shows diagnostics.
    """
    _uris.keys()

  fun ref update(path: String, uris: Array[String] val): Array[String] =>
    """
    Record the URIs that show diagnostics of a document now. Return the other
    URIs that still show earlier ones. The caller must clear those, because they
    are no longer recorded.
    """
    let others = Array[String]
    for uri in _uris.get_or_else(path, []).values() do
      if not uris.contains(uri, {(a, b) => a == b }) then others.push(uri) end
    end
    if uris.size() > 0 then
      _uris(path) = uris
    else
      try _uris.remove(path)? end
    end
    others
