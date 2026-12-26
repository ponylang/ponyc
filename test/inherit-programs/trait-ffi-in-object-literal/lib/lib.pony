use @llabs[I64](x: I64)

interface G
  fun g(): I64

trait T
  fun f(): G val =>
    object val is G
      fun g(): I64 =>
        @llabs(-5)
    end
