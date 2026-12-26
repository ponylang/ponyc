use "collections"

class val _Results
  let name: String
  let samples: Array[U64]
  let iterations: U64
  let overhead: Bool

  new val create(
    name': String,
    samples': Array[U64] iso,
    iterations': U64,
    overhead': Bool)
  =>
    name = name'
    samples = consume samples'
    iterations = iterations'
    overhead = overhead'
    Sort[Array[U64], U64](samples)

  fun raw_str(): String =>
    let str = recover String end
    str .> append(name) .> append(",")
    for n in samples.values() do
      let nspi = n / iterations
      str .> append(nspi.string()) .> append(",")
    end
    if samples.size() > 0 then try str.pop()? end end
    str

  fun sum(): U64 =>
    var sum': U64 = 0
    try
      for i in Range[USize].till(0, samples.size()) do
        sum' = sum' + samples(i)?
      end
    end
    sum'

  fun mean(): F64 =>
    sum().f64() / samples.size().f64()

  fun median(): F64 =>
    try
      let len = samples.size()
      let i = len / 2
      if (len % 2) == 1 then
        samples(i)?.f64()
      else
        (let lo, let hi) = (samples(i - 1)?, samples(i)?)
        ((lo.f64() + hi.f64()) / 2).round()
      end
    else
      0
    end

  fun std_dev(): F64 =>
    // sample standard deviation
    if samples.size() < 2 then return 0 end
    let mean' = mean()
    var sum_squares: F64 = 0

    for sample in samples.values() do
      let difference = sample.f64() - mean'
      sum_squares = sum_squares + (difference * difference)
    end

    (sum_squares / (samples.size() - 1).f64()).sqrt()
