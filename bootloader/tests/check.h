#include <stdio.h>
#include <string.h>
static int g_run, g_fail;
#define CHECK(c)                                                                                                       \
  do                                                                                                                   \
  {                                                                                                                    \
    g_run++;                                                                                                           \
    if (!(c))                                                                                                          \
    {                                                                                                                  \
      g_fail++;                                                                                                        \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                                                            \
    }                                                                                                                  \
  } while (0)
#define DONE() (printf("%d checks, %d failed\n", g_run, g_fail), g_fail ? 1 : 0)