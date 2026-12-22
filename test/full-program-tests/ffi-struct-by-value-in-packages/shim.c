struct point { double x; double y; };

double point_sum(struct point p) { return p.x + p.y; }

struct point point_make(double x, double y)
{
  struct point p = {x, y};
  return p;
}

double area(struct point p) { return p.x * p.y; }
