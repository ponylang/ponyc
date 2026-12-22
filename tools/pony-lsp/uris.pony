use "files"

// pony-lint: allow style/acronym-casing
primitive Uris
  """
  URI conversion utilities for the language server.
  """

  fun file_path(uri: String): (String | None) =>
    """
    Return the absolute path of the local file or directory that `uri` names,
    or None if it doesn't name one.

    A string without a scheme is a path. It isn't decoded: a `%` in a path is
    part of the filename. On Windows, backslashes are normalized to `/`.

    A `file` URI can have no host (`file:/a` and `file:///a`) or the host
    `localhost`. With another host, it doesn't name a local file. Its path is
    percent-decoded. On Windows, the leading `/` before a drive letter is
    removed (`/D:/a` becomes `D:/a`), and a Windows path can follow the `//`, as
    some clients send it (`file://D:\a` and `file://\\server\share\a`).
    """
    let path =
      match \exhaustive\ _scheme(uri)
      | let scheme: String =>
        if scheme != "file" then
          return None
        end
        match \exhaustive\ _file_uri_path(uri.trim(scheme.size() + 1))
        | let encoded: String => PercentEncoding.decode(encoded)
        | None => return None
        end
      | None =>
        ifdef windows then Path.clean(uri) else uri end
      end

    let local_path =
      ifdef windows then
        if try (path(0)? == '/') and (path(2)? == ':') else false end then
          path.trim(1)
        else
          path
        end
      else
        path
      end
    if Path.is_abs(local_path) then local_path end

  fun to_path(uri: String): String =>
    """
    Return the path of the local file or directory that `uri` names, as
    `file_path` does. If it doesn't name one, `uri` is returned unchanged. That
    isn't an absolute path, so nothing is found for it.
    """
    match \exhaustive\ file_path(uri)
    | let path: String => path
    | None => uri
    end

  fun is_pony_file(uri: String): Bool =>
    """
    Return whether `uri` names a local file that the compiler reads as Pony
    source when it is in a package's directory. The file might not exist: an
    editor can open a new file before it saves it.
    """
    match \exhaustive\ file_path(uri)
    | let path: String =>
      let name = Path.base(path)
      (Path.ext(name) == "pony") and (not name.at("."))
    | None => false
    end

  fun _scheme(uri: String): (String | None) =>
    """
    Return the scheme of `uri` in lower case, or None if it doesn't have one. A
    single letter is a Windows drive, not a scheme.
    """
    var size: USize = 0
    for c in uri.values() do
      let is_letter =
        ((c >= 'a') and (c <= 'z')) or ((c >= 'A') and (c <= 'Z'))
      if (c == ':') and (size > 1) then
        return uri.trim(0, size).lower()
      end
      if not
        (is_letter or
          ((size > 0) and
            (((c >= '0') and (c <= '9')) or
              (c == '+') or (c == '-') or (c == '.'))))
      then
        return None
      end
      size = size + 1
    end
    None

  fun _file_uri_path(rest: String): (String | None) =>
    """
    Return the path of a `file` URI, still encoded, or None if the URI has the
    host of another machine. `rest` is what follows the scheme and its colon.
    """
    if not rest.at("//") then
      return rest
    end
    let host_end = try rest.find("/", 2)?.usize() else rest.size() end
    let host = rest.trim(2, host_end)
    if (host == "") or (host.lower() == "localhost") then
      return rest.trim(host_end)
    end
    ifdef windows then
      let after_slashes = rest.trim(2)
      let path = PercentEncoding.decode(after_slashes)
      if path.at("\\\\") then
        return after_slashes
      elseif path.at(":", 1) and
        try Path.is_sep(path(2)?) else false end
      then
        return "/" + after_slashes
      end
    end
    None

  fun from_path(path: String): String =>
    """
    Convert a local filesystem path to an LSP file URI, percent-encoding the
    path. On Windows, uses the `file:///` prefix required for drive-letter
    paths.

    A string that is already a URI is returned as it is, so that its escapes
    are not encoded a second time.
    """
    if path.contains("://") then
      path
    else
      let prefix = ifdef windows then "file:///" else "file://" end
      prefix + PercentEncoding.encode(path)
    end
