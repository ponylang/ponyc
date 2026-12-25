// The members of these unions and intersections are equivalent. One uses
// WidthFirst where the other uses HeightFirst, and those name the parameters of
// `area` in the opposite order. The result of a call has the types of all
// members, and it's one value at run time.

interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

primitive Shape is (WidthFirst & HeightFirst)
  fun area(x: U32, y: U32): U32 => (x * 10) + y

interface val GetWidth
  fun shape(): WidthFirst
  fun pair(): (U8, WidthFirst)
  fun maybe(): ((U8, WidthFirst) | None)
  fun apply_to(f: {(WidthFirst): U32} val): U32
  fun keep[A: Any val](a: A): (A, WidthFirst)

interface val GetHeight
  fun shape(): HeightFirst
  fun pair(): (U8, HeightFirst)
  fun maybe(): ((U8, HeightFirst) | None)
  fun apply_to(f: {(HeightFirst): U32} val): U32
  fun keep[B: Any val](b: B): (B, HeightFirst)

primitive Get is (GetWidth & GetHeight)
  fun shape(): Shape => Shape
  fun pair(): (U8, Shape) => (1, Shape)
  fun maybe(): ((U8, Shape) | None) => (2, Shape)
  fun apply_to(f: {(Shape): U32} val): U32 => f(Shape)
  fun keep[C: Any val](c: C): (C, Shape) => (c, Shape)

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    union(Get)
    intersection(Get)
    arrays([Shape; Shape])

    // Two equivalent tuples from the branches of an if.
    let w: (U8, WidthFirst) = (6, Shape)
    let h: (U8, HeightFirst) = (7, Shape)
    let either = if env.args.size() > 100 then w else h end
    _out.print(either._1.string() + " " + either._2.area(6, 7).string())

  fun union(g: (GetWidth | GetHeight)) =>
    let shape = g.shape()
    let as_width: WidthFirst = shape
    let as_height: HeightFirst = shape
    _out.print(
      shape.area(2, 3).string() + " " +
      as_width.area(where width = 2, height = 3).string() + " " +
      as_height.area(where width = 2, height = 3).string())

    (let n, let s) = g.pair()
    _out.print(n.string() + " " + s.area(1, 2).string() + " " +
      g.pair()._1.string())

    match g.maybe()
    | (let m: U8, let x: WidthFirst) =>
      _out.print(m.string() + " " + x.area(3, 4).string())
    | None => _out.print("none")
    end

    _out.print(g.apply_to({(x) => x.area(4, 5) }).string())
    _out.print(g.keep[String]("keep")._1 + " " + g.keep(U8(8))._1.string())

    let shapes = [g.shape(); g.shape()]
    _out.print(shapes.size().string())

  fun intersection(g: (GetWidth & GetHeight)) =>
    let get = g~shape()
    _out.print(get().area(5, 6).string() + " " + g.pair()._1.string() + " " +
      g.apply_to({(x) => x.area(4, 5) }).string())

  fun arrays(a: (Array[WidthFirst] | Array[HeightFirst])) =>
    a.push(Shape)

    for (i, shape) in a.pairs() do
      _out.print(i.string() + " " + shape.area(i.u32(), 9).string())
    end

    for shape in a.values() do
      _out.print(shape.area(7, 8).string())
    end
