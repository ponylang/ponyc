use ".."
use "pony_test"
use "files"
use "json"
use "collections"

primitive \nodoc\ _DiagnosticTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(WsTest(_DiagnosticTest))
    test(WsTest(_CompilerDiagnosticTest))
    test(recover iso WsTest(_FilelessDiagnosticTest(true, false)) end)
    test(recover iso WsTest(_FilelessDiagnosticTest(false, true)) end)
    test(recover iso WsTest(_FilelessDiagnosticTest(false, false)) end)
    test(WsTest(_PullDiagnosticsTest))
    test(WsTest(_RefreshDiagnosticsTest))

primitive \nodoc\ _DiagnosticsWorkspaces
  fun error_workspace(ws: WorkspaceBuilder ref) =>
    ws.file("corral.json", """
    {
      "packages": [],
      "deps": [],
      "info": {
        "description": "The Pony Language Server Test Workspace for Error diagnostics",
        "homepage": "",
        "license": "",
        "documentation_url": "",
        "version": "0.2.0",
        "name": "lsp-test-error"
      }
    }
    """).file("main.pony", """
actor Main
  new create(env: Env) =>
    /* é☺😀 */ let fromb = Frombnicator.create("string")
    env.out.print(
      fromb.nicate().string()
    )
""").file("frombnicator.pony", "class Frombnicator
  \"\"\"
  Test fixture for error diagnostics.
  \"\"\"
  let _number: U8

  /* é☺😀 */ new create(number: U8) =>
    None

  fun nicatte() => None")

class \nodoc\ iso _DiagnosticTest is WsUnitTest
  fun name(): String =>
    "diagnostics/compiler_error_to_diagnostics"

  fun setup_workspace(ws: WorkspaceBuilder ref) =>
    _DiagnosticsWorkspaces.error_workspace(ws)

  fun apply(workspace: FilePath, h: TestHelper) =>
    h.long_test(10_000_000_000)

    let harness =
      TestHarness.create(
        h,
        PonyCompiler("", try h.env.args(0)? else "" end),
        object iso is MessageHandler
          var received_diagnostics: USize = 0
          let seen: Set[String] iso = recover iso Set[String] end
          let expected_messages:
            Array[String] val =
            [
              "argument not assignable to parameter"
              "argument type is String val"
              "parameter type requires U8 val^"
              "String val is not a subtype of U8 val^"
            ]

          fun handle_request(
            h: TestHelper,
            req: RequestMessage val,
            server: BaseProtocol)
          =>
            h.log("Received request: " + req.json().print())
            match req.method
            | Methods.workspace().configuration() =>
              // this will initialize the compiler
              server(
                ResponseMessage.create(req.id, JSONArray).string().clone().iso_array())
              // send did_open notification to trigger compilation
              server(
                Notification(
                  Methods.text_document().did_open(),
                  JSONObject
                    .update(
                      "textDocument",
                      JSONObject
                        .update(
                          "uri",
                          Uris.from_path(Path.join(workspace.path, "main.pony")))
                        .update("languageId", "pony")
                        .update("version", I64(1))
                        .update("text", "don't care"))
                ).string().clone().iso_array()
              )
            end

          fun ref handle_notification(
            h: TestHelper,
            notification: Notification,
            server: BaseProtocol)
          =>
            h.log("received notification: " + notification.json().print())
            match notification.method
            | Methods.text_document().publish_diagnostics() =>
              try
                for diagnostic in
                  JSONNav(notification.params)("diagnostics")
                    .as_array()?.values()
                do
                  received_diagnostics = received_diagnostics + 1
                  h.log(
                    "received diagnostic " + received_diagnostics.string() +
                    ": " + notification.json().print())
                  // strip off linebreak from error message
                  let message: String val =
                    recover val
                      JSONNav(diagnostic)("message").as_string()?.clone()
                        .> strip()
                    end
                  h.assert_true(
                    expected_messages.contains(
                      message,
                      {(l, r) => l == r }),
                    "Unexpected diagnostic message: '" + message + "'")
                  h.assert_false(seen.contains(message), message)
                  seen.set(message)
                  let is_parameter =
                    message == "parameter type requires U8 val^"
                  let file =
                    if is_parameter then
                      "frombnicator.pony"
                    else
                      "main.pony"
                    end
                  h.assert_eq[String](
                    Uris.from_path(Path.join(workspace.path, file)),
                    JSONNav(notification.params)("uri").as_string()?)
                  let range = JSONNav(diagnostic)("range")
                  let line: I64 =
                    if is_parameter then
                      6
                    else
                      2
                    end
                  // On these lines, there is a comment that has more bytes than
                  // UTF-16 code units.
                  let column: I64 =
                    if is_parameter then
                      24
                    else
                      47
                    end
                  h.assert_eq[I64](line, range("start")("line").as_i64()?)
                  h.assert_eq[I64](
                    column, range("start")("character").as_i64()?)
                  if
                    received_diagnostics == 4
                  then
                    server(
                      RequestMessage(
                        I64(999),
                        Methods.text_document().diagnostic(),
                        JSONObject.update(
                          "textDocument",
                          JSONObject.update(
                            "uri",
                            Uris.from_path(
                              Path.join(workspace.path, "main.pony")))))
                      .into_bytes())
                  end
                end
              else
                h.fail(
                  "Weird diagnostics notification: " + notification.string())
              end
            | Methods.window().show_message() =>
              h.fail("A file-backed error became a window message")
            end

          fun ref handle_response(
            h: TestHelper,
            res: ResponseMessage,
            server: BaseProtocol)
          =>
            h.log("received response: " + res.json().print())
            try
              let id = res.id as RequestId
              if RequestIds.eq(I64(999), id) then
                // check that all diagnostics were published
                h.assert_eq[USize](4, received_diagnostics)
                h.assert_eq[USize](4, seen.size())
                // check that pull diagnostics response contains all diagnostics
                // for main.pony
                try
                  let items = JSONNav(res.result)("items").as_array()?
                  h.assert_eq[USize](3, items.size())
                  for item in items.values() do
                    let message: String val =
                    recover val
                      JSONNav(item)("message").as_string()?.clone()
                        .> strip()
                    end
                    h.assert_true(
                      expected_messages.contains(
                        message,
                        {(l, r) => l == r }),
                      "Unexpected diagnostic message: '" + message + "'")
                  end
                  h.complete(true)
                else
                  h.log("Invalid pull diagnostics response")
                  h.complete(false)
                end
              else
                h.assert_true(RequestIds.eq(I64(0), id))
                server(LspMsg.initialized())
              end
            else
              h.fail("No RequestId")
            end
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true }
        where
          after_sends = 3,
          after_logs = USize.max_value()
      )
    harness.send_to_server(LspMsg.initialize(workspace.path))

class \nodoc\ iso _PullDiagnosticsTest is WsUnitTest
  """
  Verifies that:

  - lsp does not send publish_diagnostics notifications when client doesn't
    support them
  - lsp does not send refresh diagnostics notifications when client doesn't
    support them
  - lsp responds with set of diagnostics for the requested file to pull
    diagnostics request
  """
  fun name(): String =>
    "diagnostics/pull"

  fun setup_workspace(ws: WorkspaceBuilder ref) =>
    _DiagnosticsWorkspaces.error_workspace(ws)

  fun apply(workspace: FilePath, h: TestHelper) =>
    h.long_test(10_000_000_000)

    let harness =
      TestHarness.create(
        h,
        PonyCompiler("", try h.env.args(0)? else "" end),
        object iso is MessageHandler
          let expected_messages:
            Array[String] val =
            [
              "argument not assignable to parameter"
              "argument type is String val"
              "String val is not a subtype of U8 val^"
            ]
          fun handle_request(
            h: TestHelper,
            req: RequestMessage val,
            server: BaseProtocol)
          =>
            h.log("Received request: " + req.json().print())
            match req.method
            | Methods.workspace().configuration() =>
              // this will initialize the compiler
              server(
                ResponseMessage.create(req.id, JSONArray).string().clone().iso_array())
              // send did_open notification to trigger compilation
              server(
                Notification(
                  Methods.text_document().did_open(),
                  JSONObject
                    .update(
                      "textDocument",
                      JSONObject
                        .update(
                          "uri",
                          Uris.from_path(Path.join(workspace.path, "main.pony")))
                        .update("languageId", "pony")
                        .update("version", I64(1))
                        .update("text", "don't care"))
                ).string().clone().iso_array()
              )
            end

          fun ref handle_notification(
            h: TestHelper,
            notification: Notification,
            server: BaseProtocol)
          =>
            h.log("received notification: " + notification.json().print())
            match notification.method
            | Methods.progress() =>
              try
                let kind = JSONNav(notification.params)("value")("kind").as_string()?
                if kind == "end" then
                  // compilation is done
                  // we can ask for diagnostics
                  server(
                    RequestMessage(
                      I64(999), Methods.text_document().diagnostic(),
                      JSONObject.update("textDocument",
                        JSONObject.update("uri", Uris.from_path(
                          Path.join(workspace.path, "main.pony")))))
                    .into_bytes())
                end
              end
            end

          fun ref handle_response(
            h: TestHelper,
            res: ResponseMessage,
            server: BaseProtocol)
          =>
            h.log("received response: " + res.json().print())
            try
              let id = res.id as RequestId
              if RequestIds.eq(I64(999), id) then
                try
                  let items = JSONNav(res.result)("items").as_array()?
                  h.assert_eq[USize](3, items.size())
                  for item in items.values() do
                    let message: String val =
                    recover val
                      JSONNav(item)("message").as_string()?.clone()
                        .> strip()
                    end
                    h.assert_true(
                      expected_messages.contains(
                        message,
                        {(l, r) => l == r }),
                      "Unexpected diagnostic message: '" + message + "'")
                  end
                  h.complete(true)
                else
                  h.log("Invalid pull diagnostics response")
                  h.complete(false)
                end
              else
                // send initialized response
                h.assert_true(RequestIds.eq(I64(0), id))
                server(LspMsg.initialized())
              end
            else
              h.fail("No RequestId")
            end
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true }
        where
          after_sends = 5,
          after_logs = USize.max_value()
      )

    let init_msg = LspMsg.initialize(
        workspace.path
        where
        publish_diagnostics = false,
        diagnostics_refresh_support = false
    )
    harness.send_to_server(consume init_msg)


class \nodoc\ iso _RefreshDiagnosticsTest is WsUnitTest
  fun name(): String =>
    "diagnostics/refresh"

  fun setup_workspace(ws: WorkspaceBuilder ref) =>
    _DiagnosticsWorkspaces.error_workspace(ws)

  fun apply(workspace: FilePath, h: TestHelper) =>
    h.long_test(10_000_000_000)

    let harness =
      TestHarness.create(
        h,
        PonyCompiler("", try h.env.args(0)? else "" end),
        object iso is MessageHandler
          let expected_messages: Array[String] val =
            [
              "argument not assignable to parameter"
              "argument type is String val"
              "String val is not a subtype of U8 val^"
            ]
          fun handle_request(
            h: TestHelper,
            req: RequestMessage val,
            server: BaseProtocol)
          =>
            h.log("Received request: " + req.json().print())
            match req.method
            | Methods.workspace().configuration() =>
              // this will initialize the compiler
              server(
                ResponseMessage.create(req.id, JSONArray).string().clone().iso_array())
              // send did_open notification to trigger compilation
              server(
                Notification(
                  Methods.text_document().did_open(),
                  JSONObject
                    .update(
                      "textDocument",
                      JSONObject
                        .update(
                          "uri",
                          Uris.from_path(Path.join(workspace.path, "main.pony")))
                        .update("languageId", "pony")
                        .update("version", I64(1))
                        .update("text", "don't care"))
                ).string().clone().iso_array()
              )
            | Methods.workspace().diagnostic().refresh() =>
              // send response
              server(
                ResponseMessage.create(req.id, None).string().clone().iso_array())
              // ask for diagnostics
              server(
                RequestMessage(
                  I64(999), Methods.text_document().diagnostic(),
                  JSONObject.update("textDocument",
                    JSONObject.update("uri", Uris.from_path(
                      Path.join(workspace.path, "main.pony")))))
                .into_bytes())
            end

          fun ref handle_notification(
            h: TestHelper,
            notification: Notification,
            server: BaseProtocol)
          =>
            h.log("received notification: " + notification.json().print())
            match notification.method
            | Methods.text_document().publish_diagnostics() =>
              h.fail("Server sent publish diagnostics")
            end

          fun ref handle_response(
            h: TestHelper,
            res: ResponseMessage,
            server: BaseProtocol)
          =>
            h.log("received response: " + res.json().print())
            try
              let id = res.id as RequestId
              if RequestIds.eq(I64(999), id) then
                try
                  let items = JSONNav(res.result)("items").as_array()?
                  h.assert_eq[USize](3, items.size())
                  for item in items.values() do
                    let message: String val =
                    recover val
                      JSONNav(item)("message").as_string()?.clone()
                        .> strip()
                    end
                    h.assert_true(
                      expected_messages.contains(
                        message,
                        {(l, r) => l == r }),
                      "Unexpected diagnostic message: '" + message + "'")
                  end
                  h.complete(true)
                else
                  h.log("Invalid pull diagnostics response")
                  h.complete(false)
                end
              else
                // send initialized response
                h.assert_true(RequestIds.eq(I64(0), id))
                server(LspMsg.initialized())
              end
            else
              h.fail("No RequestId")
            end

        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true }
        where
          after_sends = 3,
          after_logs = USize.max_value()
      )

    harness.send_to_server(
      LspMsg.initialize(
        workspace.path
        where
        publish_diagnostics = false,
        diagnostics_refresh_support = true
    ))
