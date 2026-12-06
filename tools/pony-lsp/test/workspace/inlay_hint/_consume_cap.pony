class _ConsumeCap
  """
  An inferred local whose capability `consume val` changed.
  """
  fun demo(): String val =>
    let s: String iso = recover iso String end
    let v = consume val s
    v

  fun generic[T: String iso](x: T): String val =>
    let w = consume val x
    w
