class _ActorLiteralCapture
  fun demo(k: U32) =>
    let a = object
      let j: U32 = k + 1
      let m: U32 = k + 2
      let k: U32 = 3
      be go() => None
    end
    a.go()

  fun nested(k: U32) =>
    let a = object
      let o: Any tag = object
        let i: U32 = k
        let j: U32 = k
        be go() => None
      end
      let k: U32 = 3
      be go() => None
    end
    a.go()
