use ".."
use "assert"
use "collections"
use "files"
use "itertools"
use "json"


class ref _CorralProject
  """
  A project that a scan found.
  """
  let dir: FilePath
    """
    Its directory, by the path that led to it.
    """
  let packages: Array[String]
    """
    The directories of its packages, relative to `dir`.
    """
  let dependencies: Array[(String, FilePath)]
    """
    The directories of its direct dependencies, each with the compiler's path of
    it. A project can reach a dependency through a symlink.
    """

  new ref create(
    dir': FilePath,
    packages': Array[String] = Array[String],
    dependencies': Array[(String, FilePath)] = Array[(String, FilePath)])
  =>
    dir = dir'
    packages = packages'
    dependencies = dependencies'

class WorkspaceScanner
  """
  Scans directories to find Pony modules in a given workspace folder.
  """
  let _channel: Channel

  new val create(channel: Channel) =>
    _channel = channel

  fun _scan_corral_dir(
    top_dir: FilePath,
    dependency_dirs: Set[String])
    : Array[ModuleData] val
  =>
    """
    Return the modules of the project in `top_dir`, which has a `corral.json`,
    and of the projects it depends on, with the dependencies of each. Adds the
    directory of each dependency to `dependency_dirs`.

    Projects can depend on each other. If symlinks lead to a project by several
    paths, it is read by the first one, and by its own path if one of them is
    that. On Windows, symlinks aren't resolved, so it is read by each path.
    """
    let projects = Map[String, _CorralProject]
    let top_path = CompilerPath.of_dir(top_dir.path)
    let queue = [(top_path, top_dir)]
    // This loop also gets to the dependencies that it adds.
    for (path, dir) in queue.values() do
      let is_read =
        try
          (projects(path)?.dir.path == path) or (dir.path != path)
        else
          false
        end
      if not is_read then
        let project =
          try
            _read_project(dir, top_dir)?
          else
            _CorralProject(dir)
          end
        projects(path) = project
        for (_, dependency_dir) in project.dependencies.values() do
          dependency_dirs.set(dependency_dir.path)
        end
        queue.append(project.dependencies)
      end
    end

    let result = recover trn Array[ModuleData] end
    for (path, project) in projects.pairs() do
      let dependencies = _all_dependencies(project, projects)
      for package in project.packages.values() do
        try
          // Modules are looked up by the compiler's path.
          let dir = project.dir.join(package)?.canonical()?
          let origin =
            if CompilerPath.contains(top_path, dir.path) and
              CompilerPath.contains(path, dir.path)
            then
              InProject
            else
              LinkedFromProject
            end
          result.push(
            ModuleData(
              _module_name(package), dir, dependencies, origin, path))
        end
      end
    end
    result

  fun _all_dependencies(
    project: _CorralProject,
    projects: Map[String, _CorralProject])
    : Array[FilePath] val
  =>
    """
    Return the directories of the direct and indirect dependencies of `project`.
    `projects` has each project by the compiler's path of its directory.

    If the project is in a dependency cycle, this includes the project itself.
    The packages that it uses can find it only here.
    """
    let result = recover trn Array[FilePath] end
    let seen = Set[String]
    // This loop also gets to the dependencies that it adds.
    let queue = Array[(String, FilePath)] .> append(project.dependencies)
    for (path, dir) in queue.values() do
      if not seen.contains(path) then
        seen.set(path)
        result.push(dir)
        try queue.append(projects(path)?.dependencies) end
      end
    end
    result

  fun _module_name(package: String): String =>
    if package.at("_corral" + Path.sep()) then
      // strip _corral prefix
      let path_elems: Array[String] val = package.split_by(Path.sep())
      let skip: USize = if path_elems.size() > 2 then 2 else 1 end
      Path.sep().join(Iter[String](path_elems.values()).skip(skip))
    else
      package
    end

  fun _read_project(
    corral_dir: FilePath,
    top_level_dir: FilePath)
    : _CorralProject ?
  =>
    """
    Read the packages and the direct dependencies of the project in
    `corral_dir`. The packages are those in its `corral.json`, and all other
    directories of the project with Pony files, except in `_corral`. Errors if
    the `corral.json` is invalid, or if a package in it doesn't exist or is
    outside the project.
    """
    // load corral.json if available
    let corral_json_path = corral_dir.join("corral.json")?
    let corral_json =
      if corral_json_path.exists() then
        _channel.log("corral.json @ " + corral_json_path.path)
        let corral_json_file = OpenFile(corral_json_path) as File
        let corral_json_str =
          corral_json_file.read_string(corral_json_file.size())
        match JSONParser.parse(consume corral_json_str)
        | let obj: JSONObject => obj
        else
          _channel.log("Invalid JSON @ " + corral_json_path.path)
          // TODO: maybe send publishDiagnostics notification for corral.json
          error
        end
      else
        _channel.log("No corral.json @ " + corral_dir.path)
        JSONObject
      end

    // extract modules from corral packages
    let all_modules: Array[String] ref = Array[String].create(32)
    let module_paths = Set[String].create(all_modules.size())
    let json_pkgs = JSONPathParser.compile("$.packages.*")?.query(corral_json)
    for json_package in json_pkgs.values() do

      let package = json_package as String
      // packages are always relative to the corral.json location
      let pp =
        try
          corral_dir.join(package)?
        else
          _channel.log(
            "Corral package pointing outside the corral dir: " + package)
          error
        end

      Fact(pp.exists(), "Package path " + pp.path + " does not exist")?
      if not module_paths.contains(pp.path) then
        module_paths.set(pp.path)
        all_modules.push(package)
      end
    end
    // find additional modules inside `dir` not listed in corral.json packages
    // some projects don't list their packages
    // but ignore anything inside _corral dir
    let walk_handler =
      object is WalkHandler
        var pony_modules: Set[String] = Set[String].create(4)
        fun ref apply(
          dir_path: FilePath val,
          dir_entries: Array[String val] ref)
        =>
          // do not descend into _corral dir
          if Path.base(dir_path.path) == "_corral" then
            _channel.log("_scan_corral Ignoring " + dir_path.path)
            dir_entries.clear()
            return
          else
            let has_pony_file = Iter[String val](dir_entries.values())
                .any({(a) => Path.ext(a) == "pony" })
            if has_pony_file and not pony_modules.contains(dir_path.path) then
              pony_modules.set(dir_path.path)
            end
          end
      end
    corral_dir.walk(walk_handler)

    for mod in walk_handler.pony_modules.values() do
      if not module_paths.contains(mod) then
        let module_str = Path.rel(corral_dir.path, mod)?
        module_paths.set(mod)
        all_modules.push(module_str)
      end
    end

    let dependencies = Array[(String, FilePath)]
    let locators =
      JSONPathParser.compile("$.deps.*.locator")?.query(corral_json)
    for maybe_locator in locators.values() do
      try
        let locator = Locator(maybe_locator as String)
        let dir =
          if locator.is_local_direct() then
            // locate packages relative to this corral directory
            corral_dir.join(locator.path())?
          else
            // TODO: trigger a corral fetch command
            // when _corral dir is not yet there
            //
            // resolve dependency paths relative to the root corral dir
            // as this is where corral is putting all aggregated top-level
            // dependencies
            top_level_dir.join("_corral")?.join(locator.flat_name())?
          end
        dependencies.push((CompilerPath.of_dir(dir.path), dir))
      end
    end
    _CorralProject(corral_dir, all_modules, dependencies)

  fun scan(folder: FilePath): Array[ModuleData] val =>
    """
    Scan a folder for Pony modules. `folder` must have the compiler's path.

    A module is a directory with .pony files in it.

    A corral.json helps discover modules and configure their dependencies for
    successful compilation.
    """
    let that: WorkspaceScanner box = this
    let handler =
      object is WalkHandler
        var modules: Map[String, ModuleData] iso =
          Map[String, ModuleData].create(1)
        let dependency_dirs: Set[String] = Set[String]

        fun ref apply(
          dir_path: FilePath val,
          dir_entries: Array[String val] ref)
        =>
          if Path.base(dir_path.path) == "_corral" then
            dir_entries.clear()
            return
          else
            let is_corral = {(a: String val): Bool => a == "corral.json" }
            let has_pony_ext = {(a: String val): Bool => Path.ext(a) == "pony" }
            // first look for a `corral.json` file
            if not dependency_dirs.contains(dir_path.path) then
              if Iter[String val](dir_entries.values()).any(is_corral) then
                for module in
                  that._scan_corral_dir(dir_path, dependency_dirs).values()
                do
                  let path = module.folder.path
                  modules(path) =
                    try module.combine(modules(path)?) else module end
                end
                // if no `corral.json` could be found, search for `.pony` files
              elseif
                Iter[String val](dir_entries.values()).any(has_pony_ext)
              then
                try
                  // not inside a known workspace
                  let main_workspace_name: String =
                    if dir_path.path == folder.path then
                      Path.base(dir_path.path)
                    else
                      Path.rel(folder.path, dir_path.path)?
                    end
                  let module =
                    ModuleData(main_workspace_name, dir_path, [], NoProject, "")
                  modules.insert_if_absent(
                    dir_path.path,
                    module
                  )
                end
              end
            end
          end
      end
    folder.walk(handler)

    let modules = handler.modules = Map[String, ModuleData].create()
    _channel.log(modules.size().string() + " Modules found in " + folder.path)
    let num_modules = modules.size()
    let result =
      recover val
        Iter[ModuleData]((consume modules).values())
          .collect(Array[ModuleData].create(num_modules))
      end
    for p in result.values() do
      _channel.log("Found module: " + p.debug())
    end
    result
