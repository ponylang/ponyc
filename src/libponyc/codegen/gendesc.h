#ifndef CODEGEN_GENDESC_H
#define CODEGEN_GENDESC_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

// The index of each field of a type descriptor, in the order of _pony_type_t in
// pony.h.
#define DESC_ID 0
#define DESC_SIZE 1
#define DESC_FIELD_COUNT 2
#define DESC_FIELD_OFFSET 3
#define DESC_INSTANCE 4
#define DESC_NAME 5
#define DESC_GET_BEHAVIOR_NAME 6
#define DESC_TRACE 7
#define DESC_DISPATCH 8
#define DESC_FINALISE 9
#define DESC_EVENT_NOTIFY 10
#define DESC_MIGHT_REFERENCE_ACTOR 11
#define DESC_EMBED_FLAGS 12
#define DESC_TRAITS 13
#define DESC_FIELDS 14
#define DESC_VTABLE 15

#define DESC_LENGTH 16

void gendesc_basetype(compile_t* c, LLVMTypeRef desc_type);

void gendesc_type(compile_t* c, reach_type_t* t);

void gendesc_init(compile_t* c, reach_type_t* t);

LLVMValueRef gendesc_fetch(compile_t* c, LLVMValueRef object);

LLVMValueRef gendesc_typeid(compile_t* c, LLVMValueRef desc);

LLVMValueRef gendesc_instance(compile_t* c, LLVMValueRef desc);

/**
 * Return a test of whether desc is the descriptor of a tuple with an element
 * the GC traces (PONY_TUPLE_HAS_TRACED_ELEMENT).
 */
LLVMValueRef gendesc_has_traced_element(compile_t* c, LLVMValueRef desc);

LLVMValueRef gendesc_dispatch(compile_t* c, LLVMValueRef desc);

LLVMValueRef gendesc_vtable(compile_t* c, LLVMValueRef desc, size_t colour);

LLVMValueRef gendesc_ptr_to_fields(compile_t* c, LLVMValueRef object,
  LLVMValueRef desc);

LLVMValueRef gendesc_fieldcount(compile_t* c, LLVMValueRef desc);

LLVMValueRef gendesc_fieldinfo(compile_t* c, LLVMValueRef desc, size_t index);

// The field list of a tuple's descriptor; NULL for any other descriptor.
LLVMValueRef gendesc_fieldlist(compile_t* c, LLVMValueRef desc);

// The field info at a run-time index in a field list.
LLVMValueRef gendesc_fieldinfo_at(compile_t* c, LLVMValueRef fields,
  LLVMValueRef index);

LLVMValueRef gendesc_fieldptr(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef field_info);

LLVMValueRef gendesc_fieldload(compile_t* c, LLVMValueRef ptr,
  LLVMValueRef field_info);

LLVMValueRef gendesc_fielddesc(compile_t* c, LLVMValueRef field_info);

/**
 * Return the DESC_SIZE field from the descriptor (the size of an allocated
 * object of the type, as an i32; see alloc_size in gentype.h).
 */
LLVMValueRef gendesc_size(compile_t* c, LLVMValueRef desc);

/**
 * Return the DESC_FIELD_OFFSET field from the descriptor (the byte offset
 * from the start of the object to the first data field, as an i32).  For
 * boxable numeric types this is the offset to the primitive value; for tuples
 * it is the offset to the first tuple element.
 */
LLVMValueRef gendesc_fieldoffset(compile_t* c, LLVMValueRef desc);

/**
 * Return a test of whether desc is the descriptor of the nominal type `type`
 * or of a type that provides it, ignoring capabilities. When `type` is a
 * struct, see gendesc_isstruct for where desc can come from.
 */
LLVMValueRef gendesc_isnominal(compile_t* c, LLVMValueRef desc, ast_t* type);

LLVMValueRef gendesc_istrait(compile_t* c, LLVMValueRef desc, ast_t* type);

LLVMValueRef gendesc_isentity(compile_t* c, LLVMValueRef desc, ast_t* type);

/** Whether desc is the descriptor of the struct type `type` or of one that is
 * the same nominal type. A struct doesn't point to its descriptor, but the
 * descriptor of a tuple with a struct in it does. False for the descriptor of
 * an object, and if the program has no such struct. When the compiler can't
 * decide whether another struct is the same type, it reports an error.
 */
LLVMValueRef gendesc_isstruct(compile_t* c, LLVMValueRef desc, ast_t* type);

/**
 * Return a test of whether desc is the descriptor of a tuple type that has
 * `cardinality` elements and a bare type at element `index`, or NULL if no
 * such tuple type is reachable. A bare element holds a function address. Its
 * field descriptor is NULL for a bare lambda type, as for an interface, and a
 * primitive's descriptor for the type of a bare lambda literal. So the field
 * descriptor does not separate a bare element from an object.
 */
LLVMValueRef gendesc_tuple_field_is_bare(compile_t* c, LLVMValueRef desc,
  size_t cardinality, size_t index);

/**
 * Return a test of whether desc is the descriptor of a tuple type that has
 * `cardinality` elements, and that has the bare type `type` or a subtype of it
 * at element `index`. The test is a constant false if no reachable tuple type
 * is like that. If the compiler can't decide whether a tuple type has such an
 * element, that tuple type doesn't pass the test.
 */
LLVMValueRef gendesc_tuple_field_has_bare_type(compile_t* c, LLVMValueRef desc,
  size_t cardinality, size_t index, ast_t* type);

PONY_EXTERN_C_END

#endif
