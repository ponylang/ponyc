#include "export-method-with-forwarding-methods_export.h"

uint64_t call_result_n(uint8_t x) { return Results_n(x); }
uint64_t call_result_get(uint8_t x) { return Results_get(x); }
uint64_t call_result_apply(uint8_t x) { return Results_apply(x); }
uint64_t call_result_f(uint8_t x) { return Results_f(x); }
uint64_t call_result_size(uint8_t x) { return Results_size(x); }
uint64_t call_result_value(uint8_t x) { return Results_value(x); }

uint64_t call_partial_n(uint8_t x) { return NotPartial_n(x); }
uint64_t call_partial_get(uint8_t x) { return NotPartial_get(x); }
uint64_t call_partial_apply(uint8_t x) { return NotPartial_apply(x); }
uint64_t call_partial_f(uint8_t x) { return NotPartial_f(x); }
uint64_t call_partial_size(uint8_t x) { return NotPartial_size(x); }
uint64_t call_partial_value(uint8_t x) { return NotPartial_value(x); }

uint64_t call_member_n(uint8_t x) { return Member_n(x); }
uint64_t call_member_get(uint8_t x) { return Member_get(x); }
uint64_t call_member_apply(uint8_t x) { return Member_apply(x); }
uint64_t call_member_f(uint8_t x) { return Member_f(x); }
uint64_t call_member_size(uint8_t x) { return Member_size(x); }
uint64_t call_member_value(uint8_t x) { return Member_value(x); }

uint64_t call_parameter_n(void* x) { return Parameters_n(x); }
uint64_t call_parameter_get(void* x) { return Parameters_get(x); }
uint64_t call_parameter_apply(void* x) { return Parameters_apply(x); }
uint64_t call_parameter_f(void* x) { return Parameters_f(x); }
uint64_t call_parameter_size(void* x) { return Parameters_size(x); }
uint64_t call_parameter_value(void* x) { return Parameters_value(x); }
