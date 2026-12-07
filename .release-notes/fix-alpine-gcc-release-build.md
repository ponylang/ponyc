## Fix building ponyc with GCC on Alpine Linux

A release build of ponyc with GCC failed on Alpine Linux with a `-Werror=nonnull` error in `src/libponyc/ast/lexer.c`. The build now succeeds.
