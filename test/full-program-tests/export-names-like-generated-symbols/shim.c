#include "Array__export.h"
#include "P__export.h"
#include "Prim__export.h"
#include "R_box_go_export.h"
#include "Q__export.h"
#include "__pony_thunk_export.h"

typedef struct { int64_t a, b; } pair_t;

int64_t Lib_by_value(pair_t p) { return (p.a * 10) + p.b; }

// The number of the first call that ran something else, or 0.
int32_t wrong_call(void)
{
  if(R_box_go_Num_f_ww(5) != 6) return 1;
  if(P__X_val_box_go_ww(5) != 6) return 2;
  if(P__X_val_Alloc(5) != 6) return 3;
  if(P__X_val_Trace(5) != 6) return 4;
  if(P__X_val_Desc(5) != 6) return 5;
  if(P__X_val_Traits(5) != 6) return 6;
  if(Prim__W_val_Inst(5) != 6) return 7;
  if(Q__Z_val_Dispatch(5) != 6) return 8;
  if(Q__Z_val_GetBehaviourName(5) != 6) return 9;
  if(Array__Y_val_Trace(5) != 6) return 10;
  if(__pony_thunk_Lib_by_value(5) != 6) return 11;

  return 0;
}
