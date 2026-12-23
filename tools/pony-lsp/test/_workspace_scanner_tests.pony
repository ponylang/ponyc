use "collections"
use "files"
use "itertools"
use "pony_test"
use ".."
use "../workspace"

primitive \nodoc\ _WorkspaceScannerTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(WsTest(_WorkspaceWithCorralJSONTest))
    test(WsTest(_WorkspaceWithCorralAndTransitiveDeps))
    test(WsTest(_WorkspaceWithCorralAndCyclicDependencies))
    test(WsTest(_WorkspaceWithEscapingCorralPackagePaths))
    test(WsTest(_WorkspaceWithBrokenCorral))
    test(WsTest(_WorkspaceWithoutCorral))
    test(WsTest(_WorkspaceWithoutCorralDir))
    test(WsTest(_WorkspaceModuleAtRootTest))
    test(WsTest(_ScannerDiamondTest))
    test(WsTest(_ScannerLayoutTest.broken_dependency()))
    test(WsTest(_ScannerLayoutTest.between()))
    test(WsTest(_ScannerLayoutTest.outside()))
    test(WsTest(_ScannerLayoutTest.outside_module()))
    test(WsTest(_ScannerLayoutTest.outside_cycle()))
    test(WsTest(_ScannerLayoutTest.absolute()))
    test(WsTest(_ScannerLayoutTest.repository_subdirectory()))
    test(WsTest(_ScannerOutsideSharedTest.with_lib()))
    test(WsTest(_ScannerOutsideSharedTest.without_lib()))
    test(WsTest(_ScannerOutsideDirectoryTest))
    test(WsTest(_ScannerLayoutTest.enclosing()))
    test(WsTest(_ScannerLayoutTest.enclosing_scanned()))
    test(_CombineModulesTest)
    test(WsTest(_ScannerNestedCorralTest))
    ifdef not windows then test(WsTest(_ScannerNetworkProjectTest)) end
    ifdef not windows then
      // On Windows, neither the compiler nor the server resolves symlinks.
      test(WsTest(_ScannerLinkedPackageTest))
      test(WsTest(_ScannerSharedPackageTest.linked_dependency()))
      test(WsTest(_ScannerSharedPackageTest.linked_package()))
      test(WsTest(_ScannerSharedPackageTest.without_project()))
      test(WsTest(_ScannerProjectCycleTest))
      test(WsTest(_ScannerLayoutTest.link_first()))
      test(WsTest(_ScannerLayoutTest.cycle_outside()))
      test(WsTest(_ScannerLayoutTest.nested()))
      test(WsTest(_ScannerLayoutTest.linked_package()))
    end

class \nodoc\ iso _WorkspaceWithCorralJSONTest is WsUnitTest
  fun name(): String => "workspace/scanner/corral/single"

  fun setup_workspace(ws: WorkspaceBuilder ref) =>
    ws.file(
      "corral.json",
      """
      {
        "packages": ["foo"],
        "deps": [
          {
            "locator": "github.com/ponylang/package1.git",
            "version": "0.6.2"
          }
        ],
        "info": {
          "description": "WSTest",
          "homepage": "",
          "license": "",
          "documentation_url": "",
          "version": "0.2.0",
          "name": "lsp-test"
        }
      }
    """)
    ws.dir("foo")
      .file("main.pony", PonyMainSrc())
      .dir("test").file("main.pony", PonyMainSrc())
    ws.dir("_corral")
      .dir("github_com_ponylang_package1")
      .dir("package1")
      .file("main.pony", PonyMainSrc())

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let scanner =
      WorkspaceScanner(
        FileAuth(h.env.root), FakeChannel.with_stdout(h.env.out))
    let packages = scanner.scan(workspace)
    // assert we found foo and dependency package1 (with dependencies)
    let p1_name = "github_com_ponylang_package1"
    let p1_path = workspace
      .join("_corral/github_com_ponylang_package1/package1")?.path
    let p1_locator_path = workspace
      .join("_corral/github_com_ponylang_package1")?
    h.assert_eq[USize](
      3,
      packages.size(),
      "Expected scanner to detect 3 packages, got " + packages.size().string()
    )
    for package in packages.values() do
      h.assert_true(
        ["foo"; "foo/test"; "package1"].contains(
          package.name
          where predicate = {(a, b): Bool => a == b }),
        "unexpected package name " + package.name + ".")
      if package.name == "foo" then
        h.assert_eq[String](
          package.folder.path,
          workspace.join("foo")?.path
        )
        AssertDependenciesEq(h, [p1_locator_path], package.dependencies)
      elseif package.name == "foo/test" then
        h.assert_eq[String](
          package.folder.path,
          workspace.join("foo/test")?.path
        )
        AssertDependenciesEq(h, [p1_locator_path], package.dependencies)
      elseif package.name == "package1" then
        h.assert_eq[String](package.folder.path, p1_path)
        AssertDependenciesEq(h, [], package.dependencies)
      end
    end

primitive \nodoc\ AssertDependenciesEq
  fun apply(
    h: TestHelper,
    expected: Array[FilePath] box,
    actual: Array[FilePath] box,
    loc: SourceLoc = __loc)
  =>
    h.assert_eq[USize](
      expected.size(),
      actual.size(),
      "Expected " + expected.size().string() + " elements, got " +
        actual.size().string(),
      loc
    )
    let expected_strs =
      Iter[FilePath](expected.values())
        .map[String]({(fp) => fp.path })
        .collect(Array[String].create(expected.size()))
    let actual_strs =
      Iter[FilePath](actual.values())
        .map[String]({(fp) => fp.path })
        .collect(Array[String].create(actual.size()))
    h.assert_array_eq_unordered[String](
      expected_strs, actual_strs where loc = loc)

class \nodoc\ iso _WorkspaceWithCorralAndTransitiveDeps is WsUnitTest
  fun name(): String => "workspace/scanner/corral/transitive"

  fun setup_workspace(ws: WorkspaceBuilder) =>
    ws.file(
      "corral.json",
      """
      {
        "packages": ["foo"],
        "deps": [
          {
            "locator": "github.com/ponylang/package1.git",
            "version": "0.6.2"
          },
          {
            "locator": "github.com/ponylang/package2.git",
            "version": "1.2.3"
          }
        ],
        "info": {
          "description": "ws-test-transitive",
          "homepage": "",
          "license": "",
          "documentation_url": "",
          "version": "0.2.0",
          "name": "ws-test"
        }
      }
    """)
    ws.dir("foo").file("main.pony", PonyMainSrc())
    let corral_dir = ws.dir("_corral")
    corral_dir.dir("github_com_ponylang_package1").dir("p1").file("main.pony", PonyMainSrc())
    corral_dir.dir("github_com_ponylang_package2").file(
      "corral.json",
      """
    {
      "packages": [],
      "deps": [
        {
          "locator": "gitlab.com/ponyslang/package3.git",
          "version": "4.5.6"
        }
      ],
      "info": {
        "description": "ws-test-transitive package 2",
        "homepage": "",
        "license": "",
        "documentation_url": "",
        "version": "0.2.0",
        "name": "ws-test-package2"
      }
    }
    """).dir("p2").file("main.pony", PonyMainSrc())
    corral_dir.dir("gitlab_com_ponyslang_package3").dir("p3").file("schmain.pony", PonyMainSrc())

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let scanner =
      WorkspaceScanner(
        FileAuth(h.env.root), FakeChannel.with_stdout(h.env.out))
    let modules = recover ref scanner.scan(workspace).clone() end
    Sort[Array[ModuleData val], ModuleData val](modules)

    // utils
    let p1_path = workspace
      .join("_corral/github_com_ponylang_package1")?
    let p2_path = workspace
      .join("_corral/github_com_ponylang_package2")?
    let p3_path = workspace
      .join("_corral/gitlab_com_ponyslang_package3")?

    // assert we found 4 modules
    h.assert_eq[USize](4, modules.size())

    // p1 with no dependencies
    let p1 = modules.shift()?
    h.assert_eq[String]("p1", p1.name)
    h.assert_eq[String](
      p1_path.join("p1")?.path,
      p1.folder.path
    )
    AssertDependenciesEq(h, [], p1.dependencies)

    // p2 with p3 as dependency
    let p2 = modules.shift()?
    h.assert_eq[String]("p2", p2.name)
    h.assert_eq[String](
      p2_path.join("p2")?.path,
      p2.folder.path
    )
    AssertDependenciesEq(h, [p3_path], p2.dependencies)

    // p3 without dependencies
    let p3 = modules.shift()?
    h.assert_eq[String]("p3", p3.name)
    h.assert_eq[String](
      p3_path.join("p3")?.path,
      p3.folder.path
    )
    AssertDependenciesEq(h, [], p3.dependencies)

    // - foo  - with correct dependencies (p1, p2, p3)
    let p0 = modules.shift()?
    h.assert_eq[String]("foo", p0.name)
    h.assert_eq[String](workspace.join("foo")?.path, p0.folder.path)
    AssertDependenciesEq(h, [p1_path; p2_path; p3_path], p0.dependencies)

class \nodoc\ iso _WorkspaceWithCorralAndCyclicDependencies is WsUnitTest
  fun name(): String => "workspace/scanner/corral/cyclic"

  fun setup_workspace(ws: WorkspaceBuilder) =>
    ws.file(
      "corral.json",
      """
      {
        "packages": ["cyclic"],
        "deps": [
          {
            "locator": "github.com/ponylang/package1.git",
            "version": "0.6.2"
          },
          {
            "locator": "github.com/ponylang/package2.git",
            "version": "1.2.3"
          }
        ],
        "info": {
          "description": "ws-test-cyclic",
          "homepage": "",
          "license": "",
          "documentation_url": "",
          "version": "0.2.0",
          "name": "ws-test"
        }
      }
    """)
    ws.dir("cyclic").file("main.pony", PonyMainSrc())
    let corral_dir = ws.dir("_corral")
    corral_dir.dir("github_com_ponylang_package1").file(
      "corral.json",
      """
      {
        "packages": [],
        "deps": [
          {
            "locator": "github.com/ponylang/package2.git",
            "version": "1.2.3"
          }
        ],
        "info": {
          "description": "ws-test-cyclic-p1",
          "homepage": "",
          "license": "",
          "documentation_url": "",
          "version": "0.2.0",
          "name": "ws-test"
        }
      }
    """).dir("p1").file("main.pony", PonyMainSrc())
    corral_dir.dir("github_com_ponylang_package2").file(
      "corral.json",
      """
      {
        "packages": ["p2"],
        "deps": [
          {
            "locator": "github.com/ponylang/package1.git",
            "version": "0.6.2"
          }
        ],
        "info": {
          "description": "ws-test-cyclic-p2",
          "homepage": "",
          "license": "",
          "documentation_url": "",
          "version": "0.2.0",
          "name": "ws-test"
        }
      }
    """).dir("p2").file("main.pony", PonyMainSrc())

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let scanner =
      WorkspaceScanner(
        FileAuth(h.env.root), FakeChannel.with_stdout(h.env.out))
    let modules = recover ref scanner.scan(workspace).clone() end
    Sort[Array[ModuleData val], ModuleData val](modules)
    // debugging
    for module in modules.values() do
      h.log(module.string())
    end

    // utils
    let p1_path = workspace
      .join("_corral/github_com_ponylang_package1")?
    let p2_path = workspace
      .join("_corral/github_com_ponylang_package2")?

    // assert we found 3 modules
    h.assert_eq[USize](3, modules.size())

        // p1 depending on p2
    let p1 = modules.shift()?
    h.assert_eq[String]("p1", p1.name)
    h.assert_eq[String](
      p1_path.join("p1")?.path,
      p1.folder.path
    )
    // A package of p2 that p1 uses can use p1.
    AssertDependenciesEq(h, [p1_path; p2_path], p1.dependencies)

    // p2 depending on p1
    let p2 = modules.shift()?
    h.assert_eq[String]("p2", p2.name)
    h.assert_eq[String](
      p2_path.join("p2")?.path,
      p2.folder.path
    )
    AssertDependenciesEq(h, [p1_path; p2_path], p2.dependencies)

    // - cyclic  - with correct dependencies (p1, p2)
    let p0 = modules.shift()?
    h.assert_eq[String]("cyclic", p0.name)
    h.assert_eq[String](
      workspace.join("cyclic")?.path,
      p0.folder.path
    )
    AssertDependenciesEq(h, [p1_path; p2_path], p0.dependencies)

class \nodoc\ iso _WorkspaceWithBrokenCorral is WsUnitTest
  fun name(): String => "workspace/scanner/invalid_json"

  fun setup_workspace(ws: WorkspaceBuilder) =>
    ws.file(
      "corral.json",
      """
      {
        "packages": ["broken"],
        "deps": [
          {
            "locator": "github.com/ponylang/package2.git",
            "version": "1.2.3"
          }
        ],
        "info": {
          "description": "ws-test-broken",
          "homepage": "",
          "license": "",
          "documentation_url": "",
          "version": "0.2.0",
          "name": "ws-test-broken"
        }
    """)
    ws.dir("broken").file("main.pony", PonyMainSrc())
    ws.dir("_corral").file("main.pony", PonyMainSrc()) // should be ignored

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let scanner =
      WorkspaceScanner(
        FileAuth(h.env.root), FakeChannel.with_stdout(h.env.out))
    let modules = recover ref scanner.scan(workspace).clone() end
    Sort[Array[ModuleData val], ModuleData val](modules)
    // debugging
    for module in modules.values() do
      h.log(module.string())
    end


    // assert we found 1 module
    h.assert_eq[USize](1, modules.size())
    let p0 = modules(0)?
    h.assert_eq[String]("broken", p0.name)
    h.assert_eq[String](
      workspace.join("broken")?.path,
      p0.folder.path
    )
    AssertDependenciesEq(h, [], p0.dependencies)

class \nodoc\ iso _WorkspaceWithEscapingCorralPackagePaths is WsUnitTest
  """
  Entries in `packages` that aren't a package of the project are ignored: one
  outside of the project, one that doesn't exist, and one that isn't a string.
  The others and the dependencies are still found.
  """
  fun name(): String => "workspace/scanner/escaping_packages"

  fun setup_workspace(ws: WorkspaceBuilder) =>
    ws.dir("outside").file("main.pony", PonyMainSrc())
    let app = ws.dir("app")
    app.file(
      "corral.json",
      """
      {
        "packages": ["../outside", "missing", 1, "last"],
        "deps": [{"locator": "github.com/ponylang/package2.git"}]
      }
      """)
    app.dir("last").file("main.pony", PonyMainSrc())

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    h.long_test(20_000_000_000)
    let app = workspace.canonical()?.join("app")?
    let channel = _LogCounter(h, "Ignoring package ")
    let modules = WorkspaceScanner(FileAuth(h.env.root), channel).scan(app)
    channel.expect(3)
    h.assert_eq[USize](1, modules.size())
    h.assert_eq[String](app.join("last")?.path, modules(0)?.folder.path)
    AssertDependenciesEq(
      h,
      [app.join("_corral/github_com_ponylang_package2")?],
      modules(0)?.dependencies)

class \nodoc\ iso _WorkspaceWithoutCorral is WsUnitTest
  fun name(): String => "workspace/scanner/no_corral"

  fun setup_workspace(ws: WorkspaceBuilder) =>
    let d = ws.dir("scratch")
    d.file("main.pony", PonyMainSrc())
    d.dir("test").file("main.pony", PonyMainSrc())
    ws.dir("lib").file("foo.pony", "primitive _Foo")
    ws.dir("examples").dir("example_01").file("main.pony", PonyMainSrc())

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let scanner =
      WorkspaceScanner(
        FileAuth(h.env.root), FakeChannel.with_stdout(h.env.out))
    let modules = recover ref scanner.scan(workspace).clone() end
    Sort[Array[ModuleData val], ModuleData val](modules)
    // debugging
    for module in modules.values() do
      h.log(module.string())
    end

    // assert we found 4 modules
    h.assert_eq[USize](4, modules.size())

    let p0 = modules(0)?
    h.assert_eq[String]("examples/example_01", p0.name)
    h.assert_eq[String](
      workspace.join("examples/example_01")?.path,
      p0.folder.path
    )
    AssertDependenciesEq(h, [], p0.dependencies)

    let p1 = modules(1)?
    h.assert_eq[String]("lib", p1.name)
    h.assert_eq[String](
      workspace.join("lib")?.path,
      p1.folder.path
    )
    AssertDependenciesEq(h, [], p1.dependencies)

    let p2 = modules(2)?
    h.assert_eq[String]("scratch", p2.name)
    h.assert_eq[String](
      workspace.join("scratch")?.path,
      p2.folder.path
    )
    AssertDependenciesEq(h, [], p2.dependencies)

    let p3 = modules(3)?
    h.assert_eq[String]("scratch/test", p3.name)
    h.assert_eq[String](
      workspace.join("scratch/test")?.path,
      p3.folder.path
    )
    AssertDependenciesEq(h, [], p3.dependencies)

class \nodoc\ iso _WorkspaceWithoutCorralDir is WsUnitTest
  fun name(): String => "workspace/scanner/missing_corral_dir"

  fun setup_workspace(ws: WorkspaceBuilder) =>
    ws.file(
      "corral.json",
      """
      {
        "packages": ["no_dir"],
        "deps": [
          {
            "locator": "github.com/ponylang/package1.git",
            "version": "0.6.2"
          }
        ],
        "info": {
          "description": "ws-test-no-dir",
          "homepage": "",
          "license": "",
          "documentation_url": "",
          "version": "0.2.0",
          "name": "ws-test"
        }
      }
    """)
    ws.dir("no_dir").file("main.pony", PonyMainSrc())

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let scanner =
      WorkspaceScanner(
        FileAuth(h.env.root), FakeChannel.with_stdout(h.env.out))
    let modules = recover ref scanner.scan(workspace).clone() end
    Sort[Array[ModuleData val], ModuleData val](modules)
    // debugging
    for module in modules.values() do
      h.log(module.string())
    end

    h.assert_eq[USize](1, modules.size())

    let p0 = modules.shift()?
    h.assert_eq[String]("no_dir", p0.name)
    h.assert_eq[String](
      workspace.join("no_dir")?.path,
      p0.folder.path
    )
    AssertDependenciesEq(
      h,
      [workspace.join("_corral/github_com_ponylang_package1")?],
      p0.dependencies)

class \nodoc\ iso _WorkspaceModuleAtRootTest is WsUnitTest
  """
  A module in the scanned folder itself is named after the folder.
  """
  fun name(): String => "workspace/scanner/module_at_root"

  fun setup_workspace(ws: WorkspaceBuilder) =>
    ws.file("main.pony", PonyMainSrc())

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let auth = FileAuth(h.env.root)
    for path in [workspace.path; workspace.path + "/"].values() do
      let folder = WorkspaceFolders(auth, [path]).folders(0)?.path
      let scanner = WorkspaceScanner(FileAuth(h.env.root), FakeChannel)
      let modules = scanner.scan(folder)
      h.assert_eq[USize](1, modules.size())
      h.assert_eq[String](Path.base(workspace.path), modules(0)?.name)
    end

class \nodoc\ iso _ScannerLinkedPackageTest is WsUnitTest
  """
  A package in corral.json that is a symlink is found by the path the compiler
  reports for it, with the project's dependencies.
  """
  fun name(): String => "workspace/scanner/corral/linked_package"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.dir("elsewhere").file("foo.pony", "primitive Foo\n")
    let proj = builder.dir("proj")
    proj.file(
      "corral.json",
      """
      {
        "packages": ["foo"],
        "deps": [ { "locator": "github.com/ponylang/dep.git" } ]
      }
      """)
    proj.dir("_corral").dir("github_com_ponylang_dep")
      .file("dep.pony", "primitive Dep\n")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let elsewhere = dir.join("elsewhere")?.canonical()?
    let proj = dir.join("proj")?
    h.assert_true(elsewhere.symlink(proj.join("foo")?))
    let dep = proj.join("_corral/github_com_ponylang_dep")?
    var found = false
    let scanner = WorkspaceScanner(FileAuth(h.env.root), FakeChannel)
    for data in scanner.scan(proj).values() do
      if data.name == "foo" then
        found = true
        h.assert_true(data.origin is LinkedFromProject)
        h.assert_eq[String](elsewhere.path, data.folder.path)
        AssertDependenciesEq(h, [dep], data.dependencies)
      end
    end
    h.assert_true(found, "package foo wasn't found")

class \nodoc\ iso _ScannerSharedPackageTest is WsUnitTest
  """
  Several projects reach the package foo through symlinks. If a project contains
  foo, foo has the dependencies of that project. Otherwise, it has those of all
  projects that have a symlink to it.
  """
  // The order in which the projects are found depends on the file system. In
  // the order of their names or their creation, foo is between these.
  let _before: Array[String] val = ["a_app"; "b_app"; "c_app"]
  let _after: Array[String] val = ["x_app"; "y_app"; "z_app"]
  let _has_project: Bool
  let _as_dependency: Bool

  new iso linked_dependency() =>
    """
    foo is in a project. The other projects list it as their package, and also
    have its project as a dependency.
    """
    _has_project = true
    _as_dependency = true

  new iso linked_package() =>
    """
    foo is in a project, and the other projects list it as their package.
    """
    _has_project = true
    _as_dependency = false

  new iso without_project() =>
    """
    foo isn't in a project, and the projects list it as their package.
    """
    _has_project = false
    _as_dependency = false

  fun name(): String =>
    "workspace/scanner/corral/shared_package/" +
      if not _has_project then
        "without_project"
      elseif _as_dependency then
        "linked_dependency"
      else
        "linked_package"
      end

  fun setup_workspace(builder: WorkspaceBuilder) =>
    for app in _before.values() do _setup_app(builder, app) end
    let foo = builder.dir("foo")
    if _has_project then _setup_project(foo, "foo", "bar") end
    foo.dir("foo").file("foo.pony", "primitive Foo\n")
    for app in _after.values() do _setup_app(builder, app) end

  fun _setup_app(builder: WorkspaceBuilder, app: String) =>
    _setup_project(builder.dir(app), "foo", "foo")

  fun _setup_project(dir: WorkspaceDirBuilder, package: String, dep: String) =>
    dir.file(
      "corral.json",
      "{\"packages\": [\"" + package + "\"], \"deps\": " +
        "[{\"locator\": \"github.com/ponylang/" + dep + ".git\"}]}")
    dir.dir("_corral")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let root = dir.canonical()?
    let foo = root.join("foo")?
    let expected = Array[FilePath]
    for apps in [_before; _after].values() do
      for app in apps.values() do
        h.assert_true(foo.join("foo")?.symlink(root.join(app + "/foo")?))
        let dep = root.join(app + "/_corral/github_com_ponylang_foo")?
        if _as_dependency then h.assert_true(foo.symlink(dep)) end
        expected.push(dep)
      end
    end
    if _has_project then
      expected.clear()
      expected.push(foo.join("_corral/github_com_ponylang_bar")?)
    end
    var found = false
    let scanner = WorkspaceScanner(FileAuth(h.env.root), FakeChannel)
    for data in scanner.scan(root).values() do
      if data.folder.path == foo.join("foo")?.path then
        found = true
        AssertDependenciesEq(h, expected, data.dependencies)
      end
    end
    h.assert_true(found, "package foo wasn't found")

class \nodoc\ iso _ScannerProjectCycleTest is WsUnitTest
  """
  Two projects depend on each other through symlinks. The scan starts from each
  of them, and reads both once each time. Each project has the other one and
  itself as a dependency.

  With three projects, a scan that follows the links in circles doesn't end, so
  the test would never fail.
  """
  let _names: Array[String] val = ["m1"; "m2"]

  fun name(): String => "workspace/scanner/corral/project_cycle"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    for name' in _names.values() do
      let deps = Array[String]
      for other in _names.values() do
        if other != name' then
          deps.push("{\"locator\": \"./" + other + "\"}")
        end
      end
      builder.dir(name')
        .file("corral.json", "{\"deps\": [" + ", ".join(deps.values()) + "]}")
        .file(name' + ".pony", "primitive P\n")
    end

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    h.long_test(20_000_000_000)
    let root = workspace.canonical()?
    for name' in _names.values() do
      for other in _names.values() do
        if other != name' then
          let link = root.join(name')?.join(other)?
          h.assert_true(root.join(other)?.symlink(link), link.path)
        end
      end
    end

    // It logs this for each `corral.json` that it reads.
    let channel = _LogCounter(h, "corral.json @ ")
    let modules = WorkspaceScanner(FileAuth(h.env.root), channel).scan(root)
    h.assert_eq[USize](2, modules.size())
    for module in modules.values() do
      let resolved = Array[String]
      for dependency in module.dependencies.values() do
        h.assert_ne[String](module.folder.path, dependency.path)
        resolved.push(Path.base(dependency.canonical()?.path))
      end
      h.assert_array_eq_unordered[String](_names, resolved, module.name)
    end
    channel.expect(4)

actor \nodoc\ _LogCounter is Channel
  """
  Counts the log messages that start with a text.
  """
  let _h: TestHelper
  let _start: String
  var _count: USize = 0

  new create(h: TestHelper, start: String) =>
    _h = h
    _start = start

  be expect(count: USize) =>
    _h.assert_eq[USize](count, _count)
    _h.complete(true)

  be log(data: String, message_type: MessageType = Debug) =>
    if data.at(_start) then _count = _count + 1 end

  be send(msg: Message val) => None
  be set_notifier(notifier: Notifier tag) => None
  be dispose() => None

class \nodoc\ iso _ScannerLayoutTest is WsUnitTest
  """
  Checks the dependencies of one module in a workspace. All paths are relative
  to the workspace. Each project has one package in its directory. A symlink in
  a project is also in the list of its packages. In a locator, ROOT is the
  workspace.
  """
  let _name: String
  let _projects: Array[(String, Array[String] val)] val
  let _links: Array[(String, String)] val
  let _scanned: String
  let _module: String
  let _expected: Array[String] val
    """
    The first one must be first, because it is from the nearest project. The
    order of the others doesn't matter.
    """

  new iso link_first() =>
    """
    The project gets to c/b by a link before it gets there by its own path. sub
    is in c/b, and still has the dependencies of the scanned project.
    """
    _name = "link_first"
    _projects =
      [ ("", ["./l"; "./c"])
        ("c", ["./b"])
        ("c/b", ["./sub"])
        ("c/b/sub", ["github.com/x/y.git"]) ]
    _links = [("l", "c/b")]
    _scanned = ""
    _module = "c/b/sub"
    // l and c/b are the same directory. Different projects depend on each.
    _expected = ["_corral/github_com_x_y"; "l"; "c"; "c/b"; "c/b/sub"]

  new iso cycle_outside() =>
    """
    Two projects use each other, and only one of them is scanned.
    """
    _name = "cycle_outside"
    _projects = [("m1", ["./m2"]); ("m2", ["./m1"])]
    _links = [("m1/m2", "m2"); ("m2/m1", "m1")]
    _scanned = "m1"
    _module = "m2"
    _expected = ["m1/m2/m1"; "m1/m2"]

  new iso nested() =>
    """
    b is in the directory of a, but isn't a dependency of it. b has its own
    dependencies.
    """
    _name = "nested"
    let corral = "_corral/github_com_x_"
    _projects =
      [ ("", ["github.com/x/a.git"; "github.com/x/c.git"])
        (corral + "a", [])
        (corral + "a/b", ["github.com/x/y.git"])
        (corral + "c", ["./l"]) ]
    _links = [(corral + "c/l", corral + "a/b")]
    _scanned = ""
    _module = corral + "a/b"
    _expected = [corral + "y"]

  new iso linked_package() =>
    """
    z has a link to a package that a contains. Only a has its dependencies.
    """
    _name = "linked_package_in_dependency"
    let corral = "_corral/github_com_x_"
    _projects =
      [ ("", ["github.com/x/r.git"])
        (corral + "r", ["./z"; "./a"])
        (corral + "r/a", ["github.com/x/y.git"])
        (corral + "r/z", []) ]
    _links = [(corral + "r/z/link", corral + "r/a")]
    _scanned = ""
    _module = corral + "r/a"
    _expected =
      [corral + "y"; corral + "r/z"; corral + "r/a"]

  new iso between() =>
    """
    a contains a dependency of the project, but doesn't have it as its own.
    """
    _name = "between"
    _projects =
      [("", ["./a/m"]); ("a", []); ("a/m", ["./n"]); ("a/m/n", [])]
    _links = []
    _scanned = ""
    _module = "a/m"
    _expected = ["a/m/n"; "a/m"]

  new iso broken_dependency() =>
    """
    The corral.json of a dependency is invalid. The other one is still found.
    """
    _name = "broken_dependency"
    _projects = [("", ["./a"; "./b"]); ("a", ["\""]); ("b", ["./c"])]
    _links = []
    _scanned = ""
    _module = ""
    _expected = ["a"; "b"; "b/c"]

  new iso outside() =>
    """
    The dependency lib is outside of the scanned project, and depends on other.
    The locator of other is relative to lib, not to the scanned project.
    """
    _name = "outside"
    _projects =
      [("app", ["../libs/lib"]); ("libs/lib", ["../other"]); ("libs/other", [])]
    _links = []
    _scanned = "app"
    _module = "app"
    _expected = ["libs/lib"; "libs/other"]

  new iso outside_module() =>
    """
    The package of a dependency outside of the scanned project has the
    dependencies of its own project.
    """
    _name = "outside_module"
    _projects =
      [("app", ["../libs/lib"]); ("libs/lib", ["../other"]); ("libs/other", [])]
    _links = []
    _scanned = "app"
    _module = "libs/lib"
    _expected = ["libs/other"]

  new iso outside_cycle() =>
    """
    Two projects next to each other are dependencies of each other.
    """
    _name = "outside_cycle"
    _projects = [("a", ["../b"]); ("b", ["../a"])]
    _links = []
    _scanned = "a"
    _module = "b"
    _expected = ["a"; "b"]

  new iso enclosing() =>
    """
    An example has the project around it as a dependency.
    """
    _name = "enclosing"
    _projects = [("", ["github.com/x/y.git"]); ("examples/one", ["../.."])]
    _links = []
    _scanned = "examples/one"
    _module = "examples/one"
    _expected = [""; "examples/one/_corral/github_com_x_y"]

  new iso enclosing_scanned() =>
    """
    The project around the example doesn't get the dependencies that are only in
    the example's directory.
    """
    _name = "enclosing_scanned"
    _projects = [("", ["github.com/x/y.git"]); ("examples/one", ["../.."])]
    _links = []
    _scanned = ""
    _module = ""
    _expected = ["_corral/github_com_x_y"]

  new iso absolute() =>
    """
    The locator of a dependency is an absolute path.
    """
    _name = "absolute"
    _projects = [("app", ["ROOT/lib"]); ("lib", [])]
    _links = []
    _scanned = "app"
    _module = "app"
    _expected = ["lib"]

  new iso repository_subdirectory() =>
    """
    A dependency is in a subdirectory of a repository. The name of the directory
    in `_corral` includes the subdirectory too.
    """
    _name = "repository_subdirectory"
    _projects = [("", ["github.com/x/y.git/a/b"])]
    _links = []
    _scanned = ""
    _module = ""
    _expected = ["_corral/github_com_x_y_a_b/a/b"]

  fun name(): String => "workspace/scanner/corral/" + _name

  fun setup_workspace(builder: WorkspaceBuilder) =>
    None

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let root = workspace.canonical()?
    // In JSON, a backslash starts an escape sequence.
    let root_text: String = root.path.clone() .> replace("\\", "/")
    for (dir, locators) in _projects.values() do
      let deps = Array[String]
      for locator' in locators.values() do
        let locator: String = locator'.clone() .> replace("ROOT", root_text)
        deps.push("{\"locator\": \"" + locator + "\"}")
      end
      let path = _join(root, dir)
      h.assert_true(path.mkdir(), path.path)
      // The scan doesn't follow symlinks to look for packages.
      let packages = Array[String]
      for (link, _) in _links.values() do
        if (Path.dir(link) == dir) or ((dir == "") and (Path.dir(link) == "."))
        then
          packages.push("\"" + Path.base(link) + "\"")
        end
      end
      _write(
        path.join("corral.json")?,
        "{\"packages\": [" + ", ".join(packages.values()) + "], \"deps\": [" +
          ", ".join(deps.values()) + "]}")?
      _write(path.join("p.pony")?, "primitive P\n")?
    end
    for (link, target) in _links.values() do
      h.assert_true(root.join(target)?.symlink(root.join(link)?), link)
    end

    let expected = Array[String]
    for path in _expected.values() do expected.push(_join(root, path).path) end
    var found = false
    let scanner = WorkspaceScanner(FileAuth(h.env.root), FakeChannel)
    for module in scanner.scan(_join(root, _scanned)).values() do
      if module.folder.path == _join(root, _module).path then
        found = true
        let paths = Array[String]
        for dependency in module.dependencies.values() do
          paths.push(dependency.path)
        end
        h.assert_array_eq_unordered[String](expected, paths)
        h.assert_eq[String](expected(0)?, paths(0)?)
      end
    end
    h.assert_true(found, "module not found")

  fun _join(root: FilePath, path: String): FilePath =>
    try root.join(path)? else root end

  fun _write(path: FilePath, text: String) ? =>
    with file = CreateFile(path) as File do file.write(text) end

class \nodoc\ iso _ScannerOutsideSharedTest is WsUnitTest
  """
  Several projects next to each other have the project lib as a dependency. lib
  has a dependency in a repository.
  """
  // The order in which the projects are found depends on the file system. In
  // `with_lib`, lib is between these in the order of their names and of their
  // creation.
  let _apps: Array[String] val = ["a_app"; "b_app"; "x_app"; "y_app"]
  let _scans_lib: Bool

  new iso with_lib() =>
    """
    lib is in the scanned folder. It gets its own scan, so its dependency is in
    its own directory.
    """
    _scans_lib = true

  new iso without_lib() =>
    """
    lib isn't in the scanned folder. Its dependency is in the `_corral` of the
    project with the lowest path that uses it.
    """
    _scans_lib = false

  fun name(): String =>
    "workspace/scanner/corral/outside_shared/" +
      if _scans_lib then "with_lib" else "without_lib" end

  fun setup_workspace(builder: WorkspaceBuilder) =>
    let apps = builder.dir("apps")
    for app in _apps.values() do
      if _scans_lib and (app == "x_app") then _setup_lib(apps.dir("lib")) end
      let locator = if _scans_lib then "../lib" else "../../lib" end
      apps.dir(app)
        .file(
          "corral.json",
          "{\"packages\": [], \"deps\": [{\"locator\": \"" + locator + "\"}]}")
        .file("app.pony", "primitive App\n")
    end
    if not _scans_lib then _setup_lib(builder.dir("lib")) end

  fun _setup_lib(dir: WorkspaceDirBuilder) =>
    dir
      .file(
        "corral.json",
        "{\"packages\": [], \"deps\": [{\"locator\": \"github.com/x/y.git\"}]}")
      .file("lib.pony", "primitive Lib\n")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let root = dir.canonical()?
    let apps = root.join("apps")?
    let lib = if _scans_lib then apps.join("lib")? else root.join("lib")? end
    let remote = "_corral/github_com_x_y"
    let expected = Array[String]
    if _scans_lib then
      expected.push(lib.join(remote)?.path)
    else
      expected.push(apps.join(_apps(0)?)?.join(remote)?.path)
    end
    var found = false
    let scanner = WorkspaceScanner(FileAuth(h.env.root), FakeChannel)
    for module in scanner.scan(apps).values() do
      if module.folder.path == lib.path then
        found = true
        h.assert_true(module.origin is
          if _scans_lib then InProject else LinkedFromProject end)
        let paths = Array[String]
        for dependency in module.dependencies.values() do
          paths.push(dependency.path)
        end
        h.assert_array_eq[String](expected, paths)
      end
    end
    h.assert_true(found, "lib wasn't found")

class \nodoc\ iso _ScannerOutsideDirectoryTest is WsUnitTest
  """
  A dependency outside of the project has no `corral.json`. It is used, but not
  searched for packages, because it can be a large directory. One on another
  computer is ignored.
  """
  fun name(): String => "workspace/scanner/corral/outside_directory"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.dir("plain").dir("package").file("p.pony", "primitive P\n")
    let locators = [ "../plain"; "//host/share/lib"; "//?/UNC/host/share/lib" ]
    ifdef windows then
      // In JSON, a backslash starts an escape sequence.
      locators.push("\\\\\\\\host\\\\share\\\\lib")
    end
    let deps = Array[String]
    for locator in locators.values() do
      deps.push("{\"locator\": \"" + locator + "\"}")
    end
    builder.dir("app")
      .file(
        "corral.json",
        "{\"packages\": [], \"deps\": [" + ", ".join(deps.values()) + "]}")
      .file("app.pony", "primitive App\n")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let root = dir.canonical()?
    let modules =
      WorkspaceScanner(FileAuth(h.env.root), FakeChannel).scan(
        root.join("app")?)
    h.assert_eq[USize](1, modules.size())
    h.assert_eq[String](root.join("app")?.path, modules(0)?.folder.path)
    AssertDependenciesEq(h, [root.join("plain")?], modules(0)?.dependencies)

class \nodoc\ iso _ScannerNestedCorralTest is WsUnitTest
  """
  The scanned project gets to lib through another dependency. lib has its own
  `_corral`, for example because somebody works on it alone. Its package can use
  what is there, after what is in the `_corral` of the scanned project.
  """
  fun name(): String => "workspace/scanner/corral/nested_corral"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.file("corral.json", _corral_json("libs/a"))
    let libs = builder.dir("libs")
    libs.dir("a").file("corral.json", _corral_json("../lib"))
    let lib = libs.dir("lib")
    lib.file("corral.json", _corral_json("github.com/x/y.git"))
    lib.file("lib.pony", "primitive Lib\n")
    lib.dir("_corral").dir("github_com_x_y").file("y.pony", "primitive Y\n")

  fun _corral_json(locator: String): String =>
    "{\"packages\": [], \"deps\": [{\"locator\": \"" + locator + "\"}]}"

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let root = dir.canonical()?
    let lib = root.join("libs/lib")?
    var found = false
    let scanner = WorkspaceScanner(FileAuth(h.env.root), FakeChannel)
    for module in scanner.scan(root).values() do
      if module.folder.path == lib.path then
        found = true
        // The scanned project contains lib, so lib gets its dependencies too.
        let expected =
          [ root.join("_corral/github_com_x_y")?.path
            root.join("libs/a")?.path
            lib.path
            lib.join("_corral/github_com_x_y")?.path ]
        let paths = Array[String]
        for dependency in module.dependencies.values() do
          paths.push(dependency.path)
        end
        h.assert_array_eq_unordered[String](expected, paths)
        h.assert_eq[String](expected(0)?, paths(0)?)
      end
    end
    h.assert_true(found, "lib wasn't found")

class \nodoc\ iso _ScannerNetworkProjectTest is WsUnitTest
  """
  A project with a network path can use a dependency on the same computer.

  Except on Windows, `//a/b` is another name for `/a/b`, so this doesn't need a
  network there. The scanner gets a path that isn't the compiler's.
  """
  fun name(): String => "workspace/scanner/corral/network_project"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.dir("lib").file("lib.pony", "primitive Lib\n")
    builder.dir("app")
      .file(
        "corral.json",
        "{\"packages\": [], \"deps\": [{\"locator\": \"../lib\"}]}")
      .file("app.pony", "primitive App\n")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let auth = FileAuth(h.env.root)
    let root = "/" + dir.canonical()?.path
    let app = FilePath(auth, root + "/app")
    let modules = WorkspaceScanner(auth, FakeChannel).scan(app)
    h.assert_eq[USize](1, modules.size())
    AssertDependenciesEq(
      h, [FilePath(auth, root + "/lib")], modules(0)?.dependencies)

class \nodoc\ iso _CombineModulesTest is UnitTest
  """
  Combining two modules for the same folder gives the same dependencies in the
  same order, whichever comes first.
  """
  fun name(): String => "workspace/module_data/combine"

  fun apply(h: TestHelper) ? =>
    // Two projects have the module.
    _check(h, LinkedFromProject, ("/w/a", "/w/a"), ("/w/b", "/w/b"), 2)?
    // Two scans read the same project, which is outside of them.
    _check(h, LinkedFromProject, ("/w/lib", "/w/a"), ("/w/lib", "/w/b"), 1)?
    // A scan starts from the project, and another from the project around it.
    _check(h, InProject, ("/w/lib", "/w"), ("/w/lib", "/w/lib"), 2)?

  fun _check(
    h: TestHelper,
    origin: ModuleOrigin,
    first: (String, String),
    second: (String, String),
    count: USize) ?
  =>
    """
    `first` and `second` are the project and the start of the scan. The
    dependency of `first` must be the first one of `count`.
    """
    let auth = FileAuth(h.env.root)
    let folder = FilePath(auth, "/w/lib")
    let a =
      ModuleData(
        "lib", folder, [FilePath(auth, "/x/2")], origin, first._1, first._2)
    let b =
      ModuleData(
        "lib", folder, [FilePath(auth, "/x/1")], origin, second._1, second._2)
    for combined in [a.combine(b); b.combine(a)].values() do
      h.assert_eq[USize](count, combined.dependencies.size())
      h.assert_eq[String](
        FilePath(auth, "/x/2").path, combined.dependencies(0)?.path)
    end

class \nodoc\ iso _ScannerDiamondTest is WsUnitTest
  """
  Two dependencies of a project use the same one. Both have its dependencies.
  """
  fun name(): String => "workspace/scanner/corral/diamond"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.file("corral.json", _deps(["a"; "b"]))
    let corral = builder.dir("_corral")
    for (name', deps) in
      [ as (String, Array[String] val):
        ("a", ["c"]); ("b", ["c"]); ("c", ["d"]); ("d", []) ].values()
    do
      corral.dir("github_com_x_" + name')
        .file("corral.json", _deps(deps))
        .file("p.pony", "primitive P\n")
    end

  fun _deps(names: Array[String] val): String =>
    let locators = Array[String]
    for name' in names.values() do
      locators.push("{\"locator\": \"github.com/x/" + name' + ".git\"}")
    end
    "{\"deps\": [" + ", ".join(locators.values()) + "]}"

  fun apply(workspace: FilePath, h: TestHelper) ? =>
    let root = workspace.canonical()?
    var checked: USize = 0
    let scanner = WorkspaceScanner(FileAuth(h.env.root), FakeChannel)
    for module in scanner.scan(root).values() do
      let name' = Path.base(module.folder.path)
      if (name' == "github_com_x_a") or (name' == "github_com_x_b") then
        AssertDependenciesEq(
          h,
          [ root.join("_corral/github_com_x_c")?
            root.join("_corral/github_com_x_d")? ],
          module.dependencies)
        checked = checked + 1
      end
    end
    h.assert_eq[USize](2, checked)
