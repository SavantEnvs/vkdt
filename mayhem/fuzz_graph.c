// vkdt's graph config (.cfg, "module:/connect:/param:/keyframe:" lines) reader: dt_graph_read_config_ascii()
// in src/pipe/graph-io.c, the code that loads every edit history, preset and example graph.
// The input bytes go to a scratch file that is read through the real entry point. The module classes
// (parameter and connector descriptions) are loaded by the real dt_pipe_global_init() from the "modules"
// directory next to this executable (build.sh links it to src/pipe/modules); the module plugins (.so, which
// would need a GPU) are not loaded, so only their init() callbacks are skipped. dt_graph_init() creates
// Vulkan objects, so the graph is set up here with just the host side buffers it allocates.
#include "pipe/graph.h"
#include "pipe/graph-io.h"
#include "pipe/global.h"
#include "modules/api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// reads the config file at `path` into a fresh graph; if `report` is set, prints what it produced
static void run_graph(const char *path, int report)
{
  // the host side of dt_graph_init():
  dt_graph_t *g = (dt_graph_t *)calloc(1, sizeof(*g));
  g->frame_cnt = 1;
  g->max_modules = 100;
  g->module = (dt_module_t *)calloc(sizeof(dt_module_t), g->max_modules);
  g->max_nodes = 4000;
  g->node = (dt_node_t *)calloc(sizeof(dt_node_t), g->max_nodes);
  g->params_max = 16u << 20;
  g->params_pool = (uint8_t *)calloc(sizeof(uint8_t), g->params_max);
  g->conn_image_max = 30 * 2 * 2000;
  g->conn_image_pool = (dt_connector_image_t *)calloc(sizeof(dt_connector_image_t), g->conn_image_max);

  int err = dt_graph_read_config_ascii(g, path);
  if(report)
  {
    int wd = -1;
    if(g->num_modules && g->module[0].so)
    {
      int p = dt_module_get_param(g->module[0].so, dt_token("wd"));
      if(p >= 0) wd = dt_module_param_int(g->module, p)[0];
    }
    printf("RESULT err=%d modules=%d frames=%d wd=%d\n", err, (int)g->num_modules, (int)g->frame_cnt, wd);
  }
  (void)err;

  for(uint32_t m = 0; m < g->num_modules; m++) free(g->module[m].keyframe);
  free(g->conn_image_pool);
  free(g->params_pool);
  free(g->node);
  free(g->module);
  free(g);
}

// stage the bytes in a scratch file (the reader opens its input by file name), run, clean up
static void run_bytes(const uint8_t *data, size_t size)
{
  const char *tmpdir = getenv("TMPDIR");
  char path[4096];
  snprintf(path, sizeof(path), "%s/fuzz-vkdt-graph-XXXXXX", tmpdir ? tmpdir : "/tmp");
  int fd = mkstemp(path);
  if(fd < 0) return;
  size_t done = 0;
  while(done < size)
  {
    ssize_t w = write(fd, data + done, size - done);
    if(w <= 0) break;
    done += w;
  }
  close(fd);
  run_graph(path, 0);
  unlink(path);
}

#ifdef SELFTEST
int main(int argc, char **argv)
{
  char abs[4096];
  if(argc < 2 || !realpath(argv[1], abs) || dt_pipe_global_init(1)) return 2;
  run_graph(abs, 1);
  return 0;
}
#else
int LLVMFuzzerInitialize(int *argc, char ***argv)
{
  return dt_pipe_global_init(1);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  run_bytes(data, size);
  return 0;
}
#endif
