use "pony_test"
use "buffered"
use "files"
use "json"
use ast = "pony_compiler"
use ".."

actor \nodoc\ Main is TestList
  new create(env: Env) =>
    PonyTest(env, this)

  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    """
    Run all pony-lsp test suites.
    """
    test(_InitializeTest)
    test(_ImplementationTest)
    test(_WorkspaceConfigurationTest)
    test(_DidChangeConfigurationTest)
    test(_DidChangeConfigurationNullTest)
    test(_PrepareMissingURITest)
    _WorkspaceTests.make().tests(test)
    _WorkspaceScannerTests.make().tests(test)
    _InlayHintSourceTests.make().tests(test)
    _DefaultValueSourceTests.make().tests(test)
    _MethodInfoTests.make().tests(test)
    _URITests.make().tests(test)
    _PercentEncodingTests.make().tests(test)
    _EncodedURIIntegrationTests.make().tests(test)
    _RootURIIntegrationTests.make().tests(test)
    _ClientPathsTests.make().tests(test)
    _WorkspaceFoldersTests.make().tests(test)
    _PublishedDiagnosticsTests.make().tests(test)
    _SymlinkIntegrationTests.make().tests(test)
    _IgnoredDocumentsTests.make().tests(test)
    _AwaitingCompilationTests.make().tests(test)
    _SettingsTests.make().tests(test)
    _ColumnsTests.make().tests(test)
    _SourceScannerTests.make().tests(test)
    _SymbolKindsTests.make().tests(test)
    _HoverFormatterTests.make().tests(test)
    _DiagnosticTests.make().tests(test)
    _HoverIntegrationTests.make().tests(test)
    _DefinitionIntegrationTests.make().tests(test)
    _TypeDefinitionIntegrationTests.make().tests(test)
    _DocumentHighlightIntegrationTests.make().tests(test)
    _DocumentSymbolIntegrationTests.make().tests(test)
    test(_SemanticTokensTest)
    test(_SemanticLegendTest)
    test(_EmptyTokensTest)
    _InlayHintIntegrationTests.make().tests(test)
    _ReferencesIntegrationTests.make().tests(test)
    _RenameIntegrationTests.make().tests(test)
    _FoldingRangeIntegrationTests.make().tests(test)
    _SelectionRangeIntegrationTests.make().tests(test)
    _FieldInitializerIntegrationTests.make().tests(test)
    _LambdaCapabilityIntegrationTests.make().tests(test)
    _WorkspaceSymbolIntegrationTests.make().tests(test)
    _SignatureHelpIntegrationTests.make().tests(test)
    _TypeHierarchyIntegrationTests.make().tests(test)
    _CallHierarchyIntegrationTests.make().tests(test)
    _NonAsciiIntegrationTests.make().tests(test)

class \nodoc\ iso _InitializeTest is UnitTest
  fun name(): String => "initialize"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)

    let harness =
      TestHarness.create(
        h,
        TestCompiler(h),
        object iso is MessageHandler
          fun handle_request(
            h: TestHelper,
            req: RequestMessage val,
            server: BaseProtocol)
          =>
            h.assert_eq[String](Methods.initialize(), req.method)
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool =>
          let res = h.assert_eq[USize](1, harness.sent.size())
          try
            let response = harness.sent(0)? as ResponseMessage
            let caps = JSONNav(response.result)("capabilities")
            h.assert_true(caps("implementationProvider").as_bool()?)
            let tokens = caps("semanticTokensProvider")
            h.assert_true(tokens("full").as_bool()?)
            let types = tokens("legend")("tokenTypes").as_array()?
            let expected =
              [ "modifier"; "type"; "typeParameter"; "method"; "property"
                "parameter"; "variable" ]
            h.assert_eq[USize](expected.size(), types.size())
            for (i, kind) in expected.pairs() do
              h.assert_eq[String](kind, types(i)? as String)
            end
            h.assert_eq[USize](
              0, tokens("legend")("tokenModifiers").as_array()?.size())
          else
            h.fail("Missing implementation or semantic token capability")
          end
          h.complete(true)
          res}
        where
          after_sends = 1,
          after_logs = USize.max_value()
      )
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    harness.send_to_server(LspMsg.initialize(workspace_dir)
    )

primitive \nodoc\ _FooBarSettings
  """
  The settings that the compiler must get in the configuration tests. They must
  match the JSON that those tests send.
  """
  fun apply(): Settings =>
    let defines = JSONArray.push("FOO").push("BAR")
    let ponypath = JSONArray.push("/pony/path").push("/foo/bar")
    Settings.from_json(
      JSONObject.update("defines", defines).update("ponypath", ponypath))

class \nodoc\ iso _WorkspaceConfigurationTest is UnitTest
  fun name(): String =>
    Methods.workspace().configuration()

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)

    // ensure compiler got settings applied
    let compiler =
      TestCompiler(h, [_FooBarSettings()])
    let harness =
      TestHarness.create(
        h,
        compiler,
        object iso is MessageHandler
          fun handle_response(
            h: TestHelper,
            res: ResponseMessage val,
            server: BaseProtocol)
          =>
            try
              h.assert_true(RequestIds.eq(res.id as RequestId, 0))
            end
            // send initialized notification
            server(LspMsg.initialized())

          fun handle_request(
            h: TestHelper,
            req: RequestMessage val,
            server: BaseProtocol)
          =>
            // we expect a configuration request
            h.assert_eq[String](Methods.workspace().configuration(), req.method)
            // send response
            server(
              ResponseMessage(
                req.id,
                JSONArray.push(
                  JSONObject
                    .update(
                      "defines",
                      JSONArray
                        .push("FOO")
                        .push("BAR"))
                    .update(
                      "ponypath",
                      JSONArray
                        .push("/pony/path")
                        .push("/foo/bar")))
              ).string().clone().iso_array())
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true })
    let workspace_dir =
      Path.join(Path.dir(__loc.file()), "workspace")
    let init_msg =
      LspMsg.initialize(
        workspace_dir
        where
          did_change_configuration_dynamic_registration = false,
          supports_configuration = true)
    harness.send_to_server(consume init_msg)

class \nodoc\ iso _DidChangeConfigurationTest is UnitTest
  fun name(): String =>
    Methods.workspace().did_change_configuration()

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)

    // ensure compiler got settings applied
    let compiler =
      TestCompiler(h, [Settings.empty(); _FooBarSettings()])
    let harness =
      TestHarness.create(
        h,
        compiler,
        object iso is MessageHandler
          fun handle_response(
            h: TestHelper,
            res: ResponseMessage val,
            server: BaseProtocol)
          =>
            // this should be the initialize response with server capabilities
            try
              h.assert_true(RequestIds.eq(res.id as RequestId, 0))
            end
            // send initialized notification
            server(LspMsg.initialized())

          fun handle_request(
            h: TestHelper,
            req: RequestMessage val,
            server: BaseProtocol)
          =>
            // 1.) expect register capability
            h.assert_eq[String](
              Methods.client().register_capability(),
              req.method)
            // 2.) send response with null result
            server(
              ResponseMessage(req.id, None).into_bytes())
            // 3.) send didChangeConfiguration
            server(
              Notification(
                Methods.workspace().did_change_configuration(),
                JSONObject.update(
                  "settings",
                  JSONObject.update(
                    "pony-lsp",
                    JSONObject
                      .update(
                        "defines",
                        JSONArray
                          .push("FOO")
                          .push("BAR"))
                      .update(
                        "ponypath",
                        JSONArray
                          .push("/pony/path")
                          .push("/foo/bar"))))
              ).into_bytes())
            None
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true })

    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    harness.send_to_server(
      LspMsg.initialize(
        workspace_dir
        where
          did_change_configuration_dynamic_registration = true,
          supports_configuration = false
      )
    )

class \nodoc\ iso _DidChangeConfigurationNullTest is UnitTest
  fun name(): String =>
    Methods.workspace().did_change_configuration() + "/null"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)

    // ensure compiler got settings applied
    let compiler =
      TestCompiler(h, [Settings.empty(); _FooBarSettings()])
    let harness =
      TestHarness.create(
        h,
        compiler,
        object iso is MessageHandler
          var num_conf_requests: USize = 0

          fun handle_response(
            h: TestHelper,
            res: ResponseMessage val,
            server: BaseProtocol)
          =>
            // this should be the initialize response with server capabilities
            try
              h.assert_true(RequestIds.eq(res.id as RequestId, 0))
            end
            // send initialized notification
            server(LspMsg.initialized())

          fun ref handle_request(
            h: TestHelper,
            req: RequestMessage val,
            server: BaseProtocol)
          =>
            match req.method
            | Methods.client().register_capability() =>
              // 1.) expect register capability
              h.assert_eq[String](
                Methods.client().register_capability(),
                req.method)
              // 2.) send response with null result
              server(ResponseMessage(req.id, None).into_bytes())
              // 3.) send empty didChangeConfiguration with null
              server(
                Notification(
                  Methods.workspace().did_change_configuration(),
                  JSONObject.update("settings", None)
                ).into_bytes()
              )
            | Methods.workspace().configuration() =>
              if num_conf_requests == 0 then
                // send empty settings at first
                server(ResponseMessage(req.id, JSONArray).into_bytes())
              else
                // this request should be triggered by the null
                // didChangeConfiguration above
                server(
                  ResponseMessage(
                    req.id,
                    JSONArray.push(
                      JSONObject
                        .update(
                          "defines",
                          JSONArray
                            .push("FOO")
                            .push("BAR"))
                        .update(
                          "ponypath",
                          JSONArray
                            .push("/pony/path")
                            .push("/foo/bar")))
                  ).into_bytes())
              end
              num_conf_requests = num_conf_requests + 1
            end
            None
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true })

    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    harness.send_to_server(
      LspMsg.initialize(
        workspace_dir
        where
          did_change_configuration_dynamic_registration = true,
          supports_configuration = true
      )
    )

class \nodoc\ iso _PrepareMissingURITest is UnitTest
  """
  _route_prepare must send invalid_params (not internal_error) when
  textDocument.uri is absent from the request params. This is the
  documented contract that distinguishes _route_prepare from _route_doc.
  """
  fun name(): String =>
    "routing/prepare_missing_uri"

  fun apply(h: TestHelper) =>
    h.long_test(10_000_000_000)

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
              // Initialize response received — put the server into
              // the Initialized state, then send prepareCallHierarchy
              // with no textDocument key to exercise the missing-URI
              // branch of _route_prepare.
              server(LspMsg.initialized())
              server(
                RequestMessage(
                  I64(200),
                  Methods.text_document().prepare_call_hierarchy(),
                  JSONObject.update(
                    "position",
                    JSONObject
                      .update("line", I64(0))
                      .update("character", I64(0))))
                .into_bytes())
            elseif _seen == 2 then
              match \exhaustive\ res.err
              | let e: ResponseError val =>
                h.assert_eq[I64](
                  ErrorCodes.invalid_params(),
                  e.code,
                  "expected invalid_params, got " + e.code.string())
              | None =>
                h.fail(
                  "expected invalid_params error, got success response")
              end
              h.complete(true)
            end
        end,
        {(h: TestHelper, harness: TestHarness ref): Bool => true }
        where
          after_sends = USize.max_value(),
          after_logs = USize.max_value()
      )
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    harness.send_to_server(LspMsg.initialize(workspace_dir))
