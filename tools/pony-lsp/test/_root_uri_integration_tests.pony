use ".."
use "files"
use "json"
use "pony_test"

primitive \nodoc\ _RootURIIntegrationTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_RootURIRoutesToWorkspaceTest)
    test(_RootPathRoutesToWorkspaceTest)
    test(WsTest(_WorkspaceLocationsTest))
    test(WsTest(_WorkspaceFolderChangesTest))

class \nodoc\ iso _RootURIRoutesToWorkspaceTest is UnitTest
  """
  A client that names the workspace with rootUri and sends no workspaceFolders
  has to reach its workspace.

  The initialize params carry the workspace location under one of three keys.
  Only workspaceFolders holds an array; rootUri and rootPath are both strings,
  and rootUri is a URI. A URI reaching the scanner without conversion names no
  directory, so no workspace registers and every document request comes back
  as an error.
  """
  fun name(): String => "uris/integration/root_uri_routes_to_workspace"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)

    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let workspace_uri = _ClientSpelling.uri(workspace_dir)
    let document_uri =
      _ClientSpelling.uri(Path.join(workspace_dir, "main.pony"))

    // Without a scheme, this would test a path instead of a URI.
    h.assert_true(
      workspace_uri.contains("://"),
      "expected a URI with a scheme, got " + workspace_uri)
    // _ClientSpelling escapes a space and a drive colon and nothing else, so a
    // checkout path holding a '%' would spell a URI for a different directory.
    h.assert_false(
      workspace_dir.contains("%"),
      "checkout path needs escaping this test does not do: " + workspace_dir)

    let harness =
      TestHarness.create(
        h,
        TestCompiler(h),
        object iso is MessageHandler
          var _seen: USize = 0

          fun ref handle_response(
            h: TestHelper,
            res: ResponseMessage val,
            server: BaseProtocol)
          =>
            _seen = _seen + 1
            if _seen == 1 then
              // The initialize response.
              server(LspMsg.initialized())
              server(
                RequestMessage(
                  I64(400),
                  Methods.text_document().document_symbol(),
                  JSONObject.update(
                    "textDocument",
                    JSONObject.update("uri", document_uri)))
                .into_bytes())
            elseif _seen == 2 then
              match \exhaustive\ res.err
              | let e: ResponseError val =>
                h.fail("no workspace matched the document URI: " + e.message)
              | None =>
                None
              end
              h.complete(true)
            end
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true }
        where
          after_sends = USize.max_value(),
          after_logs = USize.max_value()
      )
    // vim-lsp's default configuration: rootUri and rootPath, no
    // workspaceFolders. The extraction prefers rootUri over rootPath, so the
    // URI is what reaches the scanner.
    harness.send_to_server(
      LspMsg.initialize(
        workspace_dir
        where
          uri = workspace_uri,
          send_workspace_folders = false))

class \nodoc\ iso _RootPathRoutesToWorkspaceTest is UnitTest
  """
  A client that names the workspace with rootPath alone has to reach its
  workspace.

  rootPath is a path, not a URI, and it reaches the scanner through the same
  conversion as rootUri. This test fails if that conversion stops passing a
  plain path through.
  """
  fun name(): String => "uris/integration/root_path_routes_to_workspace"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)

    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let document_uri =
      _ClientSpelling.uri(Path.join(workspace_dir, "main.pony"))

    // _ClientSpelling escapes a space and a drive colon and nothing else, so a
    // checkout path holding a '%' would spell a URI for a different directory.
    h.assert_false(
      workspace_dir.contains("%"),
      "checkout path needs escaping this test does not do: " + workspace_dir)

    let harness =
      TestHarness.create(
        h,
        TestCompiler(h),
        object iso is MessageHandler
          var _seen: USize = 0

          fun ref handle_response(
            h: TestHelper,
            res: ResponseMessage val,
            server: BaseProtocol)
          =>
            _seen = _seen + 1
            if _seen == 1 then
              // The initialize response.
              server(LspMsg.initialized())
              server(
                RequestMessage(
                  I64(401),
                  Methods.text_document().document_symbol(),
                  JSONObject.update(
                    "textDocument",
                    JSONObject.update("uri", document_uri)))
                .into_bytes())
            elseif _seen == 2 then
              match \exhaustive\ res.err
              | let e: ResponseError val =>
                h.fail("no workspace matched the document URI: " + e.message)
              | None =>
                None
              end
              h.complete(true)
            end
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true }
        where
          after_sends = USize.max_value(),
          after_logs = USize.max_value()
      )
    harness.send_to_server(
      LspMsg.initialize(
        workspace_dir
        where
          send_workspace_folders = false,
          send_root_uri = false))

class \nodoc\ iso _WorkspaceLocationsTest is WsUnitTest
  """
  The initialize request can have any form of a `file` URI or a relative path
  for the workspace. A location that doesn't exist or isn't on this machine is
  left out.
  """
  fun name(): String => "uris/integration/workspace_locations"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.file("main.pony", PonyMainSrc())

  fun apply(dir: FilePath, h: TestHelper) ? =>
    h.long_test(20_000_000_000)
    let path = dir.canonical()?.path
    h.assert_false(path.contains("%"), "path needs escaping: " + path)
    let root = ifdef windows then "/" + path else path end
    let working_dir = FilePath(FileAuth(h.env.root), Path.cwd()).canonical()?
    let relative = Path.rel(working_dir.path, path)?
    let remote = "vscode-vfs://github/a/b"
    let missing: String = "file://" + root + "/missing"
    // The parameters, the folder that is found, and the one that isn't.
    let forms =
      [ as (JSONObject, (String | None), (String | None)):
        (JSONObject.update("rootUri", "file:" + root), path, None)
        (JSONObject.update("rootUri", "file://localhost" + root), path, None)
        (JSONObject.update("rootUri", "file://" + relative), path, None)
        (JSONObject.update("rootPath", relative), path, None)
        (_with_folders(remote, "file://" + root), path, remote)
        (_with_folders(missing, "file://" + root), path, missing)
        // Without support for workspace folders, the list doesn't count alone.
        ( JSONObject
            .update("workspaceFolders", JSONArray)
            .update("rootUri", "file://" + root),
          path,
          None )
        ( _with_support(JSONObject.update("workspaceFolders", JSONArray))
            .update("rootUri", "file://" + root),
          None,
          None )
        ( _with_support(JSONObject.update("workspaceFolders", None))
            .update("rootUri", "file://" + root),
          path,
          None )
        ( _with_support(JSONObject.update("rootPath", path)), path, None)
        (JSONObject.update("rootUri", missing), None, missing)
        (JSONObject.update("rootUri", remote), None, remote) ]
    for (params, _, _) in forms.values() do h.expect_action(params.print()) end
    for (params, folder, ignored) in forms.values() do
      let client = _InitializeClient(h, params.print(), folder, ignored)
      let all =
        if params.contains("capabilities") then
          params
        else
          params.update("capabilities", JSONObject)
        end
      LanguageServer(client, h.env, TestCompiler(h)).handle_message(
        RequestMessage(I64(1), Methods.initialize(), all))
    end

  fun _with_support(params: JSONObject): JSONObject =>
    let workspace = JSONObject.update("workspaceFolders", true)
    params.update("capabilities", JSONObject.update("workspace", workspace))

  fun _with_folders(first: String, second: String): JSONObject =>
    let folders =
      JSONArray
        .push(JSONObject.update("uri", first))
        .push(JSONObject.update("uri", second))
    JSONObject.update("workspaceFolders", folders)

actor \nodoc\ _InitializeClient is Channel
  """
  Checks that the initialize request succeeds, that one module is found in
  `folder` if there is one, and that only `ignored` gets a warning. Then
  completes an action.
  """
  let _h: TestHelper
  let _action: String
  let _expected: Array[String] = Array[String]
  let _logged: Array[String] = Array[String]

  new create(
    h: TestHelper,
    action: String,
    folder: (String | None),
    ignored: (String | None))
  =>
    _h = h
    _action = action
    match folder
    | let path: String => _expected.push("1 Modules found in " + path)
    end
    match ignored
    | let location: String =>
      _expected.push(
        "ignoring workspace folder, can't find it on this machine: " +
        location)
    end

  be log(data: String, message_type: MessageType = Debug) =>
    if data.contains(" Modules found in ") or (message_type is Warning) then
      _logged.push(data)
    end

  be send(msg: Message val) =>
    match msg
    | let response: ResponseMessage =>
      _h.assert_true(response.err is None, _action)
      _h.assert_array_eq_unordered[String](_expected, _logged, _action)
      _h.complete_action(_action)
    end

  be set_notifier(notifier: Notifier tag) => None
  be dispose() => None

class \nodoc\ iso _WorkspaceFolderChangesTest is WsUnitTest
  """
  A client that supports workspace folders sends an empty list first. The server
  scans only the folders that the client adds later, and compiles with the
  dependencies of the project in them.
  """
  fun name(): String => "uris/integration/workspace_folder_changes"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.file("main.pony", PonyMainSrc())
    builder.dir("gone").file("gone.pony", "primitive Gone\n")
    builder.dir("other")
      .file("other.pony", "primitive Other\n")
      .file(
        "corral.json", "{\"deps\": [{\"locator\": \"github.com/x/y.git\"}]}")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    h.long_test(20_000_000_000)
    h.expect_action("steps")
    h.expect_action("compiled")
    let root = dir.canonical()?
    h.assert_false(root.path.contains("%"), "path needs escaping: " + root.path)
    _FolderChangesClient(h, root)

actor \nodoc\ _FolderChangesClient is Channel
  let _h: TestHelper
  let _server: LanguageServer
  let _root: FilePath
  let _path: String
  let _scanned: Array[String] = Array[String]
  var _step: USize = 0

  new create(h: TestHelper, root: FilePath) =>
    _h = h
    _root = root
    _path = root.path
    let compiler =
      _DependenciesCompiler(
        h, _path + "/other/_corral/github_com_x_y", "compiled")
    _server = LanguageServer(this, h.env, compiler)
    let capabilities =
      JSONObject.update(
        "workspace", JSONObject.update("workspaceFolders", true))
    _request(
      Methods.initialize(),
      JSONObject
        .update("capabilities", capabilities)
        .update("workspaceFolders", JSONArray)
        .update("rootUri", _uri(""))
        .update("rootPath", _path))

  fun _uri(dir: String): String =>
    (ifdef windows then "file:///" else "file://" end) + _path + dir

  fun ref _request(method: String, params: (JSONObject | None)) =>
    _server.handle_message(RequestMessage(I64(1), method, params))

  fun ref _change(added: Array[String] val, removed: Array[String] val) =>
    """
    Send a change of the workspace folders, and a request to know when it is
    done.
    """
    let event =
      JSONObject
        .update("added", _folders(added))
        .update("removed", _folders(removed))
    _server.handle_message(
      Notification(
        Methods.workspace().did_change_workspace_folders(),
        JSONObject.update("event", event)))
    _request(
      Methods.workspace().symbol(), JSONObject.update("query", "nothing"))

  fun _folders(dirs: Array[String] val): JSONArray =>
    var folders = JSONArray
    for dir in dirs.values() do
      folders = folders.push(JSONObject.update("uri", _uri(dir)))
    end
    folders

  fun ref _expect(dirs: Array[String] val) =>
    let paths = Array[String]
    for dir in dirs.values() do paths.push(_path + dir) end
    _h.assert_array_eq[String](paths, _scanned, "step " + _step.string())
    _scanned.clear()

  be send(msg: Message val) =>
    match msg
    | let response: ResponseMessage =>
      _step = _step + 1
      match _step
      | 1 =>
        try
          let workspace = JSONNav(response.result)("capabilities")("workspace")
          let folders = workspace("workspaceFolders")
          _h.assert_true(folders("supported").as_bool()?)
          _h.assert_true(folders("changeNotifications").as_bool()?)
        else
          _h.fail("no capability for workspace folders")
        end
        _expect([])
        _change(["/other"], [])
      | 2 =>
        _expect(["/other"])
        let document = JSONObject.update("uri", _uri("/other/other.pony"))
        _server.handle_message(
          Notification(
            Methods.text_document().did_open(),
            JSONObject.update("textDocument", document)))
        _change(["/gone"], [])
      | 3 =>
        _expect(["/other"; "/gone"])
        try _h.assert_true(_root.join("gone")?.remove()) end
        _change([], ["/gone"])
      | 4 =>
        _expect(["/other"])
        // The same directory is in both, by another path.
        _change(["/other/."], ["/other"])
      | 5 =>
        _expect(["/other"])
        _change([], ["/other/."])
      | 6 =>
        _expect([])
        _h.complete_action("steps")
      end
    end

  be log(data: String, message_type: MessageType = Debug) =>
    if data.at("ignoring workspace folder") then _scanned.push(data) end
    let marker = " Modules found in "
    try
      _scanned.push(
        data.substring(data.find(marker)? + marker.size().isize()))
    end

  be set_notifier(notifier: Notifier tag) => None
  be dispose() => None
