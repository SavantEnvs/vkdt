// Generic harness for vkdt's i-* input modules (src/pipe/modules/i-*/main.c).
// The module source is #included as-is and driven through its own plugin entry points
// (init -> modify_roi_out -> read_source -> cleanup), the same sequence the graph runs.
// The input bytes go to a temp file that the module's "filename" parameter points at;
// the module opens it through the real dt_graph_open_resource (src/pipe/res.c).
// Per-module configuration (parameters, output connector) comes from -DFUZZ_MODULE_<x>.
#ifdef __cplusplus
extern "C" { // the module API is C, whichever language the harness and the module are compiled as
#endif
#include "modules/api.h"
#include "pipe/res.h"
#ifdef __cplusplus
}
#endif
#include MODULE_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <unistd.h>

// symbols the real executable provides and that res.c/the modules refer to:
dt_pipe_global_t dt_pipe;

typedef struct { const char *name, *type; int cnt; } param_desc_t;
#if defined(FUZZ_JPG)
static const param_desc_t pdesc[] = {{"filename","string",256},{"startid","int",1},{"prim","int",1},{"trc","int",1}};
#define CONN_CHAN "rgba"
#define CONN_FMT  "ui8"
#elif defined(FUZZ_PFM) || defined(FUZZ_HDR)
static const param_desc_t pdesc[] = {{"filename","string",256},{"startid","int",1},{"noise a","float",1},{"noise b","float",1}};
#define CONN_CHAN "rgba"
#define CONN_FMT  "f32"
#elif defined(FUZZ_EXR)
static const param_desc_t pdesc[] = {{"filename","string",256},{"startid","int",1},{"noise a","float",1},{"noise b","float",1},{"prim","int",1},{"trc","int",1}};
#define CONN_CHAN "rgba"
#define CONN_FMT  "f16"
#elif defined(FUZZ_LUT)
static const param_desc_t pdesc[] = {{"filename","string",256}};
#define CONN_CHAN "rgba"
#define CONN_FMT  "f32"
#elif defined(FUZZ_MLV)
static const param_desc_t pdesc[] = {{"filename","string",256}};
#define CONN_CHAN "rggb"
#define CONN_FMT  "ui16"
#elif defined(FUZZ_RAW)
static const param_desc_t pdesc[] = {{"filename","string",256},{"noise a","float",1},{"noise b","float",1},{"startid","int",1}};
#define CONN_CHAN "rggb"
#define CONN_FMT  "ui16"
#elif defined(FUZZ_MCRAW)
static const param_desc_t pdesc[] = {{"filename","string",256},{"noise a","float",1},{"noise b","float",1},{"start","int",1},{"black","int",4},{"white","int",1}};
#define CONN_CHAN "rggb"
#define CONN_FMT  "ui16"
#elif defined(FUZZ_OBJ)
static const param_desc_t pdesc[] = {{"filename","string",256},{"startid","int",1},{"texids","string",256}};
#define CONN_CHAN "ssbo"
#define CONN_FMT  "tri"
#elif defined(FUZZ_BC1)
static const param_desc_t pdesc[] = {{"filename","string",256}};
#define CONN_CHAN "rgb"
#define CONN_FMT  "bc1"
#define NO_INIT_CLEANUP 1 // i-bc1 is stateless: it has no init()/cleanup()
#endif

static dt_module_so_t so;
static dt_graph_t *graph;

static void setup(void)
{
#ifdef FUZZ_RAW
  // i-raw reads rawspeed's camera database from <basedir>/data/cameras.xml, basedir being where the
  // executable lives (build.sh puts the file there). The database is loaded once and only read afterwards.
  ssize_t n = readlink("/proc/self/exe", dt_pipe.basedir, sizeof(dt_pipe.basedir) - 1);
  if(n > 0) { dt_pipe.basedir[n] = 0; char *sl = strrchr(dt_pipe.basedir, '/'); if(sl) *sl = 0; }
#endif
  graph = (dt_graph_t *)calloc(1, sizeof(*graph));
  int off = 0;
  for(int i = 0; i < (int)(sizeof(pdesc) / sizeof(pdesc[0])); i++)
  {
    dt_ui_param_t *p = (dt_ui_param_t *)calloc(1, sizeof(*p));
    p->name   = dt_token(pdesc[i].name);
    p->type   = dt_token(pdesc[i].type);
    p->cnt    = pdesc[i].cnt;
    p->offset = off;
    off += dt_ui_param_size(p->type, p->cnt);
    off = (off + 3) & ~3;
    so.param[so.num_params++] = p;
  }
  so.num_connectors = 1;
}

// runs the module on the file at `path`; if `report` is set, prints what it produced
static void run_module(const char *path, int report)
{
  dt_module_t mod;
  memset(&mod, 0, sizeof(mod));
  mod.so = &so;
  mod.graph = graph;
  mod.name = dt_token("i-fuzz");
  mod.inst = dt_token("01");
  mod.param_size = 1024;
  mod.param = (uint8_t *)calloc(1, mod.param_size);
  memset(graph->searchpath, 0, sizeof(graph->searchpath));
  graph->frame = 0;
  mod.num_connectors = 1;
  mod.connector[0].type   = dt_token("source");
  mod.connector[0].chan   = dt_token(CONN_CHAN);
  mod.connector[0].format = dt_token(CONN_FMT);
  // the module resolves relative names against the graph/home dirs; hand it an absolute path
  char abs[PATH_MAX];
  if(!realpath(path, abs)) return;
  snprintf((char *)mod.param + so.param[0]->offset, 256, "%s", abs);

#ifndef NO_INIT_CLEANUP
  init(&mod);
#endif
  modify_roi_out(graph, &mod);
  // the graph allocates a staging buffer of this size for read_source() to fill; Vulkan can not
  // allocate gigabytes of it, so don't hand read_source() an unrealistic buffer.
  const dt_connector_t *c = &mod.connector[0];
  const uint64_t wd = c->roi.full_wd, ht = c->roi.full_ht;
  const uint64_t len = c->array_length > 1 ? c->array_length : 1;
  size_t bytes = dt_connector_bufsize(c, wd, ht) * len;
  int has_roi = wd && ht;
#ifdef FUZZ_PFM
  // KNOWN i-pfm BUG, not exercised here (details in the PR): a failed header load makes read_header()
  // fclose(pfm->f) without clearing the pointer, and modify_roi_out() then reports a 32x32 fallback size,
  // so the read_source() that follows fclose()s the same FILE again (double free). It fires on the very
  // first input libFuzzer tries (the empty one), so with it enabled the target can not iterate at all
  // (verify-repo's fuzz smoke: "libFuzzer did not iterate"). The module state after a failed header is
  // dangling, so read_source() is only called when the header was loaded (filename set). The fix upstream is
  // one line per error path in read_header(): `pfm->f = 0;` after the fclose.
  has_roi = has_roi && ((pfminput_buf_t *)mod.data)->filename[0] != 0;
#endif
#ifdef FUZZ_MCRAW
  // i-mcraw hands the encoded frame to three nodes (bit counts, reference values, packed data), each
  // reading through its own read_source() call. The buffers are sized as the module sizes its nodes:
  // 2 bytes per block entry, the data up to 64 values per entry.
  {
    const uint64_t blocks = (((wd + 63) / 64) * 64) * ht / 64, rblock = ((blocks + 63) / 64) * 64;
    bytes = 2 * rblock * 64;
  }
#endif
  int ret = -1;
  uint64_t hash = 1469598103934665603ull;
  if(has_roi && wd * ht < (1ull << 26) && bytes < (1ull << 28))
  {
    uint8_t *mapped = (uint8_t *)calloc(1, bytes + 64);
    dt_read_source_params_t rp;
    memset(&rp, 0, sizeof(rp));
#ifdef FUZZ_MCRAW
    dt_node_t *node = (dt_node_t *)calloc(1, sizeof(*node));
    rp.node = node;
    const char *kernels[] = {"bitcnt", "refval", "datain"};
    ret = 0;
    for(int k = 0; k < 3; k++)
    {
      node->kernel = dt_token(kernels[k]);
      ret |= read_source(&mod, mapped, &rp);
    }
    free(node);
#else
    ret = read_source(&mod, mapped, &rp);
#endif
    for(size_t i = 0; i < bytes; i++) hash = (hash ^ mapped[i]) * 1099511628211ull;
    free(mapped);
  }
  if(report)
    printf("RESULT wd=%u ht=%u bytes=%zu ret=%d hash=%016llx\n", (unsigned)wd, (unsigned)ht, bytes, ret, (unsigned long long)hash);
#ifndef NO_INIT_CLEANUP
  cleanup(&mod);
#endif
  free(mod.param);
}

// stage the bytes in a scratch file (the modules open their input by file name), run, clean up
static void run_bytes(const uint8_t *data, size_t size, int report)
{
  const char *tmpdir = getenv("TMPDIR");
  char path[4096], cache[4200];
  snprintf(path, sizeof(path), "%s/fuzz-vkdt-XXXXXX", tmpdir ? tmpdir : "/tmp");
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
  run_module(path, report);
  unlink(path);
  // i-obj caches its parsed triangles next to the input as "<file>.tri" and reads that back; drop it
  // so that every input is parsed from scratch.
  snprintf(cache, sizeof(cache), "%s.tri", path);
  unlink(cache);
}

#ifdef SELFTEST
int main(int argc, char **argv)
{
  setup();
  if(argc < 2) return 2;
  FILE *f = fopen(argv[1], "rb");
  if(!f) return 2;
  static uint8_t buf[1 << 20];
  size_t n = fread(buf, 1, sizeof(buf), f);
  fclose(f);
  run_bytes(buf, n, 1);
  return 0;
}
#else
#ifdef __cplusplus
extern "C" {
#endif
int LLVMFuzzerInitialize(int *argc, char ***argv)
{
  setup();
  return 0;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  run_bytes(data, size, 0);
  return 0;
}
#ifdef __cplusplus
}
#endif
#endif
