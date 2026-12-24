#include "export.h"
#include "p_geo_export.h"

int64_t report(void* tally, void* square)
{
  int64_t area = p_geo_Square_area(square);
  Tally_add(tally, area);
  Tally_add(tally, 17);
  return area;
}
