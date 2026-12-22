use ".."
use "collections"
use "files"

class val WorkspaceFolder
  """
  One folder of a workspace.
  """
  let path: FilePath
    """
    The folder, with the path the compiler uses.
    """
  let client_path: String
    """
    The client's path of the folder.
    """

  new val create(path': FilePath, client_path': String) =>
    path = path'
    client_path = client_path'

class val WorkspaceFolders
  """
  Collection of folders of a workspace.

  Bundled here for easy querying if a given document is in any of those folders.
  """
  let folders: Array[WorkspaceFolder] val

  new val create(file_auth: FileAuth, client_paths: Array[String] val) =>
    """
    Construct a `WorkspaceFolders` instance from the client's paths. A folder
    given more than once, even by different paths, is included once, with the
    first path given.
    """
    let folders' = recover trn Array[WorkspaceFolder](client_paths.size()) end
    let seen = Set[String]
    for s in client_paths.values() do
      let client_folder = FilePath(file_auth, s)
      let folder = FilePath(file_auth, CompilerPath.of_dir(client_folder.path))
      if not seen.contains(folder.path) then
        seen.set(folder.path)
        folders'.push(WorkspaceFolder(folder, client_folder.path))
      end
    end
    folders = consume folders'

  fun box contains(document_path: String): Bool =>
    """
    Returns `true` if `document_path`, a path from the compiler, is in a
    workspace folder or any directory below it.
    """
    for folder in this.folders.values() do
      if CompilerPath.contains(folder.path.path, document_path) then
        return true
      end
    end
    false
