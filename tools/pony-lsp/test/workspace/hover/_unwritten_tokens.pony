class _UnwrittenTokens is _Named
  let plain: String = ""
  let nested: Array[_Named] = Array[_Named]

  fun name(): String => plain

  fun loops(words: Array[String], pairs: Array[(U8, String)]) =>
    for word in words.values() do
      word.size()
    end
    for (index, other) in pairs.values() do
      other.size()
    end
    with guard = _Guard do
      guard.name()
    end

  fun captured(longer: String) =>
    let capture = {()(value = longer) => value.size() }

interface _Named
  fun box name(): String

class _Guard
  new ref create() => None
  fun box name(): String => ""
  fun dispose() => None

class _ShortTokens
  fun loops(xs: Array[U8], ob: String) =>
    for letter in xs.values() do letter.string() end
    for x in xs.values() do x.string() end
    with g = _Guard do g.name() end

  fun captures(ob: String) =>
    let size = ob~size()
    let capture = {()(variable = ob) => variable.size() }

  fun lambda_type(f: {(U8): U8}, input: InputStream) =>
    let gone = input~dispose()
