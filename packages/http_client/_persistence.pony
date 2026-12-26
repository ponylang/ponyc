primitive _Persistence
  """
  Whether a connection stays open for another request after a response, per RFC
  9112 section 9.3. A request with `Connection: close` ends it too.
  """
  fun apply(request: Headers box, version: Version, response: Headers box)
    : Bool
  =>
    if _has_option(request, "close") or _has_option(response, "close") then
      false
    else
      (version is HTTP11) or _has_option(response, "keep-alive")
    end

  fun _has_option(headers: Headers box, option: String): Bool =>
    for (name, value) in headers.values() do
      if name == "connection" then
        for part in value.split_by(",").values() do
          if (part.lower() .> strip()) == option then return true end
        end
      end
    end

    false
