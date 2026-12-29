use "json"

class val SemanticTokenLegend
  """
  The token types shared by the client and the server. The index of a
  type in the legend is its number in each full token response.
  """
  let _types: Array[String] val
  let refresh: Bool

  new val create(capabilities: JSONObject) =>
    let caps = JSONNav(capabilities)
    let tokens = caps("textDocument")("semanticTokens")
    _types = _negotiate(tokens)
    refresh =
      (_types.size() > 0) and
        try
          caps("workspace")("semanticTokens")("refreshSupport").as_bool()?
        else
          false
        end

  fun tag _negotiate(tokens: JSONNav): Array[String] val =>
    let result = recover iso Array[String] end
    try
      match tokens("requests")("full").json()
      | true | let _: JSONObject => None
      else
        return consume result
      end
      if not _contains(tokens("formats").as_array()?, "relative") then
        return consume result
      end
      let supported = tokens("tokenTypes").as_array()?
      if _contains(supported, "modifier") then
        result.push("modifier")
      elseif _contains(supported, "keyword") then
        result.push("keyword")
      end
      for kind in
        ["type"; "typeParameter"; "method"; "property"; "parameter"; "variable"]
          .values()
      do
        if _contains(supported, kind) then result.push(kind) end
      end
    end
    consume result

  fun tag _contains(items: JSONArray, name: String): Bool =>
    for item in items.values() do
      match item
      | let s: String if s == name => return true
      end
    end
    false

  fun enabled(): Bool =>
    """
    Return whether the client and the server can use full semantic tokens.
    """
    _types.size() > 0

  fun index(kind: String): (I64 | None) =>
    """
    Return the index of the token type in the legend, or None if absent.
    For modifier, fall back to the index of keyword.
    """
    for (i, name) in _types.pairs() do
      if (name == kind) or ((kind == "modifier") and (name == "keyword")) then
        return i.i64()
      end
    end
    None

  fun advertise(capabilities: JSONObject): JSONObject =>
    """
    Add full token support to the server capabilities if the client uses it.
    """
    if not enabled() then return capabilities end
    var types = JSONArray
    for kind in _types.values() do types = types.push(kind) end
    let legend = JSONObject
      .update("tokenTypes", types)
      .update("tokenModifiers", JSONArray)
    capabilities.update(
      "semanticTokensProvider",
      JSONObject.update("legend", legend).update("full", true))
