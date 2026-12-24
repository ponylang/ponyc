#include "export.h"

uint8_t call_direct(void)
{
  return BoxPrimitive_direct();
}

uint8_t call_inherited(void)
{
  return BoxPrimitive_inherited();
}

uint8_t call_alias(void)
{
  return BoxAlias_direct();
}

uint8_t call_val(void)
{
  return BoxPrimitive_as_val();
}

uint8_t call_tag(void)
{
  return BoxPrimitive_as_tag();
}

uint8_t call_class(void* receiver)
{
  return BoxClass_direct(receiver);
}

uint64_t call_specialization(void)
{
  // This doesn't compile with the result of the default method, a void*.
  uint64_t (*select)(void) = GuardVal_select;
  return select();
}

uint64_t call_class_specialization(void* receiver)
{
  uint64_t (*select)(void*) = ClassBox_select;
  return select(receiver);
}

uint64_t call_struct_specialization(void* receiver)
{
  uint64_t (*select)(void*) = StructBox_select;
  return select(receiver);
}

uint64_t call_actor_specialization(void* receiver)
{
  uint64_t (*select)(void*) = Main_select;
  return select(receiver);
}
