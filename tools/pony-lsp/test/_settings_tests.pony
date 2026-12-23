use ".."
use "files"
use "json"
use "pony_compiler"
use "pony_test"

primitive \nodoc\ _SettingsTests is TestList
  """
  When the compiler gets settings, and when packages are compiled again because
  of them.
  """
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    let foo = JSONObject.update("defines", JSONArray.push("FOO"))
    let bar = JSONObject.update("defines", JSONArray.push("BAR"))
    let own_foo = JSONObject.update("pony-lsp", foo)
    let own_bar = JSONObject.update("pony-lsp", bar)

    _test(
      test,
      "only_registration",
      false,
      true,
      [ ({(c) => c.initialized() }, ["settings:"])
        ({(c) => c.open() }, ["compile"])
        ({(c) => c.change(own_foo) }, ["settings: FOO"; "compile"])
        ({(c) => c.change(own_foo) }, [])
        ({(c) => c.change(own_bar) }, ["settings: BAR"; "compile"])
        ({(c) => c.change(None) }, [])
        ({(c) => c.change(JSONObject) }, ["settings:"; "compile"]) ])
    _test(
      test,
      "no_support",
      false,
      false,
      [ ({(c) => c.initialized() }, ["settings:"])
        ({(c) => c.open() }, ["compile"]) ])
    _test(
      test,
      "change_before_initialized",
      false,
      false,
      [ ({(c) => c.change(own_foo) }, ["settings: FOO"])
        ({(c) => c.initialized() }, []) ])
    // YouCompleteMe sends the settings, but doesn't have them in its answer.
    _test(
      test,
      "change_first_then_empty_answer",
      true,
      true,
      [ ({(c) => c.initialized() }, ["request"])
        ({(c) => c.change(own_foo) }, ["settings: FOO"])
        ({(c) => c.open() }, ["compile"])
        ({(c) => c.answer(None) }, [])
        ({(c) => c.change(own_bar) }, ["settings: BAR"; "compile"])
        ({(c) => c.change(JSONObject) }, ["request"])
        ({(c) => c.answer(None) }, ["settings:"; "compile"]) ])
    _test(
      test,
      "configuration",
      true,
      true,
      [ ({(c) => c.initialized() }, ["request"])
        ({(c) => c.open() }, ["compile"])
        ({(c) => c.answer(foo) }, ["settings: FOO"])
        ({(c) => c.change(None) }, ["request"])
        ({(c) => c.answer(foo) }, [])
        ({(c) => c.change(None) }, ["request"])
        ({(c) => c.answer(None) }, ["settings:"; "compile"]) ])
    // A change without settings can arrive before the first answer.
    _test(
      test,
      "empty_change_first",
      true,
      true,
      [ ({(c) => c.initialized() }, ["request"])
        ({(c) => c.change(JSONObject) }, ["request"])
        ({(c) => c.open() }, ["compile"])
        ({(c) => c.answer(foo) }, ["settings: FOO"])
        ({(c) => c.answer(foo) }, []) ])
    _test(
      test,
      "error_first",
      true,
      true,
      [ ({(c) => c.initialized() }, ["request"])
        ({(c) => c.answer_error() }, ["settings:"]) ])
    _test(
      test,
      "error_later",
      true,
      true,
      [ ({(c) => c.initialized() }, ["request"])
        ({(c) => c.answer(foo) }, ["settings: FOO"])
        ({(c) => c.change(None) }, ["request"])
        ({(c) => c.answer_error() }, []) ])
    test(_SettingsEqualTest)
    test(WsTest(_CompilerSettingsTest))

  fun tag _test(
    test: PonyTest,
    name: String,
    has_configuration: Bool,
    has_registration: Bool,
    steps: Array[_SettingsStep] val)
  =>
    test(
      WsTest(_SettingsTest(name, has_configuration, has_registration, steps)))

type _SettingsStep is ({(_SettingsClient ref)} val, Array[String] val)

class \nodoc\ iso _SettingsEqualTest is UnitTest
  fun name(): String => "settings/equal"

  fun apply(h: TestHelper) =>
    let make =
      {(defines: Array[String], ponypath: Array[String]): Settings =>
        var all_defines = JSONArray
        for item in defines.values() do all_defines = all_defines.push(item) end
        var all_paths = JSONArray
        for item in ponypath.values() do all_paths = all_paths.push(item) end
        Settings.from_json(
          JSONObject
            .update("defines", all_defines)
            .update("ponypath", all_paths))
      }
    h.assert_true(make(["a"; "b"], ["c"]) == make(["a"; "b"], ["c"]))
    h.assert_true(make([], []) == Settings.empty())
    h.assert_false(make(["a"], ["c"]) == make(["a"; "b"], ["c"]))
    h.assert_false(make(["a"; "b"], ["c"]) == make(["b"; "a"], ["c"]))
    h.assert_false(make(["a"], ["c"]) == make(["a"], ["d"]))

class \nodoc\ iso _SettingsTest is WsUnitTest
  """
  Does each step, and checks what the server does after it.
  """
  let _name: String
  let _has_configuration: Bool
  let _has_registration: Bool
  let _steps: Array[_SettingsStep] val

  new iso create(
    name': String,
    has_configuration: Bool,
    has_registration: Bool,
    steps: Array[_SettingsStep] val)
  =>
    _name = name'
    _has_configuration = has_configuration
    _has_registration = has_registration
    _steps = steps

  fun name(): String => "settings/" + _name

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.file("main.pony", PonyMainSrc())

  fun apply(dir: FilePath, h: TestHelper) ? =>
    h.long_test(20_000_000_000)
    _SettingsClient(
      h,
      dir.canonical()?.path,
      _has_configuration,
      _has_registration,
      _steps)

actor \nodoc\ _SettingsClient is (Channel & LspCompiler)
  """
  A client, and a compiler that fails each time.
  """
  let _h: TestHelper
  let _server: LanguageServer
  let _uri: String
  let _steps: Array[_SettingsStep] val
  let _seen: Array[String] = Array[String]
  let _requests: Array[RequestId] = Array[RequestId]
  var _step: USize = 0
  var _run: USize = 0

  new create(
    h: TestHelper,
    path: String,
    has_configuration: Bool,
    has_registration: Bool,
    steps: Array[_SettingsStep] val)
  =>
    _h = h
    _uri = _ClientSpelling.uri(path)
    _steps = steps
    _server = LanguageServer(this, h.env, this)
    let registration =
      JSONObject.update("dynamicRegistration", has_registration)
    let workspace =
      JSONObject
        .update("configuration", has_configuration)
        .update("didChangeConfiguration", registration)
    _server.handle_message(
      RequestMessage(
        "initialize",
        Methods.initialize(),
        JSONObject
          .update("capabilities", JSONObject.update("workspace", workspace))
          .update("rootUri", _uri)))

  fun ref initialized() =>
    _server.handle_message(Notification(Methods.initialized(), JSONObject))

  fun ref open() =>
    let document = JSONObject.update("uri", _uri + "/main.pony")
    _server.handle_message(
      Notification(
        Methods.text_document().did_open(),
        JSONObject.update("textDocument", document)))

  fun ref change(settings: JSONValue) =>
    _server.handle_message(
      Notification(
        Methods.workspace().did_change_configuration(),
        JSONObject.update("settings", settings)))

  fun ref answer(settings: JSONValue) =>
    """
    Answer the oldest request for the settings.
    """
    try
      _server.handle_message(
        ResponseMessage(_requests.shift()?, JSONArray.push(settings)))
    else
      _h.fail("no request to answer in step " + _step.string())
    end

  fun ref answer_error() =>
    try
      _server.handle_message(
        ResponseMessage(
          _requests.shift()?,
          None,
          ResponseError(ErrorCodes.internal_error(), "an error")))
    else
      _h.fail("no request to answer in step " + _step.string())
    end

  fun ref _start_step() =>
    try
      _steps(_step)?._1(this)
      _barrier(3)
    else
      _h.complete(true)
    end

  fun ref _barrier(round_trips: I64) =>
    """
    Wait until the server has handled what this actor sent to it, and the
    compilations that follow from that.
    """
    _server.handle_message(
      RequestMessage(
        round_trips,
        Methods.workspace().symbol(),
        JSONObject.update("query", "nothing")))

  be send(msg: Message val) =>
    match msg
    | let request: RequestMessage
      if request.method == Methods.workspace().configuration()
    =>
      _seen.push("request")
      _requests.push(request.id)
    | let response: ResponseMessage =>
      match response.id
      | "initialize" => _start_step()
      | let id: I64 if id > 1 => _barrier(id - 1)
      | 1 =>
        try
          _h.assert_array_eq[String](
            _steps(_step)?._2, _seen, "step " + _step.string())
        end
        _seen.clear()
        _step = _step + 1
        _start_step()
      end
    end

  be apply_settings(settings: Settings) =>
    let defines = settings.defines()
    _seen.push(
      "settings:" +
      if defines.size() > 0 then " " + ",".join(defines.values()) else "" end)

  be compile(
    package: FilePath,
    paths: Array[FilePath] val,
    notify: CompilerNotify tag)
  =>
    _seen.push("compile")
    _run = _run + 1
    notify.done_compiling(package, [Error.message("an error")], _run)

  be log(data: String, message_type: MessageType = Debug) => None
  be set_notifier(notifier: Notifier tag) => None
  be dispose() => None

class \nodoc\ iso _CompilerSettingsTest is WsUnitTest
  """
  The compiler uses the settings that it got last. The program uses a package
  that is only found with `ponypath`.
  """
  fun name(): String => "settings/compiler"

  fun setup_workspace(builder: WorkspaceBuilder) =>
    builder.file("main.pony", "use \"extra\"\n" + PonyMainSrc())
    builder.dir("path").dir("extra").file("extra.pony", "primitive Extra\n")

  fun apply(dir: FilePath, h: TestHelper) =>
    h.long_test(60_000_000_000)
    let paths = JSONArray.push(dir.path + "/path")
    let with_path = Settings.from_json(JSONObject.update("ponypath", paths))
    let notify = _CompilerSettingsNotify(h)
    // OpenBSD finds the standard library only with the path of the program.
    PonyCompiler("", try h.env.args(0)? else "" end)
      .> apply_settings(Settings.empty())
      .> compile(dir, [], notify)
      .> apply_settings(with_path)
      .> compile(dir, [], notify)
      .> apply_settings(Settings.empty())
      .> compile(dir, [], notify)

actor \nodoc\ _CompilerSettingsNotify is CompilerNotify
  let _h: TestHelper
  let _seen: Array[String] = Array[String]

  new create(h: TestHelper) =>
    _h = h

  be done_compiling(
    module: FilePath,
    result: (Program val | Array[Error val] val),
    run: USize)
  =>
    match \exhaustive\ result
    | let _: Program val => _seen.push("compiled")
    | let _: Array[Error val] val => _seen.push("failed")
    end
    if run == 3 then
      _h.assert_array_eq[String](["failed"; "compiled"; "failed"], _seen)
      _h.complete(true)
    end
