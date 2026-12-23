use ".."
use ws = "../workspace"
use "collections"
use "files"
use "json"
use "pony_compiler"
use "pony_test"

primitive \nodoc\ _SymlinkIntegrationTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(WsTest(_TwoURIsTest.encoded()))
    ifdef not windows then
      // On Windows, neither the compiler nor the server resolves symlinks.
      test(WsTest(_SymlinkRequestsTest))
      test(WsTest(_TwoURIsTest.linked()))
    end

class \nodoc\ iso _SymlinkRequestsTest is WsUnitTest
  """
  Requests about a project that the client opened through a symlink return
  results, and the URIs in them use the path that the client opened.
  """
  fun name(): String => "symlink/integration/requests"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    let proj = builder.dir("proj")
    proj.dir("lib").file("lib.pony", "primitive Lib\n  fun apply() => None\n")
    proj.dir("app")
      .file(
        "main.pony",
        "use \"../lib\"\n" +
        "\n" +
        "trait Named\n" +
        "  fun name(): String\n" +
        "\n" +
        "actor Main\n" +
        "  new create(env: Env) =>\n" +
        "    let h = Helper\n" +
        "    env.out.print(h.greet(\"x\"))\n" +
        "    Lib()\n")
      .file(
        "helper.pony",
        "class Helper is Named\n" +
        "  fun name(): String => \"h\"\n" +
        "  fun greet(to: String): String => name()\n")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    let link = dir.join("link")?
    h.assert_true(dir.join("proj")?.canonical()?.symlink(link))
    let server = _LspTestServer(link.path)
    let main = _ClientSpelling.uri(link.path + "/app/main.pony")
    let helper = _ClientSpelling.uri(link.path + "/app/helper.pony")
    let lib = _ClientSpelling.uri(link.path + "/lib/lib.pony")
    let docs = Methods.text_document()
    let greet_call = _position(8, 20)

    _RunLspChecks(
      h,
      server,
      "app/main.pony",
      [ _URIsCheck(docs.document_symbol(), JSONObject, [])
        _URIsCheck(docs.folding_range(), JSONObject, [])
        _URIsCheck(docs.inlay_hint(), JSONObject, [])
        _URIsCheck(
          docs.selection_range(),
          JSONObject.update("positions", JSONArray.push(_point(8, 20))),
          [])
        _URIsCheck(docs.hover(), greet_call, [])
        _URIsCheck(docs.document_highlight(), greet_call, [])
        _URIsCheck(docs.signature_help(), _position(8, 27), [])
        _URIsCheck(docs.prepare_rename(), greet_call, [])
        _URIsCheck(docs.definition(), greet_call, [helper])
        _URIsCheck(docs.type_definition(), _position(8, 18), [helper])
        _URIsCheck(docs.references(), greet_call, [main; helper])
        _URIsCheck(
          docs.rename(), greet_call.update("newName", "hello"), [main; helper])
        _URIsCheck(docs.prepare_call_hierarchy(), greet_call, [helper])
        _URIsCheck(docs.prepare_type_hierarchy(), _position(2, 6), [main])
        _URIsCheck(
          Methods.workspace().symbol(),
          JSONObject.update("query", "Main"),
          [main])
        _URIsCheck(
          Methods.type_hierarchy().subtypes(), _item(main, 2, 6), [helper])
        // The client opened no document in this directory.
        _URIsCheck(docs.definition(), _position(9, 4), [lib]) ])
    _RunLspChecks(
      h,
      server,
      "app/helper.pony",
      [ _URIsCheck(
          Methods.call_hierarchy().incoming_calls(),
          _item(helper, 2, 6),
          [main])
        _URIsCheck(
          Methods.call_hierarchy().outgoing_calls(),
          _item(helper, 2, 6),
          [helper])
        _URIsCheck(
          Methods.type_hierarchy().supertypes(), _item(helper, 0, 6), [main]) ])

  fun _position(line: I64, character: I64): JSONObject =>
    JSONObject.update("position", _point(line, character))

  fun _point(line: I64, character: I64): JSONObject =>
    JSONObject.update("line", line).update("character", character)

  fun _item(uri: String, line: I64, character: I64): JSONObject =>
    """
    The params of a hierarchy request for the declaration at a position.
    """
    let start = _point(line, character)
    JSONObject.update(
      "item",
      JSONObject
        .update("uri", uri)
        .update("selectionRange", JSONObject.update("start", start)))

class \nodoc\ val _URIsCheck
  """
  Checks that a response has a result, and which URIs are in it.
  """
  let _method: String
  let _params: JSONObject
  let _expected: Array[String] val

  new val create(
    method: String,
    params: JSONObject,
    expected: Array[String] val)
  =>
    _method = method
    _params = params
    _expected = expected

  fun lsp_method(): String => _method

  fun lsp_params(): (None | JSONObject) => _params

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    let found = Set[String]
    _collect(res.result, found)
    var empty = true
    match res.result
    | None => None
    | let array: JSONArray =>
      // A selection range that isn't found is a null in the array.
      for element in array.values() do
        if element isnt None then empty = false end
      end
    else
      empty = false
    end
    h.assert_false(empty, _method + " has no result") and
      h.assert_array_eq_unordered[String](
        _expected,
        Array[String] .> concat(found.values()),
        _method)

  fun _collect(value: JSONValue, found: Set[String]) =>
    """
    Collect the value of each `uri`, and the file URIs that are keys, as in the
    changes of a WorkspaceEdit.
    """
    match value
    | let obj: JSONObject =>
      for (key, member) in obj.pairs() do
        match member
        | let uri: String if key == "uri" => found.set(uri)
        else
          if key.at("file:") then found.set(key) end
          _collect(member, found)
        end
      end
    | let array: JSONArray =>
      for element in array.values() do _collect(element, found) end
    end

class \nodoc\ iso _TwoURIsTest is WsUnitTest
  """
  A file that is open under two URIs is one document. Diagnostics go to each
  URI it is open under.
  """
  let _linked: Bool

  new iso linked() =>
    """
    The client opened the project through a symlink, and opens the file by its
    real path too.
    """
    _linked = true

  new iso encoded() =>
    """
    The client opens the file under two URIs that differ in their encoding.
    """
    _linked = false

  fun name(): String =>
    "two_uris/integration/" + if _linked then "symlink" else "encoding" end

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.dir("proj")
      .> dir("user")
      .file(
        "main.pony",
        "actor Main\n  new create(env: Env) =>\n    Foo(\"bad\")\n")
      .file("foo.pony", "class Foo\n  new create(number: U8) => None\n")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    h.long_test(20_000_000_000)
    let proj = dir.join("proj")?.canonical()?
    let client_dir =
      if _linked then
        let link = dir.join("link")?
        h.assert_true(proj.symlink(link))
        link.path
      else
        proj.path
      end
    let second: String =
      _ClientSpelling.uri(proj.path) +
        if _linked then "/main.pony" else "/main%2Epony" end

    let errors = _DiagnosticErrors(h, proj)?
    let fileless = _DiagnosticErrors(h, proj, "main.pony")?
    with file = File(proj.join("main.pony")?) do
      file.set_length(0)
      file.write("actor Main\n  new create(env: Env) =>\n    Foo(1)\n")
    end
    let program =
      Compiler.compile(
        proj, [_DiagnosticErrors._stdlib()] where limit = PassFinaliser)
        as Program
    let auth = FileAuth(h.env.root)
    let folders = ws.WorkspaceFolders(auth, [client_dir])
    _TwoURIsClient(
      h,
      auth,
      folders,
      proj,
      client_dir,
      second,
      errors,
      fileless,
      program)

actor \nodoc\ _TwoURIsClient is (Channel & RequestSender)
  let _h: TestHelper
  let _manager: ws.WorkspaceManager
  let _client_dir: String
  let _first: String
  let _second: String
  let _foo: String
  let _expected: Array[(String, Array[String] val, (String | None))] =
    Array[(String, Array[String] val, (String | None))]
  let _published: Array[String] = Array[String]
  let _messages: Array[String] = Array[String]

  new create(
    h: TestHelper,
    auth: FileAuth,
    folders: ws.WorkspaceFolders,
    proj: FilePath,
    client_dir: String,
    second: String,
    errors: Array[Error] val,
    fileless: Array[Error] val,
    program: Program)
  =>
    _h = h
    _client_dir = client_dir
    // The server makes these URIs for files that aren't open.
    _first = Uris.from_path(client_dir + "/main.pony")
    _second = second
    _foo = Uris.from_path(client_dir + "/foo.pony")
    h.expect_action("published")
    h.expect_action("compiled")
    h.expect_action("progress")
    let compiler = _TwoURIsCompiler(h, proj.path)
    _manager =
      ws.WorkspaceManager(
        folders,
        auth,
        this,
        this,
        Client.from(
          JSONObject.update(
            "capabilities",
            JSONObject
              .update("window", JSONObject.update("workDoneProgress", true))
              .update(
                "textDocument",
                JSONObject.update("publishDiagnostics", JSONObject)))),
        compiler)

    _open(_first)
    _manager.done_compiling(proj, errors, 1)
    _expect("first open", ["first errors"; "foo errors"])

    _open(_second)
    _manager.done_compiling(proj, errors, 2)
    _expect("both open", ["first errors"; "second errors"; "foo errors"])

    _close(_first)
    _manager.done_compiling(proj, errors, 3)
    _expect("first closed", ["first clear"; "second errors"; "foo errors"])

    _manager.done_compiling(proj, program, 4)
    _expect("fixed", ["second clear"; "foo clear"], _foo)

    _open(_first)
    _close(_first)
    _expect("still open", [], _foo)

    // Another program uses this package.
    let user = FilePath(auth, Path.join(proj.path, "user"))
    _manager.done_compiling(user, errors, 5)
    _expect("broken again", ["second errors"; "foo errors"], _foo)

    // The document has a compiled file, so nothing is compiled here.
    _open(_first)
    _expect("first open again", ["first errors"; "second errors"], _foo)

    _close(_first)
    _close(_second)
    _expect("both closed", [], None)

    _manager.done_compiling(
      FilePath(auth, Path.join(proj.path, "other")),
      [Error.message("not about this package")],
      6)
    _expect(
      "unrelated program compiled",
      ["first errors"; "second clear"; "foo errors"],
      None)

    _open(_second)
    _expect("second open again", ["first clear"; "second errors"], _foo)

    _close(_second)
    _manager.done_compiling(user, [Error.message("another error")], 7)
    _expect(
      "same program without the errors",
      ["first clear"; "second clear"; "foo clear"],
      None)

    _open(_second)
    _manager.done_compiling(user, errors, 8)
    _expect("broken once more", ["second errors"; "foo errors"], _foo)
    _close(_second)
    _manager.done_compiling(proj, program, 9)
    _expect(
      "package compiled", ["first clear"; "second clear"; "foo clear"], None)
    // The program had errors in this package, so the server compiles it again.
    // The compiler of this test ignores that.
    _manager.done_compiling(user, program, 10)
    _expect("user compiled again", ["foo clear"], None)

    _open(_second)
    compiler.expect_compilation()
    _manager.did_save(_second, Notification("textDocument/didSave", None))
    _manager.done_compiling(proj, fileless, 11)
    _expect("error without a file", ["second clear"; "foo clear"], _foo)

  fun _open(uri: String) =>
    _manager.did_open(uri, Notification("textDocument/didOpen", None))

  fun _close(uri: String) =>
    _manager.did_close(uri, Notification("textDocument/didClose", None))

  fun ref _expect(
    step: String,
    published: Array[String] val,
    definition: (String | None) = None)
  =>
    """
    Expect these publications, and no others, before the response to a request
    that is sent now: the definition of `Foo`, asked for at the second URI. It
    is found when the document is known and has been compiled.
    """
    _expected.push((step, published, definition))
    _manager.goto_definition(
      _second,
      RequestMessage(
        _expected.size().i64(),
        Methods.text_document().definition(),
        JSONObject.update(
          "position",
          JSONObject.update("line", I64(2)).update("character", I64(4)))))

  fun _label(uri: String): String =>
    match uri
    | _first => "first"
    | _second => "second"
    | _foo => "foo"
    else
      _h.fail("unexpected URI: " + uri)
      uri
    end

  be send(msg: Message val) =>
    try
      match msg
      | let notification: Notification =>
        let nav = JSONNav(notification.params)
        match notification.method
        | Methods.window().show_message() =>
          _messages.push(nav("message").as_string()?)
        | Methods.progress() =>
          if nav("value")("kind").as_string()? == "begin" then
            let title = nav("value")("title").as_string()?
            if not title.at("Compiling user ") then
              _h.assert_true(
                title.at("Compiling " + Path.base(_client_dir) + " "), title)
              _h.complete_action("progress")
            end
          end
        | Methods.text_document().publish_diagnostics() =>
          let diagnostics = nav("diagnostics").as_array()?
          _published.push(
            _label(nav("uri").as_string()?) +
              if diagnostics.size() > 0 then " errors" else " clear" end)
          for diagnostic in diagnostics.values() do
            let related = JSONNav(diagnostic)("relatedInformation").as_array()?
            for info in related.values() do
              _label(JSONNav(info)("location")("uri").as_string()?)
            end
          end
        end
      | let response: ResponseMessage => _check(response)?
      end
    else
      _h.fail("invalid message: " + msg.string())
    end

  fun ref _check(response: ResponseMessage) ? =>
    (let step, let published, let definition) = _expected.shift()?
    _h.assert_array_eq_unordered[String](published, _published, step)
    match \exhaustive\ definition
    | let uri: String =>
      let locations = JSONNav(response.result).as_array()?
      _h.assert_eq[USize](1, locations.size(), step)
      _h.assert_eq[String](
        uri, JSONNav(locations(0)?)("uri").as_string()?, step)
    | None => _h.assert_true(response.result is None, step)
    end
    _published.clear()
    if _expected.size() == 0 then
      _h.assert_eq[USize](3, _messages.size())
      let message = _messages(2)?
      _h.assert_true(message.at(_client_dir + ":\n"), message)
      _h.assert_true(
        message.contains("\n" + _client_dir + "/foo.pony:2:14: "), message)
      _h.complete_action("published")
    end

  be send_request(
    method: String,
    params: (JSONObject | JSONArray | None),
    notify: (ResponseNotify | None) = None)
  =>
    match notify
    | let n: ResponseNotify =>
      n.notify(method, ResponseMessage(I64(0), JSONObject))
    end

  be log(data: String, message_type: MessageType = Debug) => None
  be set_notifier(notifier: Notifier tag) => None
  be dispose() => None

actor \nodoc\ _TwoURIsCompiler is LspCompiler
  """
  Checks that every compilation is of the package in `path` or its user, and
  completes an action when that package is compiled after `expect_compilation`.
  """
  let _h: TestHelper
  let _path: String
  var _expecting: Bool = false

  new create(h: TestHelper, path: String) =>
    _h = h
    _path = path

  be expect_compilation() =>
    _expecting = true

  be apply_settings(settings: (Settings | None)) =>
    None

  be compile(
    package: FilePath,
    paths: Array[FilePath] val,
    notify: CompilerNotify tag)
  =>
    if package.path != Path.join(_path, "user") then
      _h.assert_eq[String](_path, package.path)
      if _expecting then _h.complete_action("compiled") end
    end
