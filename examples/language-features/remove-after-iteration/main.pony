use "collections"

actor Main
  new create(env: Env) =>
    let stock = Map[String, USize]
    stock("apples") = 0
    stock("pears") = 4
    stock("plums") = 0

    let sold_out = Array[String]
    for (name, count) in stock.pairs() do
      if count == 0 then sold_out.push(name) end
    end

    for name in sold_out.values() do
      try
        stock.remove(name)?
      else
        env.err.print("Missing stock entry for " + name)
        env.exitcode(1)
        return
      end
    end

    for (name, count) in stock.pairs() do
      env.out.print(name + " " + count.string())
    end
