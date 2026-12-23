use ".."
use "collections"
use "files"
use "itertools"
use "json"

type ModuleOrigin is (InProject | LinkedFromProject | NoProject)
  """
  How the scanner found a module. Projects can reach a module that another
  project contains, through a symlink or as a dependency.
  """

primitive InProject
  """
  The module is in the directory of the project that the scan started from, and
  of the project that has it as a package. Those can be the same.
  """
  fun rank(): U8 => 2

primitive LinkedFromProject
  """
  A project has the module as a package through a symlink, and the module isn't
  in that project's directory. Or the module is outside of the project that the
  scan started from.
  """
  fun rank(): U8 => 1

primitive NoProject
  """
  The module has no known dependencies.
  """
  fun rank(): U8 => 0

class val ModuleData is Comparable[ModuleData val]
  """
  Data obtained for a module during workspace scanning or ad-hoc when
  discovering new modules.

  Dependency information is only provided via workspace scanning when a
  `corral.json` file is involved.

  stdlib is an implicit dependency of all pony modules
  and is never listed here.
  """
  let name: String
  let folder: FilePath
  // dependencies, full paths
  let dependencies: Array[FilePath] val
  let origin: ModuleOrigin
  let project: String
    """
    The compiler's path of the project that it was found in, or an empty string.
    """
  let scan: String
    """
    The compiler's path of the project that the scan started from, or an empty
    string. Dependencies from repositories are in the `_corral` directory there.
    """

  new val create(
    name': String,
    folder': FilePath,
    dependencies': Array[FilePath] val,
    origin': ModuleOrigin,
    project': String,
    scan': String)
  =>
    name = name'
    folder = folder'
    dependencies = dependencies'
    origin = origin'
    project = project'
    scan = scan'

  fun val combine(that: ModuleData): ModuleData =>
    """
    Combine this with `that`, which is for the same folder. A scan that starts
    from a project around the module wins over one that only reaches the module
    through a symlink or a dependency, and both win over no project.

    Several projects can contain the module, if one is in another. Then the
    result has the dependencies of all of them, those of the nearest one first.
    The module can use a package that only an outer project depends on. The same
    applies to several projects with a symlink to it, and to a project that has
    its own `_corral` and is a dependency of a project around it.

    If several scans reach the same project from outside, the result has the
    dependencies of only one of them. They have the same ones in different
    directories, and there can be a lot of scans.
    """
    if origin.rank() != that.origin.rank() then
      return if origin.rank() > that.origin.rank() then this else that end
    end
    (let first, let second) =
      if that._is_nearer(this) then
        (that, this)
      else
        (this, that)
      end
    if (origin is LinkedFromProject) and (project == that.project) then
      return first
    end
    let all = recover trn Array[FilePath] end
    let paths = Set[String]
    for list in [first.dependencies; second.dependencies].values() do
      for dependency in list.values() do
        if not paths.contains(dependency.path) then
          paths.set(dependency.path)
          all.push(dependency)
        end
      end
    end
    ModuleData(
      first.name, folder, consume all, origin, first.project, first.scan)

  fun val _is_nearer(that: ModuleData): Bool =>
    """
    Return whether the project of this is nearer to the module than the one of
    `that`. A project with only a symlink to it is the farthest. A tie is
    decided by the path of the project. For the same project, the outermost scan
    is the nearest, or else the one with the lowest path. So the first
    dependency of a module doesn't depend on the order of the scans.
    """
    let depth = _depth()
    let that_depth = that._depth()
    if depth != that_depth then
      depth > that_depth
    elseif project != that.project then
      project < that.project
    elseif scan.size() != that.scan.size() then
      scan.size() < that.scan.size()
    else
      scan < that.scan
    end

  fun val _depth(): USize =>
    if CompilerPath.contains(project, folder.path) then
      project.size()
    else
      0
    end

  fun has_same_dependencies(that: ModuleData): Bool =>
    """
    Return whether both have the same dependencies in the same order.
    """
    if dependencies.size() != that.dependencies.size() then return false end
    for (i, dependency) in dependencies.pairs() do
      if
        try dependency.path != that.dependencies(i)?.path else true end
      then
        return false
      end
    end
    true

  fun debug(): String =>
    """
    Return a JSON string representation for logging.
    """
    var dp_arr = JSONArray
    for dp in dependencies.values() do
      dp_arr = dp_arr.push(dp.path)
    end
    JSONObject
      .update("name", name)
      .update("folder", folder.path)
      .update("dependencies", dp_arr)
      .print()

  fun string(): String iso^ =>
    debug().clone()

  fun eq(that: ModuleData val): Bool =>
    """
    Only compare folder, ignore name as it is derived from folder, also ignore
    dependencies.

    This is only for deterministic output in testing.
    """
    this.folder.path.eq(that.folder.path)

  fun lt(that: ModuleData val): Bool =>
    """
    Only compare folder, ignore name as it is derived from folder, also ignore
    dependencies.

    This is only for deterministic output in testing.
    """
    this.folder.path.lt(that.folder.path)

  fun gt(that: ModuleData val): Bool =>
    """
    Only compare folder, ignore name as it is derived from folder, also ignore
    dependencies.

    This is only for deterministic output in testing.
    """
    this.folder.path.gt(that.folder.path)

primitive ModuleDataBuilder
  """
  Build `ModuleData` from folder path.

  This exists because we cannot call other constructors from a constructor.
  """
  fun from_path(folder: FilePath): ModuleData =>
    let name = Path.base(folder.path)
    ModuleData.create(name, folder, [], NoProject, "", "")



