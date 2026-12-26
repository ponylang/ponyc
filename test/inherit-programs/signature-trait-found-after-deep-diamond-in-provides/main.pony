// C provides D44[U8], a diamond 44 levels deep, and then T[U8]. Finding T
// in C's provides list passes through the diamond, which has 2^44 paths;
// each trait is searched once. Expects 3, printed by T's m3().
trait D0[X: Any val]
trait A1[X: Any val] is D0[X]
trait B1[X: Any val] is D0[X]
trait D1[X: Any val] is (A1[X] & B1[X])
trait A2[X: Any val] is D1[X]
trait B2[X: Any val] is D1[X]
trait D2[X: Any val] is (A2[X] & B2[X])
trait A3[X: Any val] is D2[X]
trait B3[X: Any val] is D2[X]
trait D3[X: Any val] is (A3[X] & B3[X])
trait A4[X: Any val] is D3[X]
trait B4[X: Any val] is D3[X]
trait D4[X: Any val] is (A4[X] & B4[X])
trait A5[X: Any val] is D4[X]
trait B5[X: Any val] is D4[X]
trait D5[X: Any val] is (A5[X] & B5[X])
trait A6[X: Any val] is D5[X]
trait B6[X: Any val] is D5[X]
trait D6[X: Any val] is (A6[X] & B6[X])
trait A7[X: Any val] is D6[X]
trait B7[X: Any val] is D6[X]
trait D7[X: Any val] is (A7[X] & B7[X])
trait A8[X: Any val] is D7[X]
trait B8[X: Any val] is D7[X]
trait D8[X: Any val] is (A8[X] & B8[X])
trait A9[X: Any val] is D8[X]
trait B9[X: Any val] is D8[X]
trait D9[X: Any val] is (A9[X] & B9[X])
trait A10[X: Any val] is D9[X]
trait B10[X: Any val] is D9[X]
trait D10[X: Any val] is (A10[X] & B10[X])
trait A11[X: Any val] is D10[X]
trait B11[X: Any val] is D10[X]
trait D11[X: Any val] is (A11[X] & B11[X])
trait A12[X: Any val] is D11[X]
trait B12[X: Any val] is D11[X]
trait D12[X: Any val] is (A12[X] & B12[X])
trait A13[X: Any val] is D12[X]
trait B13[X: Any val] is D12[X]
trait D13[X: Any val] is (A13[X] & B13[X])
trait A14[X: Any val] is D13[X]
trait B14[X: Any val] is D13[X]
trait D14[X: Any val] is (A14[X] & B14[X])
trait A15[X: Any val] is D14[X]
trait B15[X: Any val] is D14[X]
trait D15[X: Any val] is (A15[X] & B15[X])
trait A16[X: Any val] is D15[X]
trait B16[X: Any val] is D15[X]
trait D16[X: Any val] is (A16[X] & B16[X])
trait A17[X: Any val] is D16[X]
trait B17[X: Any val] is D16[X]
trait D17[X: Any val] is (A17[X] & B17[X])
trait A18[X: Any val] is D17[X]
trait B18[X: Any val] is D17[X]
trait D18[X: Any val] is (A18[X] & B18[X])
trait A19[X: Any val] is D18[X]
trait B19[X: Any val] is D18[X]
trait D19[X: Any val] is (A19[X] & B19[X])
trait A20[X: Any val] is D19[X]
trait B20[X: Any val] is D19[X]
trait D20[X: Any val] is (A20[X] & B20[X])
trait A21[X: Any val] is D20[X]
trait B21[X: Any val] is D20[X]
trait D21[X: Any val] is (A21[X] & B21[X])
trait A22[X: Any val] is D21[X]
trait B22[X: Any val] is D21[X]
trait D22[X: Any val] is (A22[X] & B22[X])
trait A23[X: Any val] is D22[X]
trait B23[X: Any val] is D22[X]
trait D23[X: Any val] is (A23[X] & B23[X])
trait A24[X: Any val] is D23[X]
trait B24[X: Any val] is D23[X]
trait D24[X: Any val] is (A24[X] & B24[X])
trait A25[X: Any val] is D24[X]
trait B25[X: Any val] is D24[X]
trait D25[X: Any val] is (A25[X] & B25[X])
trait A26[X: Any val] is D25[X]
trait B26[X: Any val] is D25[X]
trait D26[X: Any val] is (A26[X] & B26[X])
trait A27[X: Any val] is D26[X]
trait B27[X: Any val] is D26[X]
trait D27[X: Any val] is (A27[X] & B27[X])
trait A28[X: Any val] is D27[X]
trait B28[X: Any val] is D27[X]
trait D28[X: Any val] is (A28[X] & B28[X])
trait A29[X: Any val] is D28[X]
trait B29[X: Any val] is D28[X]
trait D29[X: Any val] is (A29[X] & B29[X])
trait A30[X: Any val] is D29[X]
trait B30[X: Any val] is D29[X]
trait D30[X: Any val] is (A30[X] & B30[X])
trait A31[X: Any val] is D30[X]
trait B31[X: Any val] is D30[X]
trait D31[X: Any val] is (A31[X] & B31[X])
trait A32[X: Any val] is D31[X]
trait B32[X: Any val] is D31[X]
trait D32[X: Any val] is (A32[X] & B32[X])
trait A33[X: Any val] is D32[X]
trait B33[X: Any val] is D32[X]
trait D33[X: Any val] is (A33[X] & B33[X])
trait A34[X: Any val] is D33[X]
trait B34[X: Any val] is D33[X]
trait D34[X: Any val] is (A34[X] & B34[X])
trait A35[X: Any val] is D34[X]
trait B35[X: Any val] is D34[X]
trait D35[X: Any val] is (A35[X] & B35[X])
trait A36[X: Any val] is D35[X]
trait B36[X: Any val] is D35[X]
trait D36[X: Any val] is (A36[X] & B36[X])
trait A37[X: Any val] is D36[X]
trait B37[X: Any val] is D36[X]
trait D37[X: Any val] is (A37[X] & B37[X])
trait A38[X: Any val] is D37[X]
trait B38[X: Any val] is D37[X]
trait D38[X: Any val] is (A38[X] & B38[X])
trait A39[X: Any val] is D38[X]
trait B39[X: Any val] is D38[X]
trait D39[X: Any val] is (A39[X] & B39[X])
trait A40[X: Any val] is D39[X]
trait B40[X: Any val] is D39[X]
trait D40[X: Any val] is (A40[X] & B40[X])
trait A41[X: Any val] is D40[X]
trait B41[X: Any val] is D40[X]
trait D41[X: Any val] is (A41[X] & B41[X])
trait A42[X: Any val] is D41[X]
trait B42[X: Any val] is D41[X]
trait D42[X: Any val] is (A42[X] & B42[X])
trait A43[X: Any val] is D42[X]
trait B43[X: Any val] is D42[X]
trait D43[X: Any val] is (A43[X] & B43[X])
trait A44[X: Any val] is D43[X]
trait B44[X: Any val] is D43[X]
trait D44[X: Any val] is (A44[X] & B44[X])

trait T[X: Any val]
  fun m0(): U8 => 0
  fun m1(): U8 => 1
  fun m2(): U8 => 2
  fun m3(): U8 => 3
  fun m4(): U8 => 4
  fun m5(): U8 => 5
  fun m6(): U8 => 6
  fun m7(): U8 => 7
  fun m8(): U8 => 8
  fun m9(): U8 => 9
  fun m10(): U8 => 10
  fun m11(): U8 => 11
  fun m12(): U8 => 12
  fun m13(): U8 => 13
  fun m14(): U8 => 14
  fun m15(): U8 => 15
  fun m16(): U8 => 16
  fun m17(): U8 => 17
  fun m18(): U8 => 18
  fun m19(): U8 => 19

class C is (D44[U8] & T[U8])
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.m3().string())
