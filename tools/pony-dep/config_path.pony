use "files"

primitive ConfigPath
  """
  Path helpers for `pony.deps` configuration files.
  """
  fun dir(path: String): String =>
    """
    Returns the directory containing the file at `path`.

    Returns `"."` for a bare filename such as `"dep.conf"`, whereas `Path.dir`
    returns the filename unchanged. On Windows, a drive-relative path without
    a separator (such as `"C:dep.conf"`) resolves against that drive's current
    directory via `Path.abs`.
    """
    let cleaned = Path.clean(path)
    (let head, _) = Path.split(cleaned)
    if head.size() > 0 then
      head
    elseif Path.volume(cleaned).size() > 0 then
      // Windows drive-relative paths such as "C:dep.conf" have a volume but
      // no separator; resolve through Path.abs to get that drive's directory.
      (let abs_head, _) = Path.split(Path.abs(cleaned))
      if abs_head.size() > 0 then abs_head else "." end
    else
      "."
    end
