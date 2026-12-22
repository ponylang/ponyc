use ".."
use "files"
use "pony_test"

primitive \nodoc\ _ClientPathsTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_CompilerPathRelativeTest)
    test(_ClientPathsNoFolderTest)
    test(_CompilerPathContainsTest)
    ifdef not windows then
      // On Windows, neither the compiler nor the server resolves symlinks.
      test(WsTest(_CompilerPathLinkTest))
      test(WsTest(_CompilerPathMissingDirTest))
      test(WsTest(_ClientPathsLinkTest))
      test(WsTest(_ClientPathsNearestDirTest))
      test(WsTest(_ClientPathsOpenTest))
      test(WsTest(_ClientPathsOpenOutsideTest))
      test(WsTest(_ClientPathsFolderFirstTest))
      test(WsTest(_ClientPathsNestedLinksTest))
      test(WsTest(_ClientPathsSeveralLinksTest))
      test(WsTest(_ClientPathsSameNameTest))
      test(WsTest(_ClientPathsNewTargetTest))
      test(WsTest(_CompilerPathLinkedFileTest))
      test(WsTest(_ClientPathsRootLinkTest))
    end

class \nodoc\ iso _CompilerPathContainsTest is UnitTest
  fun name(): String => "compiler_path/contains"

  fun apply(h: TestHelper) =>
    let root = ifdef windows then "C:/" else "/" end
    let dir: String = root + "a/b"
    h.assert_true(CompilerPath.contains(dir, dir))
    h.assert_true(CompilerPath.contains(dir, dir + "/c/d"))
    h.assert_true(CompilerPath.contains(dir, dir + "/..c"))
    h.assert_true(CompilerPath.contains(root, dir))
    h.assert_false(CompilerPath.contains(dir, root + "a"))
    h.assert_false(CompilerPath.contains(dir, root + "a/bc"))
    h.assert_false(CompilerPath.contains(dir, root + "c"))

primitive \nodoc\ _LinkedProject
  """
  A directory `proj` with a subdirectory `sub`, and a symlink `link` to `proj`.
  """
  fun setup(builder: WorkspaceBuilder) =>
    builder.dir("proj").dir("sub")

  fun apply(dir: FilePath, h: TestHelper): (String, String) ? =>
    """
    Create the symlink. Returns the paths of `proj`, as the compiler reports it,
    and of `link`.
    """
    let proj = dir.join("proj")?.canonical()?
    let link = dir.join("link")?
    h.assert_true(proj.symlink(link))
    (proj.path, link.path)

class \nodoc\ iso _CompilerPathRelativeTest is UnitTest
  fun name(): String => "compiler_path/relative"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](
      "untitled:Untitled-1", CompilerPath.from_uri("untitled:Untitled-1"))

class \nodoc\ iso _CompilerPathLinkTest is WsUnitTest
  fun name(): String => "compiler_path/link"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    h.assert_eq[String](proj, CompilerPath.of_dir(link))
    h.assert_eq[String](proj, CompilerPath.of_dir(link + "/"))
    h.assert_eq[String](proj + "/sub", CompilerPath.of_dir(link + "/sub"))
    h.assert_eq[String](proj, CompilerPath.of_dir(proj))
    h.assert_eq[String]("/", CompilerPath.of_dir("/"))
    h.assert_eq[String](
      proj + "/a b.pony",
      CompilerPath.from_uri(_ClientSpelling.uri(link + "/a b.pony")))

class \nodoc\ iso _CompilerPathLinkedFileTest is WsUnitTest
  """
  The compiler doesn't resolve a file that is itself a symlink. A `..` after a
  symlink cancels the symlink's name. It doesn't lead to the parent of the
  symlink's target.
  """
  fun name(): String => "compiler_path/linked_file"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)
    builder.dir("other").file("b.pony", "primitive B\n")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let other = dir.join("other")?.canonical()?
    h.assert_true(other.join("b.pony")?.symlink(dir.join("proj/b.pony")?))
    h.assert_eq[String](
      proj + "/b.pony",
      CompilerPath.from_uri(_ClientSpelling.uri(link + "/b.pony")))
    h.assert_true(dir.join("proj/sub")?.symlink(other.join("link")?))
    h.assert_eq[String](
      other.path, CompilerPath.of_dir(other.path + "/link/.."))

class \nodoc\ iso _CompilerPathMissingDirTest is WsUnitTest
  """
  A document in a directory that doesn't exist yet has the same path before and
  after the directory is created.
  """
  fun name(): String => "compiler_path/missing_dir"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let uri: String = _ClientSpelling.uri(link + "/new/dir/a.pony")
    h.assert_eq[String](proj + "/new/dir/a.pony", CompilerPath.from_uri(uri))
    h.assert_true(FilePath.from(dir, "proj/new/dir")?.mkdir())
    h.assert_eq[String](proj + "/new/dir/a.pony", CompilerPath.from_uri(uri))

class \nodoc\ iso _ClientPathsNoFolderTest is UnitTest
  fun name(): String => "client_paths/no_folder"

  fun apply(h: TestHelper) =>
    let path = ifdef windows then "C:/a/b.pony" else "/a/b.pony" end
    let paths: ClientPaths ref = ClientPaths
    h.assert_eq[String](path, paths.to_client(path))
    h.assert_eq[String](Uris.from_path(path), paths.to_uri(path))

class \nodoc\ iso _ClientPathsLinkTest is WsUnitTest
  fun name(): String => "client_paths/link"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let paths: ClientPaths ref = ClientPaths
    paths.add_folder(proj, link)
    h.assert_eq[String](link, paths.to_client(proj))
    h.assert_eq[String](link + "/a.pony", paths.to_client(proj + "/a.pony"))
    h.assert_eq[String](
      _ClientSpelling.uri(link + "/sub/a b.pony"),
      paths.to_uri(proj + "/sub/a b.pony"))
    // A sibling whose name starts the same is a different directory.
    h.assert_eq[String](proj + "2/a.pony", paths.to_client(proj + "2/a.pony"))

class \nodoc\ iso _ClientPathsNearestDirTest is WsUnitTest
  """
  The client has a workspace folder at its real path, and one in it through a
  symlink. A file gets the client's path of the nearest one.
  """
  fun name(): String => "client_paths/nearest_dir"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let paths: ClientPaths ref = ClientPaths
    paths.add_folder(proj + "/sub", link + "/sub")
    paths.add_folder(proj, proj)
    h.assert_eq[String](proj + "/a.pony", paths.to_client(proj + "/a.pony"))
    h.assert_eq[String](
      link + "/sub/a.pony", paths.to_client(proj + "/sub/a.pony"))

class \nodoc\ iso _ClientPathsOpenTest is WsUnitTest
  """
  A document is identified by the URI it is open under. Opening it by another
  path doesn't change how other files in an added directory are identified.
  """
  fun name(): String => "client_paths/open"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let a: String = proj + "/a.pony"
    let b: String = proj + "/b.pony"
    let link_a: String = _ClientSpelling.uri(link + "/a.pony")
    let link_b: String = _ClientSpelling.uri(link + "/b.pony")
    let proj_a: String = _ClientSpelling.uri(a)

    let paths: ClientPaths ref = ClientPaths
    paths.add_folder(proj, link)
    h.assert_eq[String](a, paths.open(proj_a))
    h.assert_eq[String](proj_a, paths.to_uri(a))
    h.assert_eq[String](link_b, paths.to_uri(b))
    h.assert_array_eq[String]([proj_a], paths.all_uris(a))

    h.assert_eq[String](a, paths.open(link_a))
    h.assert_eq[String](link_a, paths.to_uri(a))
    h.assert_array_eq[String]([proj_a; link_a], paths.all_uris(a))

    h.assert_eq[String](a, paths.close(link_a))
    h.assert_true(paths.is_open(a))
    h.assert_eq[String](proj_a, paths.to_uri(a))

    h.assert_eq[String](a, paths.close(proj_a))
    h.assert_false(paths.is_open(a))
    h.assert_eq[String](link_a, paths.to_uri(a))
    h.assert_array_eq[String]([link_a], paths.all_uris(a))

    // None of these is the client's path in the workspace folder.
    let encoded_a: String = proj_a.clone() .> replace("a.pony", "a%2Epony")
    paths.open(proj_a)
    paths.open(encoded_a)
    paths.open(proj_a)
    h.assert_eq[String](proj_a, paths.to_uri(a))
    h.assert_eq[String](a, paths.from_uri(encoded_a))
    paths.close(proj_a)
    h.assert_eq[String](encoded_a, paths.to_uri(a))

class \nodoc\ iso _ClientPathsOpenOutsideTest is WsUnitTest
  """
  While a document that isn't in a workspace folder is open through a symlink,
  other files behind the symlink have the client's path.
  """
  fun name(): String => "client_paths/open_outside"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let link_uri: String = _ClientSpelling.uri(link + "/sub/a.pony")
    let proj_uri: String = _ClientSpelling.uri(proj + "/sub/b.pony")
    let paths: ClientPaths ref = ClientPaths

    paths.open(proj_uri)
    h.assert_eq[String](proj + "/c.pony", paths.to_client(proj + "/c.pony"))
    paths.open(link_uri)
    h.assert_eq[String](
      link + "/sub/c.pony", paths.to_client(proj + "/sub/c.pony"))
    h.assert_eq[String](link + "/c.pony", paths.to_client(proj + "/c.pony"))
    h.assert_eq[String](proj + "2/c.pony", paths.to_client(proj + "2/c.pony"))
    let outside: String = dir.canonical()?.path + "/c.pony"
    h.assert_eq[String](outside, paths.to_client(outside))

    paths.close(link_uri)
    h.assert_eq[String](proj + "/c.pony", paths.to_client(proj + "/c.pony"))

class \nodoc\ iso _ClientPathsFolderFirstTest is WsUnitTest
  """
  A file in a workspace folder has the path of the folder, also when a document
  is open through a symlink to a directory in it.
  """
  fun name(): String => "client_paths/folder_first"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let paths: ClientPaths ref = ClientPaths
    paths.add_folder(dir.canonical()?.path, dir.canonical()?.path)
    let uri: String = _ClientSpelling.uri(link + "/a.pony")
    paths.open(uri)
    h.assert_eq[String](uri, paths.to_uri(proj + "/a.pony"))
    h.assert_eq[String](proj + "/b.pony", paths.to_client(proj + "/b.pony"))

class \nodoc\ iso _ClientPathsNestedLinksTest is WsUnitTest
  """
  The client's path has a symlink to a sibling, in a directory that it also
  reaches through a symlink. Every other file gets the path with the symlinks
  that lead to it.
  """
  fun name(): String => "client_paths/nested_links"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.dir("real").dir("v1").dir("sub")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let real = dir.join("real")?.canonical()?
    let outer = dir.join("outer")?
    h.assert_true(real.symlink(outer))
    h.assert_true(real.join("v1")?.symlink(real.join("current")?))
    let paths: ClientPaths ref = ClientPaths
    paths.open(_ClientSpelling.uri(outer.path + "/current/sub/a.pony"))
    h.assert_eq[String](
      outer.path + "/current/sub/b.pony",
      paths.to_client(real.path + "/v1/sub/b.pony"))
    h.assert_eq[String](
      outer.path + "/current/b.pony",
      paths.to_client(real.path + "/v1/b.pony"))
    h.assert_eq[String](
      outer.path + "/b.pony", paths.to_client(real.path + "/b.pony"))

class \nodoc\ iso _ClientPathsSeveralLinksTest is WsUnitTest
  """
  If open documents lead to a file through several symlinks, it gets the path
  through the nearest one. The order in which they were opened doesn't matter.
  """
  fun name(): String => "client_paths/several_links"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let link2 = dir.join("link2")?
    let sub_link = dir.join("sub_link")?
    let auth = FileAuth(h.env.root)
    h.assert_true(FilePath(auth, proj).symlink(link2))
    h.assert_true(FilePath(auth, proj + "/sub").symlink(sub_link))
    let uris: Array[String] val =
      [ _ClientSpelling.uri(link + "/a.pony")
        _ClientSpelling.uri(link2.path + "/b.pony")
        _ClientSpelling.uri(sub_link.path + "/c.pony") ]
    for order in [as Array[USize] val: [0; 1; 2]; [2; 1; 0]].values() do
      let paths: ClientPaths ref = ClientPaths
      for i in order.values() do paths.open(uris(i)?) end
      h.assert_eq[String](link + "/d.pony", paths.to_client(proj + "/d.pony"))
      h.assert_eq[String](
        sub_link.path + "/d.pony", paths.to_client(proj + "/sub/d.pony"))
    end

class \nodoc\ iso _ClientPathsSameNameTest is WsUnitTest
  """
  The directories that contain a symlink and its target are different, even if
  the symlink has the name of its target.
  """
  fun name(): String => "client_paths/same_name"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.dir("real").dir("proj")
    builder.dir("links")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let root = dir.canonical()?.path
    h.assert_true(
      FilePath.from(dir, "real/proj")?.canonical()?.symlink(
        FilePath.from(dir, "links/proj")?))
    let paths: ClientPaths ref = ClientPaths
    paths.open(
      _ClientSpelling.uri(dir.path + "/links/proj/a.pony"))
    h.assert_eq[String](
      dir.path + "/links/proj/b.pony",
      paths.to_client(root + "/real/proj/b.pony"))
    h.assert_eq[String](
      root + "/real/b.pony", paths.to_client(root + "/real/b.pony"))

class \nodoc\ iso _ClientPathsNewTargetTest is WsUnitTest
  """
  An open document keeps the compiler's path when a symlink in the client's path
  gets a new target, until it is opened again.
  """
  fun name(): String => "client_paths/new_target"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)
    builder.dir("next")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let next = dir.join("next")?.canonical()?
    let uri: String = _ClientSpelling.uri(link + "/a.pony")
    let paths: ClientPaths ref = ClientPaths
    paths.open(uri)
    h.assert_true(dir.join("link")?.remove())
    h.assert_true(next.symlink(dir.join("link")?))
    h.assert_eq[String](proj + "/a.pony", paths.from_uri(uri))
    h.assert_eq[String](next.path + "/a.pony", paths.open(uri))
    h.assert_false(paths.is_open(proj + "/a.pony"))
    h.assert_eq[String](next.path + "/a.pony", paths.close(uri))

class \nodoc\ iso _ClientPathsRootLinkTest is WsUnitTest
  fun name(): String => "client_paths/root_link"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    None

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let link = dir.join("root")?
    h.assert_true(FilePath(FileAuth(h.env.root), "/").symlink(link))
    let paths: ClientPaths ref = ClientPaths
    paths.add_folder("/", link.path)
    h.assert_eq[String](link.path + "/a.pony", paths.to_client("/a.pony"))
    h.assert_eq[String](link.path + "/b/a.pony", paths.to_client("/b/a.pony"))

