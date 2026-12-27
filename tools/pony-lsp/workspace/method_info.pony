use "pony_compiler"

class val ParamInfo
  """
  Information about a method parameter.
  """
  let name: String
  let param_type: String
  let default_value: String

  new val create(
    name': String,
    param_type': String = "",
    default_value': String = "")
  =>
    name = name'
    param_type = param_type'
    default_value = default_value'

  fun declaration(): String =>
    """
    Return the name, the type and the default value, such as
    `x: U32 val = 1`.
    """
    let result = name.clone()
    if param_type != "" then result .> append(": ") .> append(param_type) end
    if default_value != "" then
      result .> append(" = ") .> append(default_value)
    end
    consume result

class val MethodInfo
  """
  Information about a method declaration.
  """
  let keyword: String
  let name: String
  let receiver_cap: String
  let type_params: String
  let params: Array[ParamInfo] val
  let return_type: String
  let guard: String
  let is_partial: Bool
  let docstring: String

  new val create(
    keyword': String,
    name': String,
    receiver_cap': String = "",
    type_params': String = "",
    params': Array[ParamInfo] val = [],
    return_type': String = "",
    guard': String = "",
    is_partial': Bool = false,
    docstring': String = "")
  =>
    keyword = keyword'
    name = name'
    receiver_cap = receiver_cap'
    type_params = type_params'
    params = params'
    return_type = return_type'
    guard = guard'
    is_partial = is_partial'
    docstring = docstring'

  fun signature(): String =>
    """
    Return the declaration of the method, without its body.
    """
    let result = recover String end
    result.append(_before_params())
    for (i, param) in params.pairs() do
      if i > 0 then result.append(", ") end
      result.append(param.declaration())
    end
    result.append(")")
    if return_type != "" then result .> append(": ") .> append(return_type) end
    if guard != "" then result .> append(" iftype ") .> append(guard) end
    if is_partial then result.append(" ?") end
    consume result

  fun param_ranges(): Array[(USize, USize)] =>
    """
    Return the start and the exclusive end of each parameter in `signature()`,
    in UTF-16 code units, the default position encoding of the language server
    protocol.
    """
    let result = Array[(USize, USize)](params.size())
    var start = _utf16_size(_before_params())
    for param in params.values() do
      let param_end = start + _utf16_size(param.declaration())
      result.push((start, param_end))
      start = param_end + 2 // the comma and the space
    end
    result

  fun _before_params(): String =>
    let cap = if receiver_cap != "" then receiver_cap + " " else "" end
    keyword + " " + cap + name + type_params + "("

  fun _utf16_size(text: String): USize =>
    var size: USize = 0
    for char in text.runes() do
      size = size + if char > 0xFFFF then 2 else 1 end
    end
    size

primitive _DeclarationReader
  """
  Gets the information about a declaration from its AST node.
  """

  fun method(definition: AST box): MethodInfo ? =>
    """
    Errors if `definition` isn't a method definition. A method with specialized
    versions is one definition with all of them. This describes the version
    without a guard.
    """
    let node =
      if definition.id() == TokenIds.tk_methodgroup() then
        _unguarded(definition)?
      else
        definition
      end
    let keyword =
      match node.id()
      | TokenIds.tk_fun() => "fun"
      | TokenIds.tk_be() => "be"
      | TokenIds.tk_new() => "new"
      else
        error
      end
    let cap = node(0)?.id()
    let at = if cap == TokenIds.tk_at() then "@" else "" end
    let params = recover trn Array[ParamInfo] end
    for child in node(3)?.children() do params.push(param(child)?) end
    // `be` and `new` can't have a written return type. The compiler adds one.
    let return_type =
      if keyword == "fun" then _TypeFormatter.extract_type(node(4)?) else "" end
    let doc = node(8)?
    MethodInfo(
      keyword,
      at + (node(1)?.token_value() as String),
      _TypeFormatter.extract_capability(cap),
      _TypeFormatter.extract_type_params(node(2)?),
      consume params,
      return_type,
      _guard(node(5)?),
      node(6)?.id() == TokenIds.tk_question(),
      if doc.id() == TokenIds.tk_string() then
        doc.token_value() as String
      else
        ""
      end)

  fun _unguarded(group: AST box): AST box ? =>
    for version in group.children() do
      if version(5)?.id() == TokenIds.tk_none() then return version end
    end
    error

  fun param(node: AST box): ParamInfo ? =>
    """
    Errors if `node` isn't the definition of a parameter.
    """
    if node.id() != TokenIds.tk_param() then error end
    ParamInfo(
      node(0)?.nice_name(),
      _TypeFormatter.extract_type(node(1)?),
      _TypeFormatter.extract_default(node))

  fun _guard(node: AST box): String =>
    match node.id()
    | TokenIds.tk_iftypeguard() =>
      try
        // If the compiler expanded a type alias in the guard, the written
        // subject and right side are additional children.
        let subject = try node(3)? else node(0)? end
        let right = try node(4)? else node(1)? end
        _TypeFormatter.extract_type(subject) + " <: " +
          _TypeFormatter.extract_type(right)
      else
        ""
      end
    | TokenIds.tk_iftypeguard_and() => _join_guards(node, " and ")
    | TokenIds.tk_iftypeguard_or() => _join_guards(node, " or ")
    else
      ""
    end

  fun _join_guards(node: AST box, separator: String): String =>
    let result = Array[String]
    for guard in node.children() do result.push(_guard(guard)) end
    separator.join(result.values())
