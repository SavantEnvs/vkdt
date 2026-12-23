// vkdt's rc config file (~/.config/vkdt/vkdt.rc, "key:value" lines) reader: src/db/rc.c.
// The input bytes go to a scratch file and through dt_rc_read(), then the keys the parser stored
// are read back with the typed getters, as the application does.
#include "db/rc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  const char *tmpdir = getenv("TMPDIR");
  char path[4096];
  snprintf(path, sizeof(path), "%s/fuzz-vkdt-rc-XXXXXX", tmpdir ? tmpdir : "/tmp");
  int fd = mkstemp(path);
  if(fd < 0) return 0;
  size_t done = 0;
  while(done < size)
  {
    ssize_t w = write(fd, data + done, size - done);
    if(w <= 0) break;
    done += w;
  }
  close(fd);

  dt_rc_t rc;
  dt_rc_init(&rc);
  dt_rc_read(&rc, path);
  (void)dt_rc_get(&rc, "gui/theme", "default");
  (void)dt_rc_get_int(&rc, "gui/fontsize", 0);
  (void)dt_rc_get_float(&rc, "gui/scale", 1.0f);
  dt_rc_cleanup(&rc);
  unlink(path);
  return 0;
}
