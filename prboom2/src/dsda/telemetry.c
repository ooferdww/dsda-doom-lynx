//
// ooferdww 2026
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//	DSDA demo telemetry
//
#include "dsda/telemetry.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doomstat.h"
#include "d_player.h"
#include "g_game.h"
#include "i_glob.h"
#include "lprintf.h"
#include "m_file.h"
#include "m_random.h"
#include "p_mobj.h"

#include "dsda/args.h"
#include "dsda/exdemo.h"
#include "dsda/mapinfo.h"
#include "dsda/utility.h"

typedef struct {
  dboolean active;
  char *out_dir;
  char **demo_paths;
  size_t demo_count;
  size_t demo_cap;
  size_t current_index;

  FILE *fp;
  char *buf;
  size_t buf_len;
  size_t buf_cap;

  dboolean has_tic_start_pos;
  fixed_t start_x;
  fixed_t start_y;
} telemetry_state_t;

static telemetry_state_t g_tel = { 0 };

static char *tel_strdup(const char *s) {
  size_t len;
  char *copy;

  if (!s) {
    return NULL;
  }
  len = strlen(s);
  copy = (char *)malloc(len + 1);
  if (!copy) {
    return NULL;
  }
  memcpy(copy, s, len + 1);
  return copy;
}

static dboolean tel_push_demo(const char *path) {
  char *copy;

  if (!path) {
    return false;
  }
  if (g_tel.demo_count == g_tel.demo_cap) {
    size_t new_cap = g_tel.demo_cap == 0 ? 16 : g_tel.demo_cap * 2;
    char **grown;

    if (new_cap < g_tel.demo_cap || new_cap > SIZE_MAX / sizeof(char *)) {
      return false;
    }
    grown = (char **)realloc(g_tel.demo_paths, new_cap * sizeof(char *));
    if (!grown) {
      return false;
    }
    g_tel.demo_paths = grown;
    g_tel.demo_cap = new_cap;
  }
  copy = tel_strdup(path);
  if (!copy) {
    return false;
  }
  g_tel.demo_paths[g_tel.demo_count++] = copy;
  return true;
}

static void tel_flush_buffer(void) {
  if (g_tel.fp && g_tel.buf && g_tel.buf_len > 0) {
    fwrite(g_tel.buf, 1, g_tel.buf_len, g_tel.fp);
    g_tel.buf_len = 0;
  }
}

static void tel_append_row(const char *row) {
  size_t len;
  size_t needed;

  if (!g_tel.fp || !row) {
    return;
  }
  len = strlen(row);
  if (len == 0) {
    return;
  }
  if (len > SIZE_MAX - g_tel.buf_len - 1) {
    tel_flush_buffer();
    fputs(row, g_tel.fp);
    return;
  }
  needed = g_tel.buf_len + len + 1;
  if (needed > g_tel.buf_cap) {
    size_t new_cap = g_tel.buf_cap == 0 ? 16384 : g_tel.buf_cap;
    char *grown;

    while (new_cap < needed) {
      if (new_cap > SIZE_MAX / 2) {
        tel_flush_buffer();
        fputs(row, g_tel.fp);
        return;
      }
      new_cap *= 2;
    }
    grown = (char *)realloc(g_tel.buf, new_cap);
    if (!grown) {
      tel_flush_buffer();
      fputs(row, g_tel.fp);
      return;
    }
    g_tel.buf = grown;
    g_tel.buf_cap = new_cap;
  }
  memcpy(g_tel.buf + g_tel.buf_len, row, len);
  g_tel.buf_len += len;
  g_tel.buf[g_tel.buf_len] = '\0';
}

static char *tel_build_csv_path(const char *demo_path) {
  const char *base = dsda_BaseName(demo_path);
  size_t base_len = strlen(base);
  size_t dir_len = strlen(g_tel.out_dir);
  dboolean has_sep;
  size_t total;
  char *out;

  // strip trailing ".lmp" if present
  if (base_len > 4 && !strcasecmp(base + base_len - 4, ".lmp")) {
    base_len -= 4;
  }

  has_sep = (dir_len > 0 && (g_tel.out_dir[dir_len - 1] == '/' || g_tel.out_dir[dir_len - 1] == '\\'));
  total = dir_len + (has_sep ? 0 : 1) + base_len + 4 + 1; // + ".csv\0"

  out = (char *)malloc(total);
  if (!out) {
    return NULL;
  }
  snprintf(
    out,
    total,
    "%s%s%.*s.csv",
    g_tel.out_dir,
    has_sep ? "" : "/",
    (int)base_len,
    base
  );
  return out;
}

void dsda_TelemetryInit(void) {
  dsda_arg_t *in_arg = dsda_Arg(dsda_arg_telemetry_in);
  dsda_arg_t *out_arg;
  const char *in_dir;
  const char *out_dir;
  glob_t *glob;

  if (!in_arg || !in_arg->found || !in_arg->value.v_string) {
    return;
  }

  in_dir = in_arg->value.v_string;
  out_arg = dsda_Arg(dsda_arg_telemetry_out);
  out_dir = (out_arg && out_arg->found && out_arg->value.v_string)
    ? out_arg->value.v_string
    : in_dir;

  g_tel.out_dir = tel_strdup(out_dir);
  if (!g_tel.out_dir) {
    return;
  }

  M_MakeDir(g_tel.out_dir, false);

  glob = I_StartMultiGlob(in_dir, GLOB_FLAG_NOCASE | GLOB_FLAG_SORTED, "*.lmp", NULL);
  if (glob) {
    for (;;) {
      const char *filename = I_NextGlob(glob);
      if (!filename) {
        break;
      }
      if (!tel_push_demo(filename)) {
        lprintf(LO_WARN, "Telemetry: failed to queue %s\n", filename);
        break;
      }
    }
    I_EndGlob(glob);
  }

  if (g_tel.demo_count == 0) {
    lprintf(LO_WARN, "Telemetry: no .lmp files found in %s\n", in_dir);
    dsda_TelemetryShutdown();
    return;
  }

  g_tel.active = true;
  g_tel.current_index = 0;
  lprintf(LO_INFO, "Telemetry: queued %lu demo(s) from %s -> %s\n",
          (unsigned long)g_tel.demo_count, in_dir, g_tel.out_dir);
}

dboolean dsda_TelemetryActive(void) {
  return g_tel.active;
}

dboolean dsda_TelemetryStartNextDemo(void) {
  const char *demo_path;
  char *csv_path;

  if (!g_tel.active) {
    return false;
  }

  dsda_TelemetryFinishCurrentDemo();

  if (g_tel.current_index >= g_tel.demo_count) {
    return false;
  }

  demo_path = g_tel.demo_paths[g_tel.current_index++];
  csv_path = tel_build_csv_path(demo_path);
  if (!csv_path) {
    return false;
  }

  g_tel.fp = fopen(csv_path, "w");
  if (!g_tel.fp) {
    lprintf(LO_WARN, "Telemetry: failed to open %s for writing\n", csv_path);
    free(csv_path);
    return false;
  }

  lprintf(LO_INFO, "Telemetry [%lu/%lu]: %s -> %s\n",
          (unsigned long)g_tel.current_index,
          (unsigned long)g_tel.demo_count,
          demo_path,
          csv_path);
  free(csv_path);

  g_tel.buf_len = 0;
  g_tel.has_tic_start_pos = false;
  g_tel.start_x = 0;
  g_tel.start_y = 0;

  tel_append_row("gametic,leveltime,map,x,y,z,angle,momx,momy,moved_dist,health,armor,rndindex,prndindex\n");

  singletics = true;
  fastdemo = true;
  timingdemo = true;
  userdemo = true;

  dsda_LoadExDemo(demo_path);
  G_DeferedPlayDemo(demo_path);
  return true;
}

void dsda_TelemetryBeforeTic(void) {
  const mobj_t *mo;

  g_tel.has_tic_start_pos = false;

  if (!g_tel.active || !g_tel.fp || !demoplayback || gamestate != GS_LEVEL) {
    return;
  }

  mo = players[consoleplayer].mo;
  if (mo) {
    g_tel.start_x = mo->x;
    g_tel.start_y = mo->y;
    g_tel.has_tic_start_pos = true;
  }
}

void dsda_TelemetryRecordTic(int gametic, int leveltime) {
  const player_t *p;
  const mobj_t *mo;
  const char *map_name;
  fixed_t px;
  fixed_t py;
  fixed_t pz;
  unsigned int pangle;
  fixed_t pmomx;
  fixed_t pmomy;
  double moved_dist;
  char row[256];

  if (!g_tel.active || !g_tel.fp || !demoplayback || gamestate != GS_LEVEL) {
    return;
  }

  p = &players[consoleplayer];
  mo = p->mo;
  map_name = dsda_MapLumpName(gameepisode, gamemap);
  if (!map_name) {
    map_name = "UNKNOWN";
  }

  px = mo ? mo->x : 0;
  py = mo ? mo->y : 0;
  pz = mo ? mo->z : 0;
  pangle = mo ? (unsigned int)mo->angle : 0U;
  pmomx = mo ? mo->momx : 0;
  pmomy = mo ? mo->momy : 0;

  moved_dist = 0.0;
  if (mo && g_tel.has_tic_start_pos) {
    double dx = (double)(px - g_tel.start_x) / 65536.0;
    double dy = (double)(py - g_tel.start_y) / 65536.0;
    moved_dist = hypot(dx, dy);
  }
  g_tel.has_tic_start_pos = false;

  snprintf(
    row,
    sizeof(row),
    "%d,%d,%s,%d,%d,%d,%u,%d,%d,%.6f,%d,%d,%d,%d\n",
    gametic,
    leveltime,
    map_name,
    px,
    py,
    pz,
    pangle,
    pmomx,
    pmomy,
    moved_dist,
    p->health,
    p->armorpoints[0],
    rng.rndindex,
    rng.prndindex
  );

  tel_append_row(row);
}

void dsda_TelemetryFinishCurrentDemo(void) {
  if (g_tel.fp) {
    int ended_on_intermission = (gamestate == GS_INTERMISSION) ? 1 : 0;

    tel_flush_buffer();
    fprintf(
      g_tel.fp,
      "# complevel=%d,ended_on_intermission=%d,end_gamestate=%d\n",
      compatibility_level,
      ended_on_intermission,
      (int)gamestate
    );
    fclose(g_tel.fp);
    g_tel.fp = NULL;
  }
  g_tel.has_tic_start_pos = false;
}

void dsda_TelemetryShutdown(void) {
  size_t i;

  dsda_TelemetryFinishCurrentDemo();

  if (g_tel.demo_paths) {
    for (i = 0; i < g_tel.demo_count; ++i) {
      free(g_tel.demo_paths[i]);
    }
    free(g_tel.demo_paths);
    g_tel.demo_paths = NULL;
  }

  free(g_tel.buf);
  g_tel.buf = NULL;
  g_tel.buf_len = 0;
  g_tel.buf_cap = 0;

  free(g_tel.out_dir);
  g_tel.out_dir = NULL;

  g_tel.demo_count = 0;
  g_tel.demo_cap = 0;
  g_tel.current_index = 0;
  g_tel.active = false;
}