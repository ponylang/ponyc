use "collections"
use "files"
use "json"
use "uri"

class val _Project
  let _root: (String | None)
  let _include: Bool
  let _packages: Map[String, String] val
  let site: (String | None)
  let _dependencies: Map[String, _External] val
  let _stdlib: Array[String] val

  new val create(
    packages': Map[String, String] val,
    site': (String | None),
    dependencies: Map[String, _External] val,
    installation: Array[String] val,
    external': BackendCapability)
  =>
    _root = None
    _include = external' is ExternalInclude
    _packages = packages'
    site = site'
    _dependencies = dependencies
    _stdlib = _roots(installation, external' is ExternalLink)

  new val directory(
    root: String,
    installation: Array[String] val,
    link: Bool)
  =>
    _root = root
    _include = false
    _packages = recover val Map[String, String] end
    _dependencies = recover val Map[String, _External] end
    site = None
    _stdlib = _roots(installation, link)

  fun tag _roots(paths: Array[String] val, link: Bool): Array[String] val =>
    let roots = recover iso Array[String] end
    if link then
      for path in paths.values() do
        try roots.push(Path.canonical(path)? + Path.sep()) end
      end
    end
    consume roots

  fun local(path: String, name: String): String ? =>
    match _root
    | let root: String =>
      if (path == root) or path.at(root + Path.sep()) then name else error end
    else
      if _include then _packages.get_or_else(path, name)
      else _packages(path)? end
    end

  fun external(path: String, name: String): _External =>
    for root in _stdlib.values() do
      if path.at(root) then
        let package: String =
          path.substring(root.size().isize()) .> replace("\\", "/")
        return _External(package, "https://stdlib.ponylang.io/")
      end
    end
    try _dependencies(path)? else _External(name, None) end

class val _External
  let name: String
  let site: (String | None)

  new val create(name': String, site': (String | None)) =>
    name = name'
    site = site'

primitive _Corral
  fun apply(
    root: FilePath,
    installation: Array[String] val,
    external: BackendCapability)
    : (_Project | String)
  =>
    let file = Path.join(root.path, "corral.json")
    let manifest =
      try _read(root)?
      else return "cannot read a JSON object from " + file end
    let packages =
      try _packages(root, manifest)?
      else return "expected a packages array of module paths in " + file end
    let url =
      try _site(manifest)?
      else return "invalid info.documentation_url in " + file end
    let deps =
      try _dependencies(root, external)?
      else return "cannot read " + Path.join(root.path, "_corral") end
    _Project(packages, url, deps, installation, external)

  fun _dependencies(root: FilePath, external: BackendCapability)
    : Map[String, _External] val ?
  =>
    let deps = recover iso Map[String, _External] end
    let cache = root.join("_corral")?
    if (external is ExternalLink) and cache.exists() then
      let dir = Directory(cache)?
      let entries: Array[String] val = dir.entries()?
      dir.dispose()
      for entry in entries.values() do
        let dep = cache.join(entry)?
        // Corral also fetches projects without a manifest.
        try
          let data = _read(dep)?
          let names = _packages(dep, data)?
          let site = _site(data)?
          let used = Set[String]
          let ambiguous = Set[String]
          for name in names.values() do
            let key = PathSanitize.replace_path_separator(name)
            if used.contains(key) then ambiguous.set(key) end
            used.set(key)
          end
          for (path, name) in names.pairs() do
            let key = PathSanitize.replace_path_separator(name)
            deps(path) =
              _External(name, if not ambiguous.contains(key) then site end)
          end
        end
      end
    end
    consume deps

  fun _read(root: FilePath): JSONObject ? =>
    let file = OpenFile(root.join("corral.json")?) as File
    let data = file.read_string(file.size())
    file.dispose()
    JSONParser.parse(consume data) as JSONObject

  fun _packages(root: FilePath, data: JSONObject): Map[String, String] val ? =>
    let packages = recover iso Map[String, String] end
    for item in (data("packages")? as JSONArray).values() do
      let name = item as String
      if (name.size() == 0) or Path.is_abs(name) then error end
      for part in name.split("/").values() do
        if (part == "") or (part == "..") or (part == ".") then error end
      end
      for c in name.values() do
        if not (_Route.safe(c) or (c == '/') or (c == '.')) then error end
      end
      let path = root.join(Path.to_os(name))?
      if path.exists() then packages(path.canonical()?.path) = name end
    end
    consume packages

  fun _site(data: JSONObject): (String | None) ? =>
    if not data.contains("info") then return None end
    let info = data("info")? as JSONObject
    if not info.contains("documentation_url") then return None end
    let url = info("documentation_url")? as String
    if url == "" then return None end
    let uri = ParseURI(url) as URI
    let authority = uri.authority as URIAuthority
    _check_host(authority.host)?
    let scheme = (uri.scheme as String).lower()
    if ((scheme != "https") and (scheme != "http")) or
      (authority.userinfo isnt None) or
      (PercentDecode(uri.path) is InvalidPercentEncoding) or
      (uri.query isnt None) or (uri.fragment isnt None)
    then
      error
    end
    for c in url.values() do
      if not (_Route.safe(c) or (c == '/') or (c == ':') or (c == '.') or
        (c == '%') or (c == '~'))
      then
        error
      end
    end
    if url.at("/", -1) then url else url + "/" end

  fun _check_host(host: String) ? =>
    // Browsers interpret a numeric last label as an IPv4 address.
    let parts: Array[String] val = host.split(".")
    let last = parts(parts.size() - 1)?
    for part in parts.values() do
      if (part == "") or part.at("-") or part.at("-", -1) then error end
      for c in part.values() do
        if not _Route.safe(c) or (c == '_') then error end
      end
    end
    if not last.lower().at("0x") then
      for c in last.values() do
        if (c < '0') or (c > '9') then return end
      end
    end
    if parts.size() != 4 then error end
    for part in parts.values() do
      if part.u8()?.string() != part then error end
    end
