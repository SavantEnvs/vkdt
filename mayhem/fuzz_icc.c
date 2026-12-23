// vkdt's tools/read-icc (src/tools/read-icc/main.c), run in-process: the tool's own main() is #included
// and called with the path of a scratch file holding the input, so the ICC parsing code is the real one.
//
// Why not a file-input target: main() reads the whole file into malloc(size) and then calls
// memcmp(buf+i, tag, 4) for every i < size, a 3 byte heap over-read at the end of the buffer on EVERY
// input, valid profiles included, so ASan halts on the very first input and the parser is never exercised
// (the target reported that one defect only). That loop bound is an upstream bug that can not be fixed
// additively, so here the tool's buffer is allocated 8 bytes larger (the macro below; the bytes are zero
// from calloc), which makes the sentinel over-read harmless while every other out-of-bounds access,
// e.g. the attacker-controlled `buf + tag.offset` reads, is still caught. The tool ends in exit(0);
// as the macro it becomes a return from main().
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#define main icc_main
#define malloc(n) calloc(1, (size_t)(n) + 8)
#define exit(c) return (c)
#include "tools/read-icc/main.c"
#undef main
#undef malloc
#undef exit

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
  // the tool writes display.profile into its working directory
  const char *tmpdir = getenv("TMPDIR");
  if(chdir(tmpdir ? tmpdir : "/tmp")) return 1;
  return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  const char *tmpdir = getenv("TMPDIR");
  char path[4096];
  snprintf(path, sizeof(path), "%s/fuzz-vkdt-icc-XXXXXX", tmpdir ? tmpdir : "/tmp");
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
  char *argv[] = {"read-icc", path, 0};
  icc_main(2, argv);
  unlink(path);
  return 0;
}
