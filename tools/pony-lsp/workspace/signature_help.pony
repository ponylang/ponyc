use ".."
use "pony_compiler"
use "json"

primitive SignatureHelp
  """
  Resolves signature help (parameter hints) for a call expression under
  the cursor.  Walks up from the cursor node to find the enclosing
  tk_call, resolves the callee to its definition, extracts per-parameter
  information, and returns the LSP SignatureHelp JSON object.
  """

  fun collect(
    node: AST box,
    cursor_line: USize,
    cursor_col: USize): (JSONObject | None)
  =>
    match \exhaustive\ _find_called_method(node, cursor_line, cursor_col)
    | (let def: AST box, let active_param: USize) =>
      let keyword: String val =
        match def.id()
        | TokenIds.tk_fun() => "fun"
        | TokenIds.tk_be() => "be"
        | TokenIds.tk_new() => "new"
        else
          return None
        end

      let param_strs: Array[String] =
        try
          _extract_param_list(def(3)?)
        else
          Array[String]
        end

      (let label, let offsets) =
        _build_label(def, keyword, param_strs)

      var params_json = JSONArray
      for (p_start, p_end) in offsets.values() do
        params_json =
          params_json.push(
            JSONObject.update(
              "label",
              JSONArray
                .push(I64.from[USize](p_start))
                .push(I64.from[USize](p_end))))
      end

      let base_sig = JSONObject
        .update("label", label)
        .update("parameters", params_json)

      let sig =
        try
          let doc_node = def(8)?
          if doc_node.id() == TokenIds.tk_string() then
            let docstring = doc_node.token_value() as String
            if docstring.size() > 0 then
              base_sig.update(
                "documentation",
                JSONObject
                  .update("kind", "markdown")
                  .update("value", docstring))
            else
              base_sig
            end
          else
            base_sig
          end
        else
          base_sig
        end

      // Omit activeParameter for zero-param signatures: index 0 into an
      // empty parameters array is out of range per LSP 3.17 spec.
      let base_result = JSONObject
        .update("signatures", JSONArray.push(sig))
        .update("activeSignature", I64(0))
      if param_strs.size() > 0 then
        base_result.update("activeParameter", I64.from[USize](active_param))
      else
        base_result
      end
    | None =>
      None
    end

  fun _find_called_method(
    node: AST box,
    cursor_line: USize,
    cursor_col: USize): ((AST box, USize) | None)
  =>
    """
    Walks up the AST from `node` looking for the innermost tk_call whose
    argument list contains the cursor.  Returns the definition of the called
    method and the active parameter index on success.

    When a tk_call is encountered that does not contain the cursor in its
    argument list, it is skipped and the walk continues upward — this lets
    a position on the callee of an inner call still resolve to the
    surrounding outer call's signature.

    Skip conditions:
    - Callee check: arrived via child(0) of tk_call and the call has written
      args — cursor is on the callee expression, not inside the arg list.  For
      a call that is written without args the cursor is on the callee by
      definition, so the signature is returned immediately.
    - Position gate: cursor is on the same line as the first written arg but
      before it, such as on the `?` in `a +? b`, which belongs to the call to
      `add_partial`.
    - Compiler-generated constructor: the compiler turns an object literal, a
      lambda or a partial application into a call to a constructor that isn't in
      the source. For a written argument of a partial application, the applied
      method is returned. Otherwise, the call is skipped.

    Named arguments: after typecheck the compiler puts named-arg values in
    tk_positionalargs in parameter order, so activeParameter is the index of
    the value there.
    Named-arg name tokens (the identifiers before `=`) are not part of any
    arg slot; find_node_at returns None for them and no signature is shown.
    """
    var current: AST box = node
    var pos_arg_child: (AST box | None) = None

    while true do
      match current.parent()
      | let parent: AST box =>
        let pid = parent.id()
        if pid == TokenIds.tk_positionalargs() then
          pos_arg_child = current
        elseif pid == TokenIds.tk_call() then
          let from_callee: Bool =
            try
              current == parent(0)?
            else
              false
            end

          if from_callee then
            // Nothing is written in the parentheses: cursor is naturally on the
            // callee — show sig.
            if
              _is_written_without_args(parent) and
              (not _is_generated_constructor(parent))
            then
              try
                return (_definition(parent(0)?)?, 0)
              end
              break
            end
            // The call has written args, or the compiler added it with default
            // values or for a literal — skip this call.
            pos_arg_child = None
          else
            let before_first_arg: Bool =
              try
                let first_start = _first_arg_start(parent)?
                (cursor_line == first_start.line()) and
                  (cursor_col < first_start.column())
              else
                false
              end

            if before_first_arg then
              pos_arg_child = None
            else
              let active: USize =
                match \exhaustive\ pos_arg_child
                | let fc: AST box =>
                  try
                    let args = parent(1)?
                    var idx: USize = 0
                    for arg in args.children() do
                      if arg == fc then
                        break
                      end
                      idx = idx + 1
                    end
                    idx
                  else
                    0
                  end
                | None => 0
                end
              if _is_generated_constructor(parent) then
                try
                  return _applied_method(parent, active)?
                end
                pos_arg_child = None
              else
                try
                  return (_definition(parent(0)?)?, active)
                end
                break
              end
            end
          end
        end
        current = parent
      else
        break
      end
    end
    None

  fun _definition(callee: AST box): AST box ? =>
    """
    Returns the definition of the method that `callee` refers to.
    """
    _unqualified(callee).definitions()(0)?

  fun _unqualified(callee: AST box): AST box =>
    """
    Returns the reference to a method in `callee` without its type arguments.
    """
    // After typecheck, `f[T]` is a node with the same ID as `f`. Its children
    // are the reference to `f` and the type arguments, so definitions() can't
    // resolve it.
    try
      let inner = callee(0)?
      match inner.id()
      | TokenIds.tk_funref() | TokenIds.tk_beref()
      | TokenIds.tk_newref() | TokenIds.tk_newberef() => return inner
      end
    end
    callee

  fun _is_written_without_args(call: AST box): Bool =>
    """
    Whether `call` has no written arguments. This is false for a call that the
    compiler added and gave default values, such as `String.create()` for
    `String`, and true for an added call that has no arguments at all.
    """
    try
      let args = call(1)?
      if args.child() is None then return true end
      for arg in args.children() do
        if not _is_default(arg) then return false end
      end
      // A constructor call that isn't written is at the position of its callee.
      let callee = call(0)?
      match callee.id()
      | TokenIds.tk_newref() | TokenIds.tk_newberef() =>
        call.position() != callee.position()
      else
        true
      end
    else
      true
    end

  fun _is_default(arg: AST box): Bool =>
    """
    Whether the compiler filled in the argument `arg` because it isn't written.
    This is true for a written `__loc` too, because it becomes the same object
    as a default one.
    """
    // Matches `COPIED_DEFAULT_ANNOTATION` in `src/libponyc/pass/traits.h`. If
    // this string drifts, there's no help for calls without written arguments.
    arg.has_annotation("ponyint_copied_default") or
      try
        // Matches `LOCATION_ANNOTATION` in `src/libponyc/pass/sugar.h`. If this
        // string drifts, `__loc` counts as a written argument.
        _constructed_type(arg.child() as AST box)?
          .has_annotation("ponyint_location")
      else
        false
      end

  fun _constructed_type(call: AST box): AST box ? =>
    """
    Returns the type whose constructor `call` calls. Errors if it calls
    something else.
    """
    let method = _definition(call(0)?)?
    if method.id() != TokenIds.tk_new() then error end
    (method.parent() as AST box).parent() as AST box

  fun _is_generated(entity: AST box): Bool =>
    """
    Whether the compiler made the type `entity`, for example from an object
    literal.
    """
    try
      (entity(0)?.token_value() as String).at("$")
    else
      false
    end

  fun _is_generated_constructor(call: AST box): Bool =>
    """
    Whether `call` creates an object of a type that the compiler made.
    """
    try _is_generated(_constructed_type(call)?) else false end

  fun _applied_method(
    call: AST box,
    idx: USize)
    : ((AST box, USize) | None) ?
  =>
    """
    For the call that creates the object for a partial application, returns the
    definition of the applied method and the index of its parameter that gets
    argument `idx` of `call`, or None if the definition can't be found. Errors
    if `call` is a different one or if argument `idx` is the receiver.
    """
    let entity = _constructed_type(call)?
    // Matches `PARTIAL_APP_ANNOTATION` in `src/libponyc/expr/lambda.h`.
    // `partial_application` in `src/libponyc/expr/call.c` builds this class.
    // Its fields hold the written arguments and the receiver, unless that's a
    // type. `apply` passes them to the method. If the string or the class
    // changes, help shows the call around the partial application instead.
    if not entity.has_annotation("ponyint_partial_app") then error end
    let field = _assigned_field(_definition(call(0)?)?, idx)?
    let applied = _member(entity, "apply")?(7)?.child() as AST box
    var param: USize = 0
    for arg in applied(1)?.children() do
      if _is_field(arg.child() as AST box, field) then
        return
          try (_applied_definition(entity, applied)?, param) else None end
      end
      param = param + 1
    end
    error

  fun _applied_definition(entity: AST box, applied: AST box): AST box ? =>
    """
    Returns the definition of the method that `applied`, a call in `entity`,
    calls.
    """
    let callee = _unqualified(applied(0)?)
    let receiver = callee(0)?
    if receiver.id() == TokenIds.tk_fvarref() then
      // In a `box` `apply`, the field has a viewpoint type, which definitions()
      // doesn't resolve. Use the type that the field is declared with.
      let field = receiver(1)?.token_value() as String
      let method = callee(1)?.token_value() as String
      _method_of_type(_member(entity, field)?(1)?, method)?
    else
      callee.definitions()(0)?
    end

  fun _method_of_type(receiver_type: AST box, name: String): AST box ? =>
    """
    Returns the definition of the method `name` of `receiver_type`. In a union
    or an intersection, that's the one of the first type that has it.
    """
    match receiver_type.id()
    | TokenIds.tk_uniontype() | TokenIds.tk_isecttype() =>
      for member in receiver_type.children() do
        try return _method_of_type(member, name)? end
      end
      error
    else
      receiver_type.definitions()(0)?.find_in_scope(name) as AST box
    end

  fun _assigned_field(constructor: AST box, idx: USize): String ? =>
    """
    Returns the name of the field that `constructor` sets to its parameter
    `idx`, with `field = consume param`.
    """
    let param = constructor(3)?(idx)?(0)?.token_value() as String
    for expr in constructor(7)?.children() do
      if expr.id() == TokenIds.tk_assign() then
        let value = expr(1)?(1)?(0)?.token_value() as String
        if value == param then
          return expr(0)?(1)?.token_value() as String
        end
      end
    end
    error

  fun _is_field(expr: AST box, name: String): Bool =>
    """
    Whether `expr` refers to the field `name`.
    """
    try
      (expr.id() == TokenIds.tk_fvarref()) and
        ((expr(1)?.token_value() as String) == name)
    else
      false
    end

  fun _member(entity: AST box, name: String): AST box ? =>
    """
    Returns the field or the `fun` called `name` in `entity`.
    """
    for member in entity(4)?.children() do
      let id = member(if member.id() == TokenIds.tk_fun() then 1 else 0 end)?
      match id.token_value()
      | let n: String if n == name => return member
      end
    end
    error

  fun _first_arg_start(call: AST box): Position ? =>
    """
    Returns a position to compare with the cursor: a cursor on the same line
    and left of it is before the written arguments of `call`. This is the start
    of the first written argument, or of a default value if that is earlier.
    Errors if the call has no arguments.
    """
    let first_seq = call(1)?.child() as AST box
    let first_arg = first_seq.child() as AST box
    // AST.span() starts at the operator for `x is y`, `x as T` and `x = y`.
    let start =
      match \exhaustive\ ASTSourceSpan(first_arg, call.source_file() as String)
      | (let s: Position, _) => s
      | None => first_arg.position()
      end
    // The arguments are in parameter order and include default values. If the
    // written ones don't fill the first parameters in order, the call has a
    // tk_argorder. Its first child is at the name of the first written
    // argument, or at `where` if that argument is positional.
    let named = call(2)?
    if named.id() == TokenIds.tk_argorder() then
      let written = (named.child() as AST box).position()
      if written < start then return written end
    end
    start

  fun _extract_param_list(params: AST box): Array[String] =>
    """
    Returns one string per parameter in the form "name: Type".
    """
    let result = Array[String]
    if params.id() == TokenIds.tk_params() then
      for param in params.children() do
        try
          let pid = param(0)?
          if pid.id() == TokenIds.tk_id() then
            let name = pid.nice_name()
            let type_str =
              try
                let ptype = param(1)?
                if ptype.id() != TokenIds.tk_none() then
                  ": " + _TypeFormatter.extract_type(ptype)
                else
                  ""
                end
              else
                ""
              end
            result.push(name + type_str)
          end
        end
      end
    end
    result

  fun _build_label(
    def: AST box,
    keyword: String val,
    param_strs: Array[String] box): (String, Array[(USize, USize)])
  =>
    """
    Builds the full signature label string and computes per-parameter
    byte-offset pairs [start, end) into that string.
    Uses string concatenation (not mutation) so the label is String val.
    """
    let offsets = Array[(USize, USize)]

    // Build prefix via concatenation so the result is String iso^ -> val
    var label: String val = keyword
    try
      let cap = _TypeFormatter.extract_capability(def(0)?.id())
      if cap.size() > 0 then
        label = label + " " + cap
      end
    end
    label = label + " "
    try
      if def(0)?.id() == TokenIds.tk_at() then label = label + "@" end
      let name_node = def(1)?
      if name_node.id() == TokenIds.tk_id() then
        label = label + (name_node.token_value() as String)
      end
    end
    try
      let tp = def(2)?
      if tp.id() == TokenIds.tk_typeparams() then
        label = label + _TypeFormatter.extract_type_params(tp)
      end
    end
    label = label + "("
    // Offsets are byte positions into `label`. LSP 3.17 specifies parameter
    // label offsets in the negotiated encoding (default: UTF-16 code units).
    // Pony identifiers and type names are ASCII-only, so byte offsets and
    // UTF-16 code unit offsets are equivalent. If non-ASCII ever appears in
    // a label (e.g. a unicode identifier), these offsets would be wrong.
    var first = true
    for param_str in param_strs.values() do
      let sep: String val =
        if first then
          ""
        else
          ", "
        end
      first = false
      let start: USize = label.size() + sep.size()
      label = label + sep + param_str
      offsets.push((start, label.size()))
    end
    label = label + ")"
    if keyword == "fun" then
      try
        let rt = def(4)?
        let rt_str = _TypeFormatter.extract_type(rt)
        if rt_str.size() > 0 then
          label = label + ": " + rt_str
        end
      end
    end
    try
      if def(6)?.id() == TokenIds.tk_question() then label = label + " ?" end
    end
    (label, offsets)
