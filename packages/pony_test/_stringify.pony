primitive _Stringify
  fun apply[T](t: T): (T^, String) =>
    let digest = (digestof t)
    let s = _text[T!](t, digest)
    (consume t, consume s)

  fun _text[A](value: A, digest: USize): String =>
    """
    `value` as a string if it's a `Stringable`, a `ReadSeq` of them, or a small
    tuple of these. Otherwise, or if some value of type `A` can't be read, the
    identity of `value`.
    """
    iftype A <: #read then
      match value
      | let str: Stringable =>
        str.string()
      | let rs: ReadSeq[Stringable] =>
        "[" + " ".join(rs.values()) + "]"
      | (let s1: Stringable, let s2: Stringable) =>
        "(" + s1.string() + ", " + s2.string() + ")"
      | (let s1: Stringable, let s2: ReadSeq[Stringable]) =>
        "(" + s1.string() + ", [" + " ".join(s2.values()) + "])"
      | (let s1: ReadSeq[Stringable], let s2: Stringable) =>
        "([" + " ".join(s1.values()) + "], " + s2.string() + ")"
      | (let s1: ReadSeq[Stringable], let s2: ReadSeq[Stringable]) =>
        "([" + " ".join(s1.values()) + "], [" + " ".join(s2.values()) + "])"
      | (let s1: Stringable, let s2: Stringable, let s3: Stringable) =>
        "(" + s1.string() + ", " + s2.string() + ", " + s3.string() + ")"
      | ((let s1: Stringable, let s2: Stringable), let s3: Stringable) =>
        "((" + s1.string() + ", " + s2.string() + "), " + s3.string() + ")"
      | (let s1: Stringable, (let s2: Stringable, let s3: Stringable)) =>
        "(" + s1.string() + ", (" + s2.string() + ", " + s3.string() + "))"
      | (let s1: Stringable, let s2: Stringable, let s3: Stringable,
        let s4: Stringable) =>
        "(" + s1.string() + ", " + s2.string() + ", " + s3.string() +
          ", " + s4.string() + ")"
      else
        _identity(digest)
      end
    else
      _identity(digest)
    end

  fun _identity(digest: USize): String =>
    "<identity:" + digest.string() + ">"
