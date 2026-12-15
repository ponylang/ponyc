// `%%` and `%%~` on signed operands of opposite sign, where the floored
// quotient times the divisor is outside the type. The modulo itself is inside
// the type, so each result is defined, and the two operators give the same
// result.
actor Main
  new create(env: Env) =>
    let x0: I8 = 1
    let y0: I8 = I8.min_value()
    env.out.print((x0 %% y0).string())
    env.out.print((x0 %%~ y0).string())
    let x1: I8 = I8.max_value()
    let y1: I8 = -102
    env.out.print((x1 %% y1).string())
    env.out.print((x1 %%~ y1).string())
    let x2: I16 = 1
    let y2: I16 = I16.min_value()
    env.out.print((x2 %% y2).string())
    env.out.print((x2 %%~ y2).string())
    let x3: I16 = I16.max_value()
    let y3: I16 = -26214
    env.out.print((x3 %% y3).string())
    env.out.print((x3 %%~ y3).string())
    let x4: I32 = 1
    let y4: I32 = I32.min_value()
    env.out.print((x4 %% y4).string())
    env.out.print((x4 %%~ y4).string())
    let x5: I32 = I32.max_value()
    let y5: I32 = -1717986918
    env.out.print((x5 %% y5).string())
    env.out.print((x5 %%~ y5).string())
    let x6: I64 = 1
    let y6: I64 = I64.min_value()
    env.out.print((x6 %% y6).string())
    env.out.print((x6 %%~ y6).string())
    let x7: I64 = I64.max_value()
    let y7: I64 = -7378697629483820646
    env.out.print((x7 %% y7).string())
    env.out.print((x7 %%~ y7).string())
    let x8: I128 = 1
    let y8: I128 = I128.min_value()
    env.out.print((x8 %% y8).string())
    env.out.print((x8 %%~ y8).string())
    let x9: I128 = I128.max_value()
    let y9: I128 = -136112946768375385385349842972707284582
    env.out.print((x9 %% y9).string())
    env.out.print((x9 %%~ y9).string())
