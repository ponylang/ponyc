use "json"

class val Settings is Equatable[Settings]
  """
  Settings that are expected to arrive from the client.

  Expected format:

  ```json
  {
    "defines": ["DEFINE1", "DEFINE2"],
    "ponypath": ["/foo/bar", "/baz"]
  }
  ```
  """
  let _defines: Array[String] val
    """
    Userflags, usually defined by `-D` when calling ponyc.
    """
  let _ponypath: Array[String] val
    """
    Additional ponypath entries, that will be added
    to the entries that pony-lsp adds on its own:

    1. the stdlib path
    2. path list extracted from the `PONYPATH` environment variable
    """

  new val from_json(data: JSONObject) =>
    """
    Parse settings from a JSON object.
    """
    let defs =
      recover trn Array[String].create(4) end
    try
      let json_arr =
        JSONPathParser.compile("$.defines")?.query_one(data) as JSONArray
      for elem in json_arr.values() do
        try
          defs.push(elem as String)
        end
      end
    else
      JSONArray
    end
    this._defines = consume defs

    this._ponypath =
      try
        let pony_path_json =
          JSONPathParser.compile("$.ponypath")?.query_one(data)
        match pony_path_json
        | let arr: JSONArray =>
          let pony_path_array =
            recover trn
              Array[String].create(arr.size())
            end
          for json_entry in arr.values() do
            try
              pony_path_array.push(json_entry as String)
            end
          end
          consume pony_path_array
        | let pony_path_str: String =>
          [pony_path_str]
        else
          []
        end
      else
        []
      end

  new val empty() =>
    _defines = []
    _ponypath = []

  fun eq(that: box->Settings): Bool =>
    """
    Return whether both have the same defines and paths in the same order.
    """
    _is_same(_defines, that._defines) and _is_same(_ponypath, that._ponypath)

  fun _is_same(a: Array[String] val, b: Array[String] val): Bool =>
    if a.size() != b.size() then return false end
    for (i, item) in a.pairs() do
      if try item != b(i)? else true end then return false end
    end
    true

  fun val defines(): Array[String] val =>
    this._defines

  fun val ponypath(): Array[String] val =>
    this._ponypath
