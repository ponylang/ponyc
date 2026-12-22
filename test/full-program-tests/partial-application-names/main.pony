use @pony_exitcode[None](code: I32)

actor Main is Cases
  """
  A partial application has the names of its target's parameters, and none of
  them clash with the names in the file that it is in. See `cases.pony`.
  """
  new create(env: Env) =>
    if passed() then @pony_exitcode(1) end
