use ".."
use "pony_compiler"

use @ast_annotation[Pointer[None] val](node: Pointer[None] tag)

type _NameAtCursor is (AST box | _NamedArgument)

class _NamedArgument
  """
  One name after `where` and the parameters that the call supplies by that name.
  A call on a union can supply a parameter of more than one method.
  """
  let first: Position
  let last: Position
  let parameter: AST
  let parameters: Array[AST]

  new create(first': Position, last': Position, parameters': Array[AST]) ? =>
    parameter = parameters'(0)?
    first = first'
    last = last'
    parameters = parameters'

primitive _NamedArguments
  """
  Finds the names at a call and the parameters they supply. For rename,
  pass `fixed` to collect parameters that assignment syntax requires to
  have the name `value`.
  """
  fun apply(
    call: AST box,
    cursor: (Position | None) = None,
    fixed: (Array[AST] | None) = None)
    : Array[_NamedArgument]
  =>
    let result = Array[_NamedArgument]
    try
      let args = call(1)?
      if args.id() != TokenIds.tk_positionalargs() then return result end
      var methods: (Array[AST] | None) = None
      for arg in args.children() do
        try
          let marks = _marks(arg)?
          for mark in marks.children() do
            // Matches the argument markers in src/libponyc/expr/call.c.
            // A mismatch drops names or permits an invalid assignment rename.
            let written =
              match mark.token_value()
              | "ponyint_argument_name" => true
              | "ponyint_update_value" if fixed isnt None => false
              else
                continue
              end
            let first = mark.position()
            match cursor
            | let pos: Position =>
              if (first.line() != pos.line()) or (pos < first) then
                continue
              end
            end
            if methods is None then methods = _methods(call)? end
            let params = if written then Array[AST] else fixed as Array[AST] end
            _parameters(methods as Array[AST], arg, params)
            if written then
              let size = params(0)?(0)?.nice_name().size()
              let last = Position(first.line(), (first.column() + size) - 1)
              result.push(_NamedArgument(first, last, params)?)
            end
          end
        end
      end
    end
    result

  fun _annotation[T](node: Pointer[T] val): Pointer[T] val =>
    @ast_annotation[Pointer[T] val](node)

  fun _marks(arg: AST box): AST ? =>
    let ptr = _annotation(arg.raw)
    if ptr.is_null() then error end
    AST(ptr, arg.strtab)

  fun _methods(call: AST box): Array[AST] ? =>
    Members.definitions(SignatureHelp._unqualified(call(0)?))

  fun _parameters(methods: Array[AST], arg: AST, result: Array[AST]) =>
    let slot = arg.sibling_idx()
    for method in methods.values() do
      try
        let param = method(3)?(slot)?
        if not _selected(arg, param(0)?) then continue end
        if
          (method.id() == TokenIds.tk_fun()) and
          Literals.is_partial_application(Members.entity_of(method) as AST)
        then
          _forwarded(method, param, result)?
        else
          result.push(param)
        end
      end
    end

  fun _selected(arg: AST, id: AST): Bool =>
    // Only a receiver with several possible methods needs these marks.
    // Without the test, a call through an intersection can rename a
    // parameter of a method that cannot take the type arguments.
    var restricted = false
    try
      for mark in _marks(arg)?.children() do
        if (mark.token_value() as String) != "ponyint_argument_parameter" then
          continue
        end
        restricted = true
        if
          (mark.position() == id.position()) and
          ((mark.source_file() as String) == (id.source_file() as String))
        then
          return true
        end
      end
    end
    not restricted

  fun _forwarded(method: AST, param: AST, result: Array[AST]) ? =>
    // The generated apply method has one copy of the parameter. The call
    // it forwards to can have several, as on a union receiver.
    let call = method(7)?(0)?
    for arg in call(1)?.children() do
      let value = arg(0)?
      if
        (value.id() == TokenIds.tk_consume()) and
        (value(1)?.definitions()(0)? == param)
      then
        _parameters(_methods(call)?, arg, result)
        return
      end
    end
