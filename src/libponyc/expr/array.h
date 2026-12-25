#ifndef EXPR_ARRAY_H
#define EXPR_ARRAY_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

ast_result_t expr_pre_array(pass_opt_t* opt, ast_t** astp);

bool expr_array(pass_opt_t* opt, ast_t** astp);

ast_t* array_literal_constructor(ast_t* seq);

// Whether `array`, an array literal, is what `.values()` is called on. That's
// the one method whose expected result type gives the literal its element type.
bool is_receiver_of_values(ast_t* array);

// The internal annotation on a TK_ARRAY in a constructor (`TK_NEW`) whose
// elements were visited early before expr_pre_array because the literal
// contains an assignment to a field of `this`.
#define EARLY_VISITED_ARRAY_ANNOTATION "ponyint_early_visited_array"

PONY_EXTERN_C_END

#endif
