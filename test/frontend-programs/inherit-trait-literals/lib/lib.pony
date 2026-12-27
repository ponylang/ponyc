trait T064T[A: Any val]
  fun n(): String => "n"
  fun m(): T064T[Array[A] val] val => object val is T064T[Array[A] val] end

trait T167T[A: Any val]
  fun get(): A
  fun m(x: A): T167T[A] val => object val is T167T[A] fun get(): A => x end
