use ".."
use ws = "../workspace"
use "files"
use "json"
use "pony_test"

primitive \nodoc\ _WorkspaceFoldersTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    ifdef not windows then
      // On Windows, neither the compiler nor the server resolves symlinks.
      test(WsTest(_WorkspaceFoldersLinkTest))
      test(WsTest(_LinkedFoldersTest.with_project()))
      test(WsTest(_LinkedFoldersTest.without_project()))
    end

class \nodoc\ iso _WorkspaceFoldersLinkTest is WsUnitTest
  fun name(): String => "workspace/folders/link"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    _LinkedProject.setup(builder)
    builder.dir("other")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    (let proj, let link) = _LinkedProject(dir, h)?
    let auth = FileAuth(h.env.root)
    let other = dir.join("other")?.canonical()?.path
    let folders = ws.WorkspaceFolders(auth, [link; proj; other; link + "/"])
    h.assert_eq[USize](2, folders.folders.size())
    h.assert_eq[String](proj, folders.folders(0)?.path.path)
    h.assert_eq[String](link, folders.folders(0)?.client_path)
    h.assert_eq[String](other, folders.folders(1)?.path.path)
    h.assert_eq[String](other, folders.folders(1)?.client_path)
    h.assert_true(folders.contains(proj + "/sub/a.pony"))

class \nodoc\ iso _LinkedFoldersTest is WsUnitTest
  """
  Two workspace folders have the package foo: one contains it, and the other is
  a project with a symlink to it. It is compiled with the right dependencies in
  any order of the folders.
  """
  let _has_project: Bool

  new iso with_project() =>
    """
    The folder that contains foo is a project.
    """
    _has_project = true

  new iso without_project() =>
    """
    The folder that contains foo isn't a project.
    """
    _has_project = false

  fun name(): String =>
    "workspace/folders/linked_package/" +
      if _has_project then "with_project" else "without_project" end

  fun setup_workspace(builder: WorkspaceBuilder) =>
    for dir in ["app"; "lib"].values() do
      let folder = builder.dir(dir)
      if (dir == "app") or _has_project then
        folder.file(
          "corral.json",
          "{\"packages\": [\"foo\"], " +
            "\"deps\": [{\"locator\": \"github.com/ponylang/bar.git\"}]}")
      end
      if dir == "lib" then
        folder.dir("foo").file("foo.pony", "primitive Foo\n")
      end
    end

  fun apply(dir: FilePath, h: TestHelper) ? =>
    h.long_test(20_000_000_000)
    let auth = FileAuth(h.env.root)
    let app = dir.join("app")?.canonical()?
    let lib = dir.join("lib")?.canonical()?
    h.assert_true(lib.join("foo")?.symlink(app.join("foo")?))
    let project = if _has_project then lib else app end
    let dependency: String = project.path + "/_corral/github_com_ponylang_bar"

    h.expect_action("app first")
    h.expect_action("lib first")
    for (action, paths) in
      [ as (String, Array[String] val):
        ("app first", [app.path; lib.path])
        ("lib first", [lib.path; app.path]) ].values()
    do
      let folders = ws.WorkspaceFolders(auth, paths)
      let manager =
        ws.WorkspaceManager(
          auth,
          FakeChannel,
          _NoRequests,
          Client.from(JSONObject),
          _DependenciesCompiler(h, dependency, action))
      let modules = recover trn Array[ws.ModuleData] end
      for folder in folders.folders.values() do
        let scanner = ws.WorkspaceScanner(auth, FakeChannel)
        modules.append(scanner.scan(folder.path))
      end
      manager.set_folders(folders, consume modules)
      manager.did_open(
        _ClientSpelling.uri(lib.path + "/foo/foo.pony"),
        Notification("textDocument/didOpen", None))
    end

actor \nodoc\ _NoRequests is RequestSender
  be send_request(
    method: String,
    params: (JSONObject | JSONArray | None),
    notify: (ResponseNotify | None) = None)
  =>
    None

actor \nodoc\ _DependenciesCompiler is LspCompiler
  """
  Checks that each compiled package has one expected dependency, and completes
  an action.
  """
  let _h: TestHelper
  let _dependency: String
  let _action: String

  new create(h: TestHelper, dependency: String, action: String) =>
    _h = h
    _dependency = dependency
    _action = action

  be apply_settings(settings: (Settings | None)) =>
    None

  be compile(
    package: FilePath,
    paths: Array[FilePath] val,
    notify: CompilerNotify tag)
  =>
    let found = Array[String]
    for path in paths.values() do found.push(path.path) end
    _h.assert_array_eq[String]([_dependency], found, _action)
    _h.complete_action(_action)
