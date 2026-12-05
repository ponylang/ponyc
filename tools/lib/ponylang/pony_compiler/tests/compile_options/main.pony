actor Main
  new create(env: Env) =>
    ifdef "pony_compiler_test_flag" then
      None
    end
    ifdef debug then
      None
    end
