#include <stdint.h>

#define STRING2(x) #x
#define STRING(x) STRING2(x)

// A label is the whole symbol, and on macOS that starts with an underscore.
int32_t Lib_label(void) __asm__(STRING(__USER_LABEL_PREFIX__) "other_label");

#ifdef __APPLE__
#pragma redefine_extname Lib_pragma _other_pragma
#pragma redefine_extname Lib_static_pragma _own_static_pragma
#else
#pragma redefine_extname Lib_pragma other_pragma
#pragma redefine_extname Lib_static_pragma own_static_pragma
#endif
int32_t Lib_pragma(void);

int32_t Lib_static_label(void)
  __asm__(STRING(__USER_LABEL_PREFIX__) "own_static_label");

// Clang doesn't count the label or the pragma as a use of these.
__attribute__((used)) static int32_t own_static_label(void) { return 50; }
__attribute__((used)) static int32_t own_static_pragma(void) { return 60; }

int32_t Lib_plain(void);

inline int32_t Lib_inline_declaration(void);

#include "export.h"

int32_t Lib_plain(void);

int32_t plain(void) { return Lib_plain(); }
int32_t label(void) { return Lib_label(); }
int32_t pragma(void) { return Lib_pragma(); }
int32_t inline_declaration(void) { return Lib_inline_declaration(); }
int32_t static_label(void) { return Lib_static_label(); }
int32_t static_pragma(void) { return Lib_static_pragma(); }
