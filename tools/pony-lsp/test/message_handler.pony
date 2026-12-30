use ".."
use "pony_test"
use "files"

actor TestCompiler is LspCompiler
  """
  Test compiler that validates settings.
  """
  let _h: TestHelper
  let _expected: Array[Settings] val
  var _count: USize = 0

  new create(h: TestHelper, expected: Array[Settings] val = []) =>
    """
    `expected` has the settings that the compiler gets, in this order. The test
    is complete after the last ones.
    """
    _h = h
    _expected = expected

  be apply_settings(settings: Settings) =>
    try
      let expected = _expected(_count = _count + 1)?
      _h.assert_array_eq[String](expected.defines(), settings.defines())
      _h.assert_array_eq[String](expected.ponypath(), settings.ponypath())
      if _count == _expected.size() then _h.complete(true) end
    end

  be compile(
    module: FilePath,
    paths: Array[FilePath val] val,
    notify: CompilerNotify tag)
  =>
    """
    Most efficient compiler ever.
    """
    None

interface MessageHandler
  """
  Handler for messages received by the test harness.
  """

  fun ref handle_message(
    h: TestHelper,
    m: Message val,
    server: BaseProtocol)
  =>
    match m
    | let req: RequestMessage val =>
      this.handle_request(h, req, server)
    | let res: ResponseMessage val =>
      this.handle_response(h, res, server)
    | let n: Notification val =>
      this.handle_notification(h, n, server)
    else
      h.log(
        "Unexpected message kind: " + m.string())
    end

  fun ref handle_request(
    h: TestHelper,
    req: RequestMessage,
    server: BaseProtocol)
  =>
    None

  fun ref handle_response(
    h: TestHelper,
    req: ResponseMessage,
    server: BaseProtocol)
  =>
    None

  fun ref handle_notification(
    h: TestHelper,
    notification: Notification,
    server: BaseProtocol)
  =>
    None

actor TestHarness is Channel
  """
  Test harness that acts as a communication channel and intercepts messages.
  """
  let sent: Array[Message val] ref =
    sent.create(8)
  let logs: Array[(String, MessageType)] ref =
    logs.create(8)
  let h: TestHelper
  let _handler: MessageHandler ref
  let _server: BaseProtocol
  let _after_sends: USize
  let _after_logs: USize
  let _expect_fun:
    {(TestHelper, TestHarness ref): Bool} val

  new create(
    h': TestHelper,
    compiler: LspCompiler,
    message_handler: MessageHandler iso,
    expect_fun:
      {(TestHelper, TestHarness ref): Bool} val,
    after_sends: USize = 1,
    after_logs: USize = 1)
  =>
    this.h = h'
    this._handler =
      recover ref
        consume message_handler
      end
    this._server =
      BaseProtocol(
        LanguageServer(this, h.env, compiler)
      )
    this._expect_fun = expect_fun
    this._after_sends = after_sends
    this._after_logs = after_logs

  be send_to_server(msg: Array[U8] iso) =>
    this._server(consume msg)

  be send(msg: Message val) =>
    """
    Receive a message from the server.
    """
    sent.push(msg)
    // make it possible to directly respond to
    // messages from the server
    this._handler.handle_message(
      this.h, msg, this._server)
    do_expect()

  be log(
    data: String val,
    message_type: MessageType = Debug)
  =>
    h.log("LOG: " + data)
    logs.push((data, message_type))
    do_expect()

  fun ref do_expect(force: Bool = false) =>
    if force or
      (sent.size() >= this._after_sends) or
      (logs.size() >= this._after_logs)
    then
      if not this._expect_fun(h, this) then
        // print out some debug stuff
        h.log("SENT")
        for s in sent.values() do
          h.log(s.string())
        end

        h.log("LOGS")
        for (msg, level) in logs.values() do
          h.log(
            "[" + level.string() + "] " + msg)
        end
      end
    end

  be set_notifier(notifier: Notifier tag) =>
    None

  be dispose() =>
    h.log("CHANNEL dispose")
    do_expect(where force = true)

primitive LspMsg
  """
  Utility for constructing LSP messages in tests.
  """

  fun tag apply(msg: String val):
    Array[U8] iso^
  =>
    let len = msg.size()
    let s =
      recover iso
        String.create(len + 25)
          .> append("Content-Length: ")
          .> append(len.string())
          .> append("\r\n\r\n")
          .> append(msg)
      end
    (consume s).iso_array()

  fun tag initialized(): Array[U8] iso^ =>
    this.apply("""
    {
      "jsonrpc": "2.0",
      "method": "initialized",
      "params": {}
    }
    """)

  fun tag initialize(
    dir: String,
    did_change_configuration_dynamic_registration:
      Bool = true,
    supports_configuration: Bool = true,
    uri: (String | None) = None,
    send_workspace_folders: Bool = true,
    send_root_uri: Bool = true,
    publish_diagnostics: Bool = true,
    diagnostics_refresh_support: Bool = true
  ): Array[U8] iso^ =>
    """
    An LSP initialize request naming `dir` as the workspace.

    By default the params carry the workspace location under all three keys
    the spec allows — `rootPath`, `rootUri`, and a `workspaceFolders` array —
    which is the shape VS Code sends. `send_workspace_folders = false` drops
    the array and the matching client capability, for a client that does not
    support workspace folders. `send_root_uri = false` drops `rootUri`. `uri`
    replaces the spelling of the URI, for a test that needs the escaping a
    particular client applies.
    """
    let safe_dir = dir
    let dir_uri =
      match uri
      | let u: String => u
      else
        Uris.from_path(dir)
      end
    let root_uri_field =
      if send_root_uri then
        """
          "rootUri": """" + dir_uri + """
",
"""
      else
        ""
      end
    let workspace_folders_field =
      if send_workspace_folders then
        "," + """
          "workspaceFolders": [
              {
                  "uri": """" + dir_uri + """
          ",
                  "name": "workspace"
              }
          ]
"""
      else
        ""
      end
    let publish_diagnostics_field =
      if publish_diagnostics then
        """
        "publishDiagnostics": {
            "relatedInformation": true,
            "versionSupport": false,
            "tagSupport": {"valueSet": [1,2]},
            "codeDescriptionSupport": true,
            "dataSupport": true
        },
        """
      else
        ""
      end
    let diagnostics_refresh_support_field =
      if diagnostics_refresh_support then
        """
        "diagnostics": {"refreshSupport": true},
        """
      else
        ""
      end


    this.apply("""
    {
      "jsonrpc": "2.0",
      "id": 0,
      "method": "initialize",
      "params": {
          "processId": 29381,
          "clientInfo": {
              "name": "Visual Studio Code",
              "version": "1.88.0"
          },
          "locale": "en",
          "rootPath": """" + safe_dir + """
",
""" + root_uri_field + """
          "capabilities": {
              "workspace": {
                  "applyEdit": true,
                  "workspaceEdit": {
                      "documentChanges": true,
                      "resourceOperations": [
                          "create",
                          "rename",
                          "delete"
                      ],
                      "failureHandling": "textOnlyTransactional",
                      "normalizesLineEndings": true,
                      "changeAnnotationSupport": {
                          "groupsOnLabel": true
                      }
                  },
                  "configuration": """ + supports_configuration.string() + """
                  ,
                  "didChangeWatchedFiles": {
                      "dynamicRegistration": true,
                      "relativePatternSupport": true
                  },
                  "symbol": {
                      "dynamicRegistration": true,
                      "symbolKind": {
                          "valueSet": [
                              1,2,3,4,5,6,7,8,9,10,
                              11,12,13,14,15,16,17,18,19,20,
                              21,22,23,24,25,26
                          ]
                      },
                      "tagSupport": {
                          "valueSet": [1]
                      },
                      "resolveSupport": {
                          "properties": ["location.range"]
                      }
                  },
                  "codeLens": {"refreshSupport": true},
                  "executeCommand": {"dynamicRegistration": true},
                  "didChangeConfiguration": {
                      "dynamicRegistration": """ +
      did_change_configuration_dynamic_registration
        .string() + """
                  },
                  "workspaceFolders": """ +
      send_workspace_folders.string() + """
                  ,
                  "foldingRange": {"refreshSupport": true},
                  "semanticTokens": {"refreshSupport": true},
                  "fileOperations": {
                      "dynamicRegistration": true,
                      "didCreate": true,
                      "didRename": true,
                      "didDelete": true,
                      "willCreate": true,
                      "willRename": true,
                      "willDelete": true
                  },
                  "inlineValue": {"refreshSupport": true},
                  """ + diagnostics_refresh_support_field + """
                  "inlayHint": {"refreshSupport": true}
              },
              "textDocument": {
                  """ + publish_diagnostics_field + """
                  "synchronization": {
                      "dynamicRegistration": true,
                      "willSave": true,
                      "willSaveWaitUntil": true,
                      "didSave": true
                  },
                  "completion": {
                      "dynamicRegistration": true,
                      "contextSupport": true,
                      "completionItem": {
                          "snippetSupport": true,
                          "commitCharactersSupport": true,
                          "documentationFormat": ["markdown","plaintext"],
                          "deprecatedSupport": true,
                          "preselectSupport": true,
                          "tagSupport": {"valueSet": [1]},
                          "insertReplaceSupport": true,
                          "resolveSupport": {
                              "properties": [
                                  "documentation",
                                  "detail",
                                  "additionalTextEdits"
                              ]
                          },
                          "insertTextModeSupport": {"valueSet": [1,2]},
                          "labelDetailsSupport": true
                      },
                      "insertTextMode": 2,
                      "completionItemKind": {
                          "valueSet": [
                              1,2,3,4,5,6,7,8,9,
                              10,11,12,13,14,15,
                              16,17,18,19,20,21,
                              22,23,24,25
                          ]
                      },
                      "completionList": {
                          "itemDefaults": [
                              "commitCharacters",
                              "editRange",
                              "insertTextFormat",
                              "insertTextMode",
                              "data"
                          ]
                      }
                  },
                  "hover": {
                      "dynamicRegistration": true,
                      "contentFormat": [
                          "markdown",
                          "plaintext"
                      ]
                  },
                  "signatureHelp": {
                      "dynamicRegistration": true,
                      "signatureInformation": {
                          "documentationFormat": ["markdown","plaintext"],
                          "parameterInformation": {"labelOffsetSupport": true},
                          "activeParameterSupport": true
                      },
                      "contextSupport": true
                  },
                  "definition": {
                      "dynamicRegistration": true,
                      "linkSupport": true
                  },
                  "references": {"dynamicRegistration": true},
                  "documentHighlight": {"dynamicRegistration": true},
                  "documentSymbol": {
                      "dynamicRegistration": true,
                      "symbolKind": {
                          "valueSet": [
                              1,2,3,4,5,6,7,8,9,
                              10,11,12,13,14,15,
                              16,17,18,19,20,21,
                              22,23,24,25,26
                          ]
                      },
                      "hierarchicalDocumentSymbolSupport": true,
                      "tagSupport": {"valueSet": [1]},
                      "labelSupport": true
                  },
                  "codeAction": {
                      "dynamicRegistration": true,
                      "isPreferredSupport": true,
                      "disabledSupport": true,
                      "dataSupport": true,
                      "resolveSupport": {"properties": ["edit"]},
                      "codeActionLiteralSupport": {
                          "codeActionKind": {
                              "valueSet": [
                                  "",
                                  "quickfix",
                                  "refactor",
                                  "refactor.extract",
                                  "refactor.inline",
                                  "refactor.rewrite",
                                  "source",
                                  "source.organizeImports"
                              ]
                          }
                      },
                      "honorsChangeAnnotations": true
                  },
                  "codeLens": {"dynamicRegistration": true},
                  "formatting": {"dynamicRegistration": true},
                  "rangeFormatting": {
                      "dynamicRegistration": true,
                      "rangesSupport": true
                  },
                  "onTypeFormatting": {"dynamicRegistration": true},
                  "rename": {
                      "dynamicRegistration": true,
                      "prepareSupport": true,
                      "prepareSupportDefaultBehavior": 1,
                      "honorsChangeAnnotations": true
                  },
                  "documentLink": {
                      "dynamicRegistration": true,
                      "tooltipSupport": true
                  },
                  "typeDefinition": {
                      "dynamicRegistration": true,
                      "linkSupport": true
                  },
                  "implementation": {
                      "dynamicRegistration": true,
                      "linkSupport": true
                  },
                  "colorProvider": {"dynamicRegistration": true},
                  "foldingRange": {
                      "dynamicRegistration": true,
                      "rangeLimit": 5000,
                      "lineFoldingOnly": true,
                      "foldingRangeKind": {
                          "valueSet": [
                              "comment",
                              "imports",
                              "region"
                          ]
                      },
                      "foldingRange": {
                          "collapsedText": false
                      }
                  },
                  "declaration": {
                      "dynamicRegistration": true,
                      "linkSupport": true
                  },
                  "selectionRange": {"dynamicRegistration": true},
                  "callHierarchy": {"dynamicRegistration": true},
                  "semanticTokens": {
                      "dynamicRegistration": true,
                      "tokenTypes": [
                          "namespace","type",
                          "class","enum",
                          "interface","struct",
                          "typeParameter",
                          "parameter",
                          "variable","property",
                          "enumMember","event",
                          "function","method",
                          "macro","keyword",
                          "modifier","comment",
                          "string","number",
                          "regexp","operator",
                          "decorator"
                      ],
                      "tokenModifiers": [
                          "declaration",
                          "definition",
                          "readonly","static",
                          "deprecated",
                          "abstract","async",
                          "modification",
                          "documentation",
                          "defaultLibrary"
                      ],
                      "formats": ["relative"],
                      "requests": {
                          "range": true,
                          "full": {"delta": true}
                      },
                      "multilineTokenSupport": false,
                      "overlappingTokenSupport": false,
                      "serverCancelSupport": true,
                      "augmentsSyntaxTokens": true
                  },
                  "linkedEditingRange": {"dynamicRegistration": true},
                  "typeHierarchy": {"dynamicRegistration": true},
                  "inlineValue": {"dynamicRegistration": true},
                  "inlayHint": {
                      "dynamicRegistration": true,
                      "resolveSupport": {
                          "properties": [
                              "tooltip",
                              "textEdits",
                              "label.tooltip",
                              "label.location",
                              "label.command"
                          ]
                      }
                  },
                  "diagnostic": {
                      "dynamicRegistration": true,
                      "relatedDocumentSupport": false
                  }
              },
              "window": {
                  "showMessage": {
                      "messageActionItem": {
                          "additionalPropertiesSupport": true
                      }
                  },
                  "showDocument": {"support": true},
                  "workDoneProgress": true
              },
              "general": {
                  "staleRequestSupport": {
                      "cancel": true,
                      "retryOnContentModified": [
                          "textDocument/semanticTokens/full",
                          "textDocument/semanticTokens/range",
                          "textDocument/semanticTokens/full/delta"
                      ]
                  },
                  "regularExpressions": {
                      "engine": "ECMAScript",
                      "version": "ES2020"
                  },
                  "markdown": {
                      "parser": "marked",
                      "version": "1.1.0"
                  },
                  "positionEncodings": ["utf-16"]
              },
              "notebookDocument": {
                  "synchronization": {
                      "dynamicRegistration": true,
                      "executionSummarySupport": true
                  }
              }
          },
          "trace": "verbose"
""" + workspace_folders_field + """
      }
    }
    """)
