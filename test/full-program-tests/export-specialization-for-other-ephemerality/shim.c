#include "export.h"

uint64_t call_same_specialization(void)
{
  return Exported_same_specialization();
}

uint64_t call_same_types(void)
{
  return Exported_same_types();
}

uint64_t call_equivalent(void)
{
  // The method doesn't use its argument.
  return ExportedUnion_number(0);
}

void call_nothing(void)
{
  ExportedNothing_nothing();
}
