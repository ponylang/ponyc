use ".."
use "collections"
use "json"
use "pony_compiler"

primitive _SemanticTokens
  """
  Report only written capabilities, even when the compiler changes them.
  Classify each written name by its role in the program.
  """
  fun apply(file: SourceFile, legend: SemanticTokenLegend): JSONObject =>
    let names: _SemanticNames = _SemanticNames
    file.ast.visit(SkipUnwrittenTypes(names, Columns(file.ast)))
    let tokens = _TokenData(legend)
    try
      let src = file.ast.source_contents() as String box
      var i: USize = 0
      while i < src.size() do
        let start = i
        let c = src(i)?
        if (c == '/') and SourceScanner.is_comment(src, i) then
          i = SourceScanner.skip_comment(src, i)?
        elseif c == '"' then
          i = SourceScanner.skip_string(src, i)?
        elseif (c == '\'') or (c == '\\') then
          i = SourceScanner.skip_quoted(src, i, c)?
        elseif (c == '#') or SourceScanner.is_in_name(c) then
          if c == '#' then i = i + 1 end
          i = SourceScanner.skip_name(src, i)
          let word: String val = src.substring(start.isize(), i.isize())
          match word
          | "#send" | "#any" =>
            if SourceScanner.at(src, i, '*') then i = i + 1 end
            tokens.add(i - start, "modifier")
          | "iso" | "trn" | "ref" | "val" | "box" | "tag"
          | "#read" | "#share" | "#alias" =>
            tokens.add(i - start, "modifier")
          else
            match names.kind(tokens.position(), word)
            | let kind: String => tokens.add(i - start, kind)
            end
          end
        else
          i = i + 1
        end
        tokens.advance(src, start, i)
      end
    end
    JSONObject.update("data", tokens.data)

class ref _SemanticNames is ASTVisitor
  // Several names can share a position. In Foo(), the compiler puts
  // the name of the constructor at the position of Foo.
  embed _names: Map[Position, Array[(String, String)]] =
    Map[Position, Array[(String, String)]]

  fun kind(pos: Position, word: String): (String | None) =>
    try
      for (name, role) in _names(pos)?.values() do
        if name == word then return role end
      end
    end

  fun ref visit(ast: AST box): VisitResult =>
    if ast.id() == TokenIds.tk_call() then
      for arg in _NamedArguments(ast).values() do
        try _record(arg.first, arg.parameter(0)?.nice_name(), "parameter") end
      end
    end
    match _role(ast)
    | let role: String =>
      let node = ASTIdentifier.identifier_node(ast)
      if (node.id() == TokenIds.tk_id()) and
        _NameRange.can_be_written(ast, node)
      then
        _record(node.position(), node.nice_name(), role)
      end
    end
    Continue

  fun ref _record(pos: Position, name: String, role: String) =>
    _names.insert_if_absent(pos, []).push((name, role))

  fun _role(ast: AST box): (String | None) =>
    match ast.id()
    | TokenIds.tk_class() | TokenIds.tk_actor() | TokenIds.tk_struct()
    | TokenIds.tk_primitive() | TokenIds.tk_trait() | TokenIds.tk_interface()
    | TokenIds.tk_type() | TokenIds.tk_typealiasref()
    | TokenIds.tk_nominal() => "type"
    | TokenIds.tk_typeref() =>
      // In T.create(), T can name a type parameter.
      try
        if ast.definitions()(0)?.id() == TokenIds.tk_typeparam() then
          return "typeParameter"
        end
      end
      "type"
    | TokenIds.tk_typeparam() | TokenIds.tk_typeparamref() => "typeParameter"
    | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new()
    | TokenIds.tk_funref() | TokenIds.tk_beref() | TokenIds.tk_newref()
    | TokenIds.tk_newberef() | TokenIds.tk_funchain() | TokenIds.tk_bechain()
    | TokenIds.tk_funapp() | TokenIds.tk_beapp() | TokenIds.tk_newapp() =>
      "method"
    | TokenIds.tk_param() | TokenIds.tk_paramref() => "parameter"
    | TokenIds.tk_flet() | TokenIds.tk_fvar() | TokenIds.tk_embed()
    | TokenIds.tk_fletref() | TokenIds.tk_fvarref() | TokenIds.tk_embedref() =>
      "property"
    | TokenIds.tk_let() | TokenIds.tk_var() | TokenIds.tk_match_capture()
    | TokenIds.tk_letref() | TokenIds.tk_varref() => "variable"
    end

class ref _TokenData
  """
  Track the byte column for the compiler and the UTF-16 column for the client.
  The protocol counts from the previous token's start on the same line.
  """
  let _legend: SemanticTokenLegend
  var data: JSONArray = JSONArray
  var _line: USize = 0
  var _compiler_line: USize = 1
  var _bytes: USize = 0
  var _column: USize = 0
  var _last_line: USize = 0
  var _last_column: USize = 0

  new create(legend: SemanticTokenLegend) =>
    _legend = legend

  fun position(): Position => Position(_compiler_line, _bytes + 1)

  fun ref advance(src: String box, start: USize, next: USize) =>
    var i = start
    while i < next do
      try
        (let char, let size) = src.utf32(i.isize())?
        // The compiler starts a line on LF. The client also starts one
        // on a lone CR, but counts CRLF only once.
        if char == '\n' then
          _compiler_line = _compiler_line + 1
          _bytes = 0
        else
          _bytes = _bytes + size.usize()
        end
        if (char == '\n') or
          ((char == '\r') and not SourceScanner.at(src, i + 1, '\n'))
        then
          _line = _line + 1
          _column = 0
        else
          _column = _column + if char > 0xFFFF then 2 else 1 end
        end
        i = i + size.usize()
      else
        _bytes = _bytes + 1
        _column = _column + 1
        i = i + 1
      end
    end

  fun ref add(size: USize, kind: String) =>
    match _legend.index(kind)
    | let index: I64 =>
      let delta = _line - _last_line
      let start = if delta == 0 then _column - _last_column else _column end
      data = data
        .push(delta.i64())
        .push(start.i64())
        .push(size.i64())
        .push(index)
        .push(I64(0))
      _last_line = _line
      _last_column = _column
    end
