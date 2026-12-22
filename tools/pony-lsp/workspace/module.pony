use "collections"
use "files"
use "itertools"
use "json"

type ModuleOrigin is (InProject | LinkedFromProject | NoProject)
  """
  How the scanner found a module. Projects can reach a module that another
  project contains, through a symlink.
  """

primitive InProject
  """
  The module is in the directory of a project with a `corral.json`. That
  project has the right dependencies for it.
  """
  fun rank(): U8 => 2

primitive LinkedFromProject
  """
  A project with a `corral.json` reaches the module through a symlink. The module
  isn't in the project's directory.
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

  new val create(
    name': String,
    folder': FilePath,
    dependencies': Array[FilePath] val,
    origin': ModuleOrigin)
  =>
    name = name'
    folder = folder'
    dependencies = dependencies'
    origin = origin'

  fun val or_better(that: ModuleData): ModuleData =>
    """
    Combine this with `that`, which is for the same folder. A project that
    contains the module wins over a project that reaches it through a symlink,
    and both win over no project. If both are from projects that reach it
    through a symlink, the result has the dependencies of both, because the
    module can be used in either. Otherwise, the result of a tie is this.
    """
    if that.origin.rank() > origin.rank() then
      return that
    end
    if (that.origin is LinkedFromProject) and (origin is LinkedFromProject) then
      let all = recover trn Array[FilePath] end
      for list in [dependencies; that.dependencies].values() do
        for dependency in list.values() do all.push(dependency) end
      end
      return ModuleData(name, folder, consume all, origin)
    end
    this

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
    Only compare folder, ignore name as it is derived from folder, also ignore dependencies.

    This is only for deterministic output in testing.
    """
    this.folder.path.eq(that.folder.path)

  fun lt(that: ModuleData val): Bool =>
    """
    Only compare folder, ignore name as it is derived from folder, also ignore dependencies.

    This is only for deterministic output in testing.
    """
    this.folder.path.lt(that.folder.path)

  fun gt(that: ModuleData val): Bool =>
    """
    Only compare folder, ignore name as it is derived from folder, also ignore dependencies.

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
    ModuleData.create(name, folder, [], NoProject)



