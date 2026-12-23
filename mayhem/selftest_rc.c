// known-answer test for src/db/rc.c: reads an rc file and prints the values it stored.
#include "db/rc.h"
#include <stdio.h>

int main(int argc, char **argv)
{
  if(argc < 2) return 2;
  dt_rc_t rc;
  dt_rc_init(&rc);
  int err = dt_rc_read(&rc, argv[1]);
  printf("RESULT err=%d theme=%s fontsize=%d scale=%.2f lastdir=%s missing=%d\n", err,
      dt_rc_get(&rc, "gui/theme", "?"), dt_rc_get_int(&rc, "gui/fontsize", -1),
      dt_rc_get_float(&rc, "gui/scale", -1.0f), dt_rc_get(&rc, "gui/last_dir", "?"),
      dt_rc_get_int(&rc, "gui/nothing", -7));
  dt_rc_cleanup(&rc);
  return 0;
}
