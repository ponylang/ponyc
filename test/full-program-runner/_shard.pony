use "collections"

primitive _Shard
  """
  Selects one part of the tests, so that separate runs can each run a
  different part.
  """
  fun apply(definitions: Array[_TestDefinition] val, part: String)
    : (Array[_TestDefinition] val | String)
  =>
    """
    The tests in `part`, or the reason `part` is not valid. `part` is I/N, for
    the I-th of N parts. Each test is in exactly one of the N parts. The order
    of `definitions` doesn't change which tests are in a part.
    """
    (let index, let count) =
      try
        let numbers = part.split_by("/")
        if numbers.size() != 2 then error end
        (numbers(0)?.usize()?, numbers(1)?.usize()?)
      else
        return "--shard must be I/N, not " + part
      end

    if (index < 1) or (index > count) then
      return "--shard names a part that doesn't exist: " + part
    end

    // The definitions come in the order of the directory entries, which can
    // differ between two machines.
    let names = Array[String](definitions.size())
    for definition in definitions.values() do names.push(definition.name) end
    Sort[Array[String], String](names)

    let picked = Set[String]
    for (i, name) in names.pairs() do
      if (i % count) == (index - 1) then picked.set(name) end
    end

    // A run of no tests would exit 0.
    if picked.size() == 0 then
      return "--shard names a part without tests: " + part
    end

    let result = recover iso Array[_TestDefinition](picked.size()) end
    for definition in definitions.values() do
      if picked.contains(definition.name) then result.push(definition) end
    end
    consume result
