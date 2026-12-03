#define _GNU_SOURCE
#include <gtk/gtk.h>
#ifdef HAVE_LAYER_SHELL
#if __has_include(<gtk4-layer-shell.h>)
#include <gtk4-layer-shell.h>
#else
#include <gtk4-layer-shell/gtk4-layer-shell.h>
#endif
#endif
#include <ctype.h>
#include <dirent.h>
#include <gio/gio.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// Older GLib releases use the deprecated name for the default flags.
#if GLIB_CHECK_VERSION(2, 74, 0)
#define RP_APP_FLAGS G_APPLICATION_DEFAULT_FLAGS
#else
#define RP_APP_FLAGS G_APPLICATION_FLAGS_NONE
#endif

#define RP_VERSION "1.0.0"

#define GRID_COLS 3
#define GRID_GAP 12
#define CARD_W 200
#define CARD_H 140
#define THUMB_W 480
#define THUMB_H 292
#define MAX_PIX 4096
#define K_CLUSTERS 6

typedef struct {
  char *path;
  char *name;
  char *thumb;
  char *ext;
  gboolean is_video;
  gboolean is_gif;
  GtkWidget *child; // GtkFlowBoxChild
  GtkWidget *card;
  GtkWidget *pic;
} WallItem;

typedef struct {
  gboolean quickshell;
  gboolean waybar;
  gboolean hyprpanel;
  gboolean ags;
  gboolean eww;
  gboolean polybar;
  gboolean swaync;
  gboolean kitty;
  gboolean foot;
  gboolean starship;
  gboolean hyprland;
  gboolean vesktop;
  gboolean discord_clients;
} Settings;

typedef struct {
  GtkApplication *app;
  GtkWidget *win;
  GtkWidget *stack;
  GtkWidget *search;
  GtkWidget *search_placeholder;
  GtkWidget *hdr_back_btn;
  GtkWidget *hdr_settings_title;
  GtkWidget *hdr_gear_btn;
  GtkWidget *hdr_apply_btn;
  GtkWidget *hdr_random_btn;
  GtkWidget *hdr_apply_sel_btn;
  GtkWidget *status_lbl;
  GtkWidget *hint_lbl;
  GtkWidget *count_lbl;
  GtkWidget *empty_lbl;
  GtkWidget *scroll;
  GtkWidget *flow;
  GPtrArray *items;
  GThreadPool *pool;
  Settings cfg;
  char current_filter[256];
  int grid_cols;
  char *current_wallpaper;
  volatile gint quitting;
} AppState;

typedef struct {
  char bg_deep[8];
  char bg_bar[8];
  char bg_card[8];
  char bg_elevated[8];
  char bg_border[8];
  char fg_main[8];
  char fg_muted1[8];
  char fg_muted2[8];
  char accent1[8];
  char accent2[8];
  char accent3[8];
  char ansi_red[8];
  char ansi_green[8];
  char ansi_yellow[8];
  char ansi_blue[8];
  char ansi_magenta[8];
  char ansi_cyan[8];
  gboolean is_mono;
} Palette;

static AppState g_state = {.cfg = {.quickshell = TRUE,
                                   .waybar = FALSE,
                                   .hyprpanel = FALSE,
                                   .ags = FALSE,
                                   .eww = FALSE,
                                   .polybar = FALSE,
                                   .swaync = FALSE,
                                   .kitty = TRUE,
                                   .foot = FALSE,
                                   .starship = TRUE,
                                   .hyprland = TRUE,
                                   .vesktop = TRUE,
                                   .discord_clients = FALSE}};

// Reused so we never add a new provider each time
static GtkCssProvider *g_css_provider = NULL;

static const char *IMG_EXTS[] = {"png", "jpg",  "jpeg", "webp", "gif",
                                 "bmp", "tga",  "avif", "jxl",  "jfif",
                                 "tif", "tiff", "svg",  "heic", NULL};
static const char *VID_EXTS[] = {"mp4", "mkv", "webm", "mov", "avi", "m4v",
                                 "flv", "ts",  "ogv",  "wmv", NULL};

static void load_dynamic_css(void);
static void set_status_msg(const char *msg);
static void show_default_status(void);

static gboolean has_ext(const char *name, const char **exts, char *out_ext,
                        size_t cap) {
  const char *dot = strrchr(name, '.');
  if (!dot || dot[1] == '\0')
    return FALSE;
  dot++;
  for (int i = 0; exts[i]; i++) {
    if (strcasecmp(dot, exts[i]) == 0) {
      if (out_ext && cap > 0) {
        size_t j = 0;
        for (; dot[j] && j + 1 < cap; j++)
          out_ext[j] = (char)toupper((unsigned char)dot[j]);
        out_ext[j] = '\0';
      }
      return TRUE;
    }
  }
  return FALSE;
}

static gboolean is_ignored_file(const char *name) {
  if (name[0] == '.')
    return TRUE;
  if (strncasecmp(name, "avatar.", 7) == 0)
    return TRUE;
  return FALSE;
}

static gboolean file_non_empty(const char *path) {
  struct stat st;
  if (stat(path, &st) != 0)
    return FALSE;
  return st.st_size > 100;
}

static void load_settings(void) {
  // Create the settings folder on first run
  char *cfgdir = g_build_filename(g_get_home_dir(), ".config/rehamprism", NULL);
  g_mkdir_with_parents(cfgdir, 0755);
  g_free(cfgdir);

  char *path = g_build_filename(g_get_home_dir(),
                                ".config/rehamprism/settings.conf", NULL);
  char *txt = NULL;
  if (g_file_get_contents(path, &txt, NULL, NULL)) {
    char **lines = g_strsplit(txt, "\n", -1);
    for (int i = 0; lines[i]; i++) {
      g_strstrip(lines[i]);
      if (lines[i][0] == '\0' || lines[i][0] == '#')
        continue;
      char *eq = strchr(lines[i], '=');
      if (!eq)
        continue;
      *eq = '\0';
      const char *k = lines[i];
      gboolean v = (atoi(eq + 1) != 0);
      if (strcmp(k, "quickshell") == 0)
        g_state.cfg.quickshell = v;
      else if (strcmp(k, "waybar") == 0)
        g_state.cfg.waybar = v;
      else if (strcmp(k, "hyprpanel") == 0)
        g_state.cfg.hyprpanel = v;
      else if (strcmp(k, "ags") == 0)
        g_state.cfg.ags = v;
      else if (strcmp(k, "eww") == 0)
        g_state.cfg.eww = v;
      else if (strcmp(k, "polybar") == 0)
        g_state.cfg.polybar = v;
      else if (strcmp(k, "swaync") == 0)
        g_state.cfg.swaync = v;
      else if (strcmp(k, "kitty") == 0)
        g_state.cfg.kitty = v;
      else if (strcmp(k, "foot") == 0)
        g_state.cfg.foot = v;
      else if (strcmp(k, "starship") == 0)
        g_state.cfg.starship = v;
      else if (strcmp(k, "hyprland") == 0)
        g_state.cfg.hyprland = v;
      else if (strcmp(k, "vesktop") == 0)
        g_state.cfg.vesktop = v;
      else if (strcmp(k, "discord_clients") == 0)
        g_state.cfg.discord_clients = v;
    }
    g_strfreev(lines);
    g_free(txt);
  }
  g_free(path);
}

static void save_settings(void) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/rehamprism", NULL);
  g_mkdir_with_parents(dir, 0755);
  g_free(dir);

  char *path = g_build_filename(g_get_home_dir(),
                                ".config/rehamprism/settings.conf", NULL);
  char *out = g_strdup_printf(
      "quickshell=%d\nwaybar=%d\nhyprpanel=%d\nags=%d\neww=%d\npolybar=%"
      "d\nswaync=%d\n"
      "kitty=%d\nfoot=%d\nstarship=%d\nhyprland=%d\nvesktop=%d\n"
      "discord_clients=%d\n",
      g_state.cfg.quickshell ? 1 : 0, g_state.cfg.waybar ? 1 : 0,
      g_state.cfg.hyprpanel ? 1 : 0, g_state.cfg.ags ? 1 : 0,
      g_state.cfg.eww ? 1 : 0, g_state.cfg.polybar ? 1 : 0,
      g_state.cfg.swaync ? 1 : 0, g_state.cfg.kitty ? 1 : 0,
      g_state.cfg.foot ? 1 : 0, g_state.cfg.starship ? 1 : 0,
      g_state.cfg.hyprland ? 1 : 0, g_state.cfg.vesktop ? 1 : 0,
      g_state.cfg.discord_clients ? 1 : 0);
  g_file_set_contents(path, out, -1, NULL);
  g_free(out);
  g_free(path);
}

static void rgb_to_hsl(double r, double g, double b, double *h, double *s,
                       double *l) {
  double mx = fmax(r, fmax(g, b));
  double mn = fmin(r, fmin(g, b));
  *l = (mx + mn) / 2.0;
  if (mx == mn) {
    *h = 0.0;
    *s = 0.0;
    return;
  }
  double d = mx - mn;
  *s = (*l > 0.5) ? d / (2.0 - mx - mn) : d / (mx + mn);
  if (mx == r)
    *h = (g - b) / d + (g < b ? 6.0 : 0.0);
  else if (mx == g)
    *h = (b - r) / d + 2.0;
  else
    *h = (r - g) / d + 4.0;
  *h /= 6.0;
}

static double hue2rgb(double p, double q, double t) {
  if (t < 0.0)
    t += 1.0;
  if (t > 1.0)
    t -= 1.0;
  if (t < 1.0 / 6.0)
    return p + (q - p) * 6.0 * t;
  if (t < 1.0 / 2.0)
    return q;
  if (t < 2.0 / 3.0)
    return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
  return p;
}

static void hsl_to_rgb(double h, double s, double l, double *r, double *g,
                       double *b) {
  while (h < 0.0)
    h += 1.0;
  while (h >= 1.0)
    h -= 1.0;
  s = CLAMP(s, 0.0, 1.0);
  l = CLAMP(l, 0.0, 1.0);
  if (s == 0.0) {
    *r = *g = *b = l;
  } else {
    double q = l < 0.5 ? l * (1.0 + s) : l + s - l * s;
    double p = 2.0 * l - q;
    *r = hue2rgb(p, q, h + 1.0 / 3.0);
    *g = hue2rgb(p, q, h);
    *b = hue2rgb(p, q, h - 1.0 / 3.0);
  }
}

static void hsl_to_hex(double h, double s, double l, char out[8]) {
  double r, g, b;
  hsl_to_rgb(h, s, l, &r, &g, &b);
  int ri = CLAMP((int)llround(r * 255.0), 0, 255);
  int gi = CLAMP((int)llround(g * 255.0), 0, 255);
  int bi = CLAMP((int)llround(b * 255.0), 0, 255);
  snprintf(out, 8, "#%02x%02x%02x", ri, gi, bi);
}

static void hex_to_rgb(const char *hex, double *r, double *g, double *b) {
  unsigned int ri = 0, gi = 0, bi = 0;
  if (hex && hex[0] == '#')
    sscanf(hex + 1, "%02x%02x%02x", &ri, &gi, &bi);
  *r = ri / 255.0;
  *g = gi / 255.0;
  *b = bi / 255.0;
}

static void blend_hex(double base_h, double s, double l, const char *accent_hex,
                      double mix, char out[8]) {
  double r1, g1, b1, r2, g2, b2;
  hsl_to_rgb(base_h, s, l, &r1, &g1, &b1);
  hex_to_rgb(accent_hex, &r2, &g2, &b2);
  double r = r1 * (1.0 - mix) + r2 * mix;
  double g = g1 * (1.0 - mix) + g2 * mix;
  double b = b1 * (1.0 - mix) + b2 * mix;
  int ri = CLAMP((int)llround(r * 255.0), 0, 255);
  int gi = CLAMP((int)llround(g * 255.0), 0, 255);
  int bi = CLAMP((int)llround(b * 255.0), 0, 255);
  snprintf(out, 8, "#%02x%02x%02x", ri, gi, bi);
}

static double hue_dist(double h1, double h2) {
  double d = fabs(h1 - h2);
  if (d > 0.5)
    d = 1.0 - d;
  return d;
}

static void ensure_unique_hex(char hex[8], char used[][8], int count) {
  for (int tries = 0; tries < 24; tries++) {
    gboolean dup = FALSE;
    for (int i = 0; i < count; i++) {
      if (strcasecmp(hex, used[i]) == 0) {
        dup = TRUE;
        break;
      }
    }
    if (!dup)
      return;
    unsigned int r = 0, g = 0, b = 0;
    sscanf(hex + 1, "%02x%02x%02x", &r, &g, &b);
    b = (b + 1) & 0xFF;
    snprintf(hex, 8, "#%02x%02x%02x", r, g, b);
  }
}

static void populate_harmonious_ansi(Palette *pal) {
  if (pal->is_mono) {
    snprintf(pal->ansi_red, 8, "#c2c2ca");
    snprintf(pal->ansi_green, 8, "#d4d4dc");
    snprintf(pal->ansi_yellow, 8, "#e6e6ec");
    snprintf(pal->ansi_blue, 8, "#b0b0ba");
    snprintf(pal->ansi_magenta, 8, "#d8d8e0");
    snprintf(pal->ansi_cyan, 8, "#f0f0f5");
  } else {
    // Blend the base color into terminal colors to match the background
    blend_hex(0.98, 0.72, 0.70, pal->accent1, 0.28, pal->ansi_red);
    blend_hex(0.36, 0.56, 0.72, pal->accent2, 0.28, pal->ansi_green);
    blend_hex(0.11, 0.72, 0.75, pal->accent1, 0.30, pal->ansi_yellow);
    blend_hex(0.58, 0.68, 0.72, pal->accent1, 0.28, pal->ansi_blue);
    blend_hex(0.84, 0.62, 0.74, pal->accent2, 0.28, pal->ansi_magenta);
    blend_hex(0.49, 0.58, 0.72, pal->accent2, 0.30, pal->ansi_cyan);
  }
}

static void read_saved_palette(Palette *pal, char out_old[11][8]) {
  char def_h[11][8] = {"#100d0c", "#171312", "#241e1c", "#3d322e",
                       "#2b2421", "#ede5e0", "#756861", "#9a8a82",
                       "#f4a58d", "#dde8c2", "#f7f0d6"};
  for (int i = 0; i < 11; i++)
    memcpy(out_old[i], def_h[i], 8);

  char *state_path = g_build_filename(g_get_home_dir(),
                                      ".config/rehamprism/palette.state", NULL);
  char *st_txt = NULL;
  if (g_file_get_contents(state_path, &st_txt, NULL, NULL)) {
    char *line = st_txt;
    int idx = 0;
    while (line && idx < 11) {
      char *nl = strchr(line, '\n');
      if (nl)
        *nl = '\0';
      if (line[0] == '#' && strlen(line) >= 7) {
        memcpy(out_old[idx], line, 7);
        out_old[idx][7] = '\0';
        idx++;
      }
      line = nl ? nl + 1 : NULL;
    }
    g_free(st_txt);
  }
  g_free(state_path);

  if (pal) {
    memcpy(pal->bg_deep, out_old[0], 8);
    memcpy(pal->bg_bar, out_old[1], 8);
    memcpy(pal->bg_card, out_old[2], 8);
    memcpy(pal->bg_elevated, out_old[3], 8);
    memcpy(pal->bg_border, out_old[4], 8);
    memcpy(pal->fg_main, out_old[5], 8);
    memcpy(pal->fg_muted1, out_old[6], 8);
    memcpy(pal->fg_muted2, out_old[7], 8);
    memcpy(pal->accent1, out_old[8], 8);
    memcpy(pal->accent2, out_old[9], 8);
    memcpy(pal->accent3, out_old[10], 8);
    unsigned int r = 0, g = 0, b = 0;
    sscanf(pal->accent1 + 1, "%02x%02x%02x", &r, &g, &b);
    double h, s, l;
    rgb_to_hsl(r / 255.0, g / 255.0, b / 255.0, &h, &s, &l);
    pal->is_mono = (s < 0.08);
    populate_harmonious_ansi(pal);
  }
}

static void extract_palette(const char *media_path, const char *thumb_path,
                            gboolean is_video, Palette *pal) {
  double *pr = g_new0(double, MAX_PIX);
  double *pg = g_new0(double, MAX_PIX);
  double *pb = g_new0(double, MAX_PIX);
  int npix = 0;

  const char *fast_src = (thumb_path && file_non_empty(thumb_path))
                             ? thumb_path
                             : (!is_video ? media_path : NULL);
  if (fast_src) {
    GdkPixbuf *pix =
        gdk_pixbuf_new_from_file_at_scale(fast_src, 64, 64, FALSE, NULL);
    if (pix) {
      int w = gdk_pixbuf_get_width(pix);
      int h = gdk_pixbuf_get_height(pix);
      int nc = gdk_pixbuf_get_n_channels(pix);
      int rs = gdk_pixbuf_get_rowstride(pix);
      const guchar *data = gdk_pixbuf_get_pixels(pix);
      for (int y = 0; y < h && npix < MAX_PIX; y++) {
        for (int x = 0; x < w && npix < MAX_PIX; x++) {
          const guchar *p = data + y * rs + x * nc;
          if (nc >= 4 && p[3] < 128)
            continue;
          pr[npix] = p[0] / 255.0;
          pg[npix] = p[1] / 255.0;
          pb[npix] = p[2] / 255.0;
          npix++;
        }
      }
      g_object_unref(pix);
    }
  }

  if (npix < 64) {
    npix = 0;
    char *q = g_shell_quote(media_path);
    unsigned char buf[MAX_PIX * 3];
    size_t n = 0;

  if (is_video) {
      char *cmd =
          g_strdup_printf("ffmpeg -y -loglevel error -ss 00:00:01 -i %s "
                          "-vframes 1 -vf scale=64:64:flags=fast_bilinear -f "
                          "rawvideo -pix_fmt rgb24 - 2>/dev/null",
                          q);
      FILE *fp = popen(cmd, "r");
      if (fp) {
        n = fread(buf, 1, sizeof(buf), fp);
        pclose(fp);
      }
      g_free(cmd);
    }
    if (n < 64 * 3) {
      char *cmd = g_strdup_printf("ffmpeg -y -loglevel error -i %s -vframes 1 "
                                  "-vf scale=64:64:flags=fast_bilinear -f "
                                  "rawvideo -pix_fmt rgb24 - 2>/dev/null",
                                  q);
      FILE *fp = popen(cmd, "r");
      if (fp) {
        n = fread(buf, 1, sizeof(buf), fp);
        pclose(fp);
      }
      g_free(cmd);
    }
    g_free(q);

    size_t cnt = n / 3;
    if (cnt > MAX_PIX)
      cnt = MAX_PIX;
    for (size_t i = 0; i < cnt; i++) {
      pr[i] = buf[i * 3] / 255.0;
      pg[i] = buf[i * 3 + 1] / 255.0;
      pb[i] = buf[i * 3 + 2] / 255.0;
      npix++;
    }
  }

  double sat_sum = 0.0;
  int colorful_cnt = 0;
  double dark_sin = 0.0, dark_cos = 0.0, dark_w = 0.0;

  for (int i = 0; i < npix; i++) {
    double h, s, l;
    rgb_to_hsl(pr[i], pg[i], pb[i], &h, &s, &l);
    sat_sum += s;
    if (s > 0.16 && l > 0.08 && l < 0.94)
      colorful_cnt++;
    if (l < 0.42 && s > 0.10) {
      double ang = h * 2.0 * M_PI;
      double wt = (0.45 - l) * s;
      dark_sin += sin(ang) * wt;
      dark_cos += cos(ang) * wt;
      dark_w += wt;
    }
  }

  double avg_sat = npix > 0 ? (sat_sum / npix) : 0.0;
  double colorful_ratio = npix > 0 ? ((double)colorful_cnt / npix) : 0.0;

  if (npix == 0 || colorful_ratio < 0.055 || avg_sat < 0.075) {
    pal->is_mono = TRUE;
    snprintf(pal->bg_deep, 8, "#09090a");
    snprintf(pal->bg_bar, 8, "#111113");
    snprintf(pal->bg_card, 8, "#1b1b1e");
    snprintf(pal->bg_elevated, 8, "#2b2b30");
    snprintf(pal->bg_border, 8, "#252529");
    snprintf(pal->fg_main, 8, "#f2f2f5");
    snprintf(pal->fg_muted1, 8, "#6c6c75");
    snprintf(pal->fg_muted2, 8, "#9e9ea7");
    snprintf(pal->accent1, 8, "#ededf2");
    snprintf(pal->accent2, 8, "#c8c8d2");
    snprintf(pal->accent3, 8, "#ffffff");
    populate_harmonious_ansi(pal);
    g_free(pr);
    g_free(pg);
    g_free(pb);
    return;
  }

  pal->is_mono = FALSE;

  double cr[K_CLUSTERS], cg[K_CLUSTERS], cb[K_CLUSTERS];
  int step = MAX(1, npix / K_CLUSTERS);
  for (int k = 0; k < K_CLUSTERS; k++) {
    int idx = (k * step + step / 2) % npix;
    cr[k] = pr[idx];
    cg[k] = pg[idx];
    cb[k] = pb[idx];
  }

  int counts[K_CLUSTERS];
  for (int iter = 0; iter < 15; iter++) {
    double sr[K_CLUSTERS] = {0}, sg[K_CLUSTERS] = {0}, sb[K_CLUSTERS] = {0};
    memset(counts, 0, sizeof(counts));

    for (int i = 0; i < npix; i += 2) {
      int best_k = 0;
      double best_d = 1e9;
      for (int k = 0; k < K_CLUSTERS; k++) {
        double dr = pr[i] - cr[k];
        double dg = pg[i] - cg[k];
        double db = pb[i] - cb[k];
        double d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
          best_d = d;
          best_k = k;
        }
      }
      sr[best_k] += pr[i];
      sg[best_k] += pg[i];
      sb[best_k] += pb[i];
      counts[best_k]++;
    }
    for (int k = 0; k < K_CLUSTERS; k++) {
      if (counts[k] > 0) {
        cr[k] = sr[k] / counts[k];
        cg[k] = sg[k] / counts[k];
        cb[k] = sb[k] / counts[k];
      }
    }
  }

  double ch[K_CLUSTERS], cs[K_CLUSTERS], cl[K_CLUSTERS], cscore[K_CLUSTERS];
  int best_c1 = 0;
  for (int k = 0; k < K_CLUSTERS; k++) {
    rgb_to_hsl(cr[k], cg[k], cb[k], &ch[k], &cs[k], &cl[k]);
    double frac = (double)counts[k] / (npix / 2.0 + 1.0);
    double l_pen = (cl[k] < 0.08 || cl[k] > 0.92)
                       ? 0.20
                       : (1.0 - fabs(cl[k] - 0.54) * 0.45);
    cscore[k] = pow(cs[k], 1.30) * sqrt(fmax(0.001, frac)) * l_pen;
    if (cscore[k] > cscore[best_c1])
      best_c1 = k;
  }

  double h1 = ch[best_c1];
  double s1 = CLAMP(cs[best_c1], 0.38, 0.86);
  double l1 = CLAMP(cl[best_c1], 0.66, 0.78);

  int best_c2 = -1;
  for (int k = 0; k < K_CLUSTERS; k++) {
    if (k == best_c1)
      continue;
    if (cs[k] > 0.18 && hue_dist(ch[k], h1) >= 0.09) {
      if (best_c2 == -1 || cscore[k] > cscore[best_c2])
        best_c2 = k;
    }
  }

  double h2, s2, l2;
  if (best_c2 != -1) {
    h2 = ch[best_c2];
    s2 = CLAMP(cs[best_c2], 0.34, 0.80);
    l2 = CLAMP(cl[best_c2], 0.72, 0.84);
  } else {
    h2 = h1 + 0.05;
    s2 = CLAMP(s1 * 0.65, 0.22, 0.55);
    l2 = 0.84;
  }

  // Pick the dark background shade from the image mood and real shadows
  double base_h = h1;
  if (dark_w > npix * 0.04) {
    double dh = atan2(dark_sin, dark_cos) / (2.0 * M_PI);
    if (dh < 0.0)
      dh += 1.0;
    base_h = (hue_dist(dh, h1) < 0.25) ? dh : h1;
  }

  double bg_s = fmin(0.24, fmax(0.09, s1 * 0.26));
  hsl_to_hex(base_h, bg_s, 0.052, pal->bg_deep);
  hsl_to_hex(base_h, bg_s, 0.084, pal->bg_bar);
  hsl_to_hex(base_h, bg_s, 0.132, pal->bg_card);
  hsl_to_hex(base_h, bg_s, 0.218, pal->bg_elevated);
  hsl_to_hex(base_h, bg_s, 0.172, pal->bg_border);

  hsl_to_hex(base_h, fmin(0.16, bg_s + 0.04), 0.915, pal->fg_main);
  hsl_to_hex(base_h, bg_s * 0.75, 0.445, pal->fg_muted1);
  hsl_to_hex(base_h, bg_s * 0.85, 0.595, pal->fg_muted2);

  hsl_to_hex(h1, s1, l1, pal->accent1);
  hsl_to_hex(h2, s2, l2, pal->accent2);
  hsl_to_hex(h1, fmin(0.68, s1 * 0.82), 0.880, pal->accent3);

  char used[11][8];
  char *fields[11] = {pal->bg_deep,     pal->bg_bar,    pal->bg_card,
                      pal->bg_elevated, pal->bg_border, pal->fg_main,
                      pal->fg_muted1,   pal->fg_muted2, pal->accent1,
                      pal->accent2,     pal->accent3};
  for (int i = 0; i < 11; i++) {
    ensure_unique_hex(fields[i], used, i);
    memcpy(used[i], fields[i], 8);
  }

  populate_harmonious_ansi(pal);
  g_free(pr);
  g_free(pg);
  g_free(pb);
}

static char *replace_ci_multi(const char *src, char old_h[11][8],
                              char new_h[11][8]) {
  GString *out = g_string_sized_new(strlen(src) + 256);
  const char *p = src;
  while (*p) {
    gboolean matched = FALSE;
    if (*p == '#' && p[1] && p[2] && p[3] && p[4] && p[5] && p[6]) {
      for (int i = 0; i < 11; i++) {
        if (strncasecmp(p, old_h[i], 7) == 0 &&
            !isxdigit((unsigned char)p[7])) {
          g_string_append(out, new_h[i]);
          p += 7;
          matched = TRUE;
          break;
        }
      }
    }
    if (!matched) {
      g_string_append_c(out, *p);
      p++;
    }
  }
  return g_string_free(out, FALSE);
}

static void ensure_line_prefix(const char *file_path, const char *marker,
                               const char *prefix_line,
                               const char *fallback_content) {
  char *txt = NULL;
  if (!g_file_get_contents(file_path, &txt, NULL, NULL)) {
    if (fallback_content)
      g_file_set_contents(file_path, fallback_content, -1, NULL);
    return;
  }
  if (!strstr(txt, marker)) {
    char *bak = g_strdup_printf("%s.bak_rehamprism", file_path);
    if (!g_file_test(bak, G_FILE_TEST_EXISTS))
      g_file_set_contents(bak, txt, -1, NULL);
    g_free(bak);

    char *updated = g_strdup_printf("%s\n%s", prefix_line, txt);
    g_file_set_contents(file_path, updated, -1, NULL);
    g_free(updated);
  }
  g_free(txt);
}

// Append an include line so it applies after user settings
static void ensure_line_at_end(const char *file_path, const char *marker,
                               const char *line) {
  char *txt = NULL;
  if (!g_file_get_contents(file_path, &txt, NULL, NULL))
    return;

  GString *out = g_string_new("");
  char **lines = g_strsplit(txt, "\n", -1);
  for (int i = 0; lines[i]; i++) {
    if (strstr(lines[i], marker))
      continue; // drop old lines for the same file
    g_string_append(out, lines[i]);
    g_string_append_c(out, '\n');
  }
  g_strfreev(lines);

  // Trim extra blank lines at the end
  while (out->len > 0 &&
         (out->str[out->len - 1] == '\n' || out->str[out->len - 1] == '\r')) {
    g_string_truncate(out, out->len - 1);
  }
  if (out->len > 0)
    g_string_append(out, "\n\n");
  g_string_append(out, line);
  g_string_append_c(out, '\n');

  if (strcmp(out->str, txt) != 0) {
    char *bak = g_strdup_printf("%s.bak_rehamprism", file_path);
    if (!g_file_test(bak, G_FILE_TEST_EXISTS))
      g_file_set_contents(bak, txt, -1, NULL);
    g_free(bak);
    g_file_set_contents(file_path, out->str, -1, NULL);
  }
  g_string_free(out, TRUE);
  g_free(txt);
}

// Fuzzy process match for NixOS wrappers (e.g. .mpvpaper-wrapp)
static gboolean proc_matches(const char *comm, const char *cmdline,
                             const char *target) {
  if (!target || target[0] == '\0')
    return FALSE;
  const char *base = strrchr(cmdline, '/');
  base = base ? base + 1 : cmdline;
  size_t tlen = strlen(target);

  if (strcmp(base, target) == 0)
    return TRUE;
  if (base[0] == '.' && strncmp(base + 1, target, tlen) == 0)
    return TRUE;
  if (strcmp(comm, target) == 0)
    return TRUE;
  if (comm[0] == '.' && strncmp(comm + 1, target, tlen) == 0)
    return TRUE;
  return FALSE;
}

static gboolean proc_is_running(const char *target) {
  DIR *d = opendir("/proc");
  if (!d)
    return FALSE;
  pid_t me = getpid();
  struct dirent *de;
  gboolean found = FALSE;
  while ((de = readdir(d)) != NULL) {
    if (!isdigit((unsigned char)de->d_name[0]))
      continue;
    pid_t pid = atoi(de->d_name);
    if (pid <= 1 || pid == me)
      continue;
    char cpath[64], comm_path[64];
    snprintf(cpath, sizeof(cpath), "/proc/%d/cmdline", pid);
    snprintf(comm_path, sizeof(comm_path), "/proc/%d/comm", pid);

    char cmdline[512] = {0}, comm[64] = {0};
    FILE *f1 = fopen(cpath, "r");
    if (f1) {
      size_t r = fread(cmdline, 1, sizeof(cmdline) - 1, f1);
      (void)r;
      fclose(f1);
    }
    FILE *f2 = fopen(comm_path, "r");
    if (f2) {
      if (fgets(comm, sizeof(comm), f2)) {
        comm[strcspn(comm, "\n")] = 0;
      }
      fclose(f2);
    }

    if (proc_matches(comm, cmdline, target)) {
      found = TRUE;
      break;
    }
  }
  closedir(d);
  return found;
}

static void kill_proc_like(const char *target) {
  DIR *d = opendir("/proc");
  if (!d)
    return;
  pid_t me = getpid();
  struct dirent *de;
  while ((de = readdir(d)) != NULL) {
    if (!isdigit((unsigned char)de->d_name[0]))
      continue;
    pid_t pid = atoi(de->d_name);
    if (pid <= 1 || pid == me)
      continue;
    char cpath[64], comm_path[64];
    snprintf(cpath, sizeof(cpath), "/proc/%d/cmdline", pid);
    snprintf(comm_path, sizeof(comm_path), "/proc/%d/comm", pid);

    char cmdline[512] = {0}, comm[64] = {0};
    FILE *f1 = fopen(cpath, "r");
    if (f1) {
      size_t r = fread(cmdline, 1, sizeof(cmdline) - 1, f1);
      (void)r;
      fclose(f1);
    }
    FILE *f2 = fopen(comm_path, "r");
    if (f2) {
      if (fgets(comm, sizeof(comm), f2)) {
        comm[strcspn(comm, "\n")] = 0;
      }
      fclose(f2);
    }

    if (proc_matches(comm, cmdline, target)) {
      kill(pid, SIGKILL);
    }
  }
  closedir(d);
}

static void write_discord_system24(const char *css_path, const Palette *pal) {
  char *dir = g_path_get_dirname(css_path);
  g_mkdir_with_parents(dir, 0755);
  g_free(dir);

  const char *online_c = pal->is_mono ? "#d4d4dc" : pal->ansi_green;
  const char *dnd_c = pal->is_mono ? "#a1a1aa" : pal->ansi_red;
  const char *idle_c = pal->is_mono ? "#e4e4e7" : pal->ansi_yellow;

  char *root_vars = g_strdup_printf(
      ":root {\n"
      "  --colors: on;\n"
      "  --text-0: %s;\n"
      "  --text-1: #ffffff;\n"
      "  --text-2: %s;\n"
      "  --text-3: %s;\n"
      "  --text-4: %s;\n"
      "  --text-5: %s;\n"
      "  --bg-1: %s;\n"
      "  --bg-2: %s;\n"
      "  --bg-3: %s;\n"
      "  --bg-4: %s;\n"
      "  --hover: color-mix(in srgb, %s 10%%, transparent);\n"
      "  --active: color-mix(in srgb, %s 18%%, transparent);\n"
      "  --active-2: color-mix(in srgb, %s 26%%, transparent);\n"
      "  --message-hover: color-mix(in srgb, %s 4%%, transparent);\n"
      "  --accent-1: %s;\n"
      "  --accent-2: %s;\n"
      "  --accent-3: %s;\n"
      "  --accent-4: %s;\n"
      "  --accent-5: %s;\n"
      "  --accent-new: %s;\n"
      "  --mention: linear-gradient(to right, color-mix(in srgb, %s 14%%, "
      "transparent) 40%%, transparent);\n"
      "  --mention-hover: linear-gradient(to right, color-mix(in srgb, %s "
      "20%%, transparent) 40%%, transparent);\n"
      "  --reply: linear-gradient(to right, color-mix(in srgb, %s 12%%, "
      "transparent) 40%%, transparent);\n"
      "  --reply-hover: linear-gradient(to right, color-mix(in srgb, %s 18%%, "
      "transparent) 40%%, transparent);\n"
      "  --online: %s;\n"
      "  --dnd: %s;\n"
      "  --idle: %s;\n"
      "  --streaming: %s;\n"
      "  --offline: %s;\n"
      "  --border-light: color-mix(in srgb, %s 10%%, transparent);\n"
      "  --border: %s;\n"
      "  --border-hover: %s;\n"
      "  --button-border: color-mix(in srgb, %s 14%%, transparent);\n"
      "  --bg-floating: %s;\n"
      "}\n",
      pal->bg_deep, pal->fg_main, pal->fg_main, pal->fg_muted2, pal->fg_muted1,
      pal->bg_elevated, pal->bg_card, pal->bg_bar, pal->bg_deep, pal->accent1,
      pal->accent1, pal->accent1, pal->fg_main, pal->accent1, pal->accent1,
      pal->accent1, pal->accent3, pal->accent1, pal->accent2, pal->accent1,
      pal->accent1, pal->accent2, pal->accent2, online_c, dnd_c, idle_c,
      pal->accent2, pal->fg_muted1, pal->fg_main, pal->bg_elevated,
      pal->accent1, pal->fg_main, pal->bg_bar);

  char *existing = NULL;
  if (g_file_get_contents(css_path, &existing, NULL, NULL)) {
    const char *marker = "/* RehamPrism Dynamic Theme */";
    char *m = strstr(existing, marker);
    if (m) {
      *m = '\0';
      char *trimmed = g_strchomp(existing);
      char *out = g_strdup_printf("%s\n\n%s\n%s", trimmed, marker, root_vars);
      g_file_set_contents(css_path, out, -1, NULL);
      g_free(out);
    } else {
      char *out = g_strdup_printf("%s\n\n%s\n%s", existing, marker, root_vars);
      g_file_set_contents(css_path, out, -1, NULL);
      g_free(out);
    }
    g_free(existing);
  } else {
    char *full = g_strdup_printf(
        "/**\n"
        " * @name system24 (RehamPrism)\n"
        " * @description Dynamic wallpaper-synced system24 theme by reham.\n"
        " * @author refact0r\n"
        " * @version 2.0.0\n"
        " */\n\n"
        "@import "
        "url('https://refact0r.github.io/system24/build/system24.css');\n\n"
        "body {\n"
        "  --font: 'JetBrainsMono Nerd Font', 'DM Mono', monospace;\n"
        "  --code-font: 'JetBrainsMono Nerd Font', 'DM Mono', monospace;\n"
        "  --gap: 12px;\n"
        "  --divider-thickness: 4px;\n"
        "  --border-thickness: 2px;\n"
        "  --animations: on;\n"
        "  --panel-labels: on;\n"
        "}\n\n"
        "/* RehamPrism Dynamic Theme */\n%s",
        root_vars);
    g_file_set_contents(css_path, full, -1, NULL);
    g_free(full);
  }
  g_free(root_vars);
}

static void apply_target_quickshell(const Palette *pal, char old_h[11][8],
                                    char new_h[11][8]) {
  (void)pal;
  char *qs_path =
      g_build_filename(g_get_home_dir(), ".config/quickshell/shell.qml", NULL);
  char *qs_txt = NULL;
  if (g_file_get_contents(qs_path, &qs_txt, NULL, NULL)) {
    char *updated = replace_ci_multi(qs_txt, old_h, new_h);
    g_file_set_contents(qs_path, updated, -1, NULL);
    g_free(updated);
    g_free(qs_txt);
    kill_proc_like("quickshell");
    kill_proc_like("qs");
    usleep(180000);
    char *argv[] = {"sh", "-c", "nohup qs >/tmp/quickshell.log 2>&1 &", NULL};
    g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                  NULL);
  }
  g_free(qs_path);
}

static void apply_target_waybar(const Palette *pal, char old_h[11][8],
                                char new_h[11][8]) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/waybar", NULL);
  g_mkdir_with_parents(dir, 0755);

  char *cpath = g_build_filename(dir, "rehamprism-colors.css", NULL);
  char *colors = g_strdup_printf(
      "/* RehamPrism Dynamic Waybar Colors */\n"
      "@define-color rp_bg %s;\n"
      "@define-color rp_bar %s;\n"
      "@define-color rp_surface %s;\n"
      "@define-color rp_elevated %s;\n"
      "@define-color rp_border %s;\n"
      "@define-color rp_fg %s;\n"
      "@define-color rp_muted %s;\n"
      "@define-color rp_accent %s;\n"
      "@define-color rp_accent2 %s;\n"
      "@define-color rp_accent3 %s;\n",
      pal->bg_deep, pal->bg_bar, pal->bg_card, pal->bg_elevated, pal->bg_border,
      pal->fg_main, pal->fg_muted2, pal->accent1, pal->accent2, pal->accent3);
  g_file_set_contents(cpath, colors, -1, NULL);
  g_free(colors);
  g_free(cpath);

  const char *wb_overrides =
      "/* RehamPrism Waybar Sync */\n"
      "window#waybar { background-color: transparent; color: @rp_fg; }\n"
      "window#waybar > box { background-color: @rp_bar; color: @rp_fg; "
      "border-color: @rp_border; }\n"
      "#left-box, #center-box, #right-box { background-color: @rp_bar; color: "
      "@rp_fg; border-color: @rp_border; }\n"
      ".modules-left > widget > *, .modules-center > widget > *, "
      ".modules-right > widget > *,\n"
      "#workspaces, #taskbar, #clock, #battery, #pulseaudio, #wireplumber, "
      "#network, #bluetooth,\n"
      "#cpu, #memory, #disk, #temperature, #backlight, #tray, #window, #mpris, "
      "#mode, #language,\n"
      "#custom-window, #custom-media, #custom-language, #custom-power, "
      "#custom-launcher {\n"
      "  background-color: @rp_surface;\n"
      "  color: @rp_fg;\n"
      "  border-color: @rp_border;\n"
      "}\n"
      "#workspaces button, #taskbar button { color: @rp_muted; "
      "background-color: transparent; }\n"
      "#workspaces button:hover, #taskbar button:hover { background-color: "
      "@rp_elevated; color: @rp_fg; }\n"
      "#workspaces button.active, #workspaces button.focused, #taskbar "
      "button.active {\n"
      "  background-color: @rp_accent;\n"
      "  color: @rp_bg;\n"
      "}\n"
      "#workspaces button.urgent { background-color: @rp_accent2; color: "
      "@rp_bg; }\n"
      "#battery.charging, #battery.plugged { color: @rp_accent2; }\n"
      "#battery.warning:not(.charging) { color: @rp_accent3; }\n"
      "#battery.critical:not(.charging) { color: @rp_accent; }\n"
      "tooltip { background-color: @rp_bar; color: @rp_fg; border: 1px solid "
      "@rp_border; }\n"
      "tooltip label { color: @rp_fg; }\n";

  char *spath = g_build_filename(dir, "style.css", NULL);
  const char *marker = "/* RehamPrism Waybar Sync */";
  char *existing = NULL;
  if (!g_file_get_contents(spath, &existing, NULL, NULL)) {
    char *starter =
        g_strdup_printf("@import \"rehamprism-colors.css\";\n\n"
                        "* { font-family: \"JetBrainsMono Nerd Font\", "
                        "sans-serif; font-size: 13px; }\n"
                        "window#waybar { background-color: @rp_bar; color: "
                        "@rp_fg; border-bottom: 1px solid @rp_border; }\n"
                        "%s",
                        wb_overrides);
    g_file_set_contents(spath, starter, -1, NULL);
    g_free(starter);
  } else {
    char *replaced = replace_ci_multi(existing, old_h, new_h);
    if (!strstr(replaced, marker)) {
      char *bak = g_strdup_printf("%s.bak_rehamprism", spath);
      if (!g_file_test(bak, G_FILE_TEST_EXISTS))
        g_file_set_contents(bak, existing, -1, NULL);
      g_free(bak);

      char *updated =
          g_strdup_printf("%s%s\n\n%s",
                          strstr(replaced, "rehamprism-colors.css")
                              ? ""
                              : "@import \"rehamprism-colors.css\";\n",
                          replaced, wb_overrides);
      g_file_set_contents(spath, updated, -1, NULL);
      g_free(updated);
    } else {
      g_file_set_contents(spath, replaced, -1, NULL);
    }
    g_free(replaced);
    g_free(existing);
  }
  g_free(spath);
  g_free(dir);

  char *cmd[] = {"sh", "-c", "pkill -SIGUSR2 waybar 2>/dev/null || true", NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void apply_target_hyprpanel(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/hyprpanel", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *tpath = g_build_filename(dir, "rehamprism-theme.json", NULL);
  char *json = g_strdup_printf(
      "{\n"
      "  \"theme.bar.background\": \"%s\",\n"
      "  \"theme.bar.buttons.background\": \"%s\",\n"
      "  \"theme.bar.buttons.text\": \"%s\",\n"
      "  \"theme.bar.buttons.icon\": \"%s\",\n"
      "  \"theme.bar.buttons.hover\": \"%s\",\n"
      "  \"theme.bar.buttons.workspaces.active\": \"%s\",\n"
      "  \"theme.bar.buttons.workspaces.occupied\": \"%s\",\n"
      "  \"theme.bar.buttons.workspaces.available\": \"%s\",\n"
      "  \"theme.bar.buttons.battery.icon\": \"%s\",\n"
      "  \"theme.bar.buttons.clock.icon\": \"%s\",\n"
      "  \"theme.bar.border.color\": \"%s\",\n"
      "  \"theme.osd.bar_color\": \"%s\",\n"
      "  \"theme.osd.bar_empty_color\": \"%s\",\n"
      "  \"theme.notification.background\": \"%s\"\n"
      "}\n",
      pal->bg_bar, pal->bg_card, pal->fg_main, pal->accent1, pal->bg_elevated,
      pal->accent1, pal->accent2, pal->fg_muted1, pal->accent2, pal->accent1,
      pal->bg_border, pal->accent1, pal->bg_elevated, pal->bg_bar);
  g_file_set_contents(tpath, json, -1, NULL);
  g_free(json);
  g_free(tpath);

  char *cmd[] = {
      "sh", "-c",
      "hyprpanel -r \"useTheme('~/.config/hyprpanel/rehamprism-theme.json')\" "
      ">/dev/null 2>&1 || true",
      NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
  g_free(dir);
}

static void apply_target_scss_bar(const char *subpath, const char *entry_file,
                                  const char *import_stmt,
                                  const char *reload_cmd, const Palette *pal,
                                  char old_h[11][8], char new_h[11][8]) {
  char *dir = g_build_filename(g_get_home_dir(), subpath, NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-colors.scss", NULL);
  char *scss = g_strdup_printf(
      "// RehamPrism Dynamic Colors\n"
      "$rp-bg: %s;\n"
      "$rp-bar: %s;\n"
      "$rp-surface: %s;\n"
      "$rp-elevated: %s;\n"
      "$rp-border: %s;\n"
      "$rp-fg: %s;\n"
      "$rp-muted: %s;\n"
      "$rp-accent: %s;\n"
      "$rp-accent2: %s;\n"
      "$rp-accent3: %s;\n",
      pal->bg_deep, pal->bg_bar, pal->bg_card, pal->bg_elevated, pal->bg_border,
      pal->fg_main, pal->fg_muted2, pal->accent1, pal->accent2, pal->accent3);
  g_file_set_contents(cpath, scss, -1, NULL);
  g_free(scss);
  g_free(cpath);

  char *epath = g_build_filename(dir, entry_file, NULL);
  char *etxt = NULL;
  if (g_file_get_contents(epath, &etxt, NULL, NULL)) {
    char *rep = replace_ci_multi(etxt, old_h, new_h);
    g_file_set_contents(epath, rep, -1, NULL);
    g_free(rep);
    g_free(etxt);
    ensure_line_prefix(epath, "rehamprism-colors.scss", import_stmt, NULL);
  }
  g_free(epath);
  g_free(dir);

  if (reload_cmd) {
    char *argv[] = {"sh", "-c", (char *)reload_cmd, NULL};
    g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                  NULL);
  }
}

static void apply_target_polybar(const Palette *pal, char old_h[11][8],
                                 char new_h[11][8]) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/polybar", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-colors.ini", NULL);
  char *ini =
      g_strdup_printf("; RehamPrism Dynamic Colors\n"
                      "[colors]\n"
                      "background = %s\n"
                      "background-alt = %s\n"
                      "foreground = %s\n"
                      "primary = %s\n"
                      "secondary = %s\n"
                      "alert = %s\n"
                      "disabled = %s\n",
                      pal->bg_bar, pal->bg_card, pal->fg_main, pal->accent1,
                      pal->accent2, pal->accent1, pal->fg_muted1);
  g_file_set_contents(cpath, ini, -1, NULL);
  g_free(ini);

  char *cfg = g_build_filename(dir, "config.ini", NULL);
  char *ctxt = NULL;
  if (g_file_get_contents(cfg, &ctxt, NULL, NULL)) {
    char *rep = replace_ci_multi(ctxt, old_h, new_h);
    g_file_set_contents(cfg, rep, -1, NULL);
    g_free(rep);
    g_free(ctxt);
    ensure_line_at_end(
        cfg, "rehamprism-colors.ini",
        "include-file = ~/.config/polybar/rehamprism-colors.ini");
  }
  g_free(cfg);
  g_free(cpath);
  g_free(dir);

  char *cmd[] = {"sh", "-c", "polybar-msg cmd restart >/dev/null 2>&1 || true",
                 NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void apply_target_swaync(const Palette *pal, char old_h[11][8],
                                char new_h[11][8]) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/swaync", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-colors.css", NULL);
  char *css = g_strdup_printf("/* RehamPrism Dynamic Colors */\n"
                              "@define-color cc-bg %s;\n"
                              "@define-color noti-bg %s;\n"
                              "@define-color noti-bg-alt %s;\n"
                              "@define-color noti-border-color %s;\n"
                              "@define-color text-color %s;\n"
                              "@define-color text-color-disabled %s;\n"
                              "@define-color bg-selected %s;\n",
                              pal->bg_bar, pal->bg_card, pal->bg_elevated,
                              pal->bg_border, pal->fg_main, pal->fg_muted2,
                              pal->accent1);
  g_file_set_contents(cpath, css, -1, NULL);
  g_free(css);
  g_free(cpath);

  char *spath = g_build_filename(dir, "style.css", NULL);
  char *stxt = NULL;
  if (g_file_get_contents(spath, &stxt, NULL, NULL)) {
    char *rep = replace_ci_multi(stxt, old_h, new_h);
    g_file_set_contents(spath, rep, -1, NULL);
    g_free(rep);
    g_free(stxt);
    ensure_line_prefix(spath, "rehamprism-colors.css",
                       "@import \"rehamprism-colors.css\";", NULL);
  }
  g_free(spath);
  g_free(dir);

  char *cmd[] = {"sh", "-c", "swaync-client -rs >/dev/null 2>&1 || true", NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void apply_target_kitty(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/kitty", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *kitty_path = g_build_filename(dir, "colors.conf", NULL);
  char *kconf = g_strdup_printf(
      "# RehamPrism Dynamic Palette (by reham)\n"
      "background              %s\n"
      "foreground              %s\n"
      "selection_background    %s\n"
      "selection_foreground    %s\n"
      "cursor                  %s\n"
      "cursor_text_color       %s\n"
      "url_color               %s\n"
      "active_border_color     %s\n"
      "inactive_border_color   %s\n"
      "bell_border_color       %s\n"
      "active_tab_background   %s\n"
      "active_tab_foreground   %s\n"
      "inactive_tab_background %s\n"
      "inactive_tab_foreground %s\n"
      "tab_bar_background      %s\n\n"
      "color0  %s\ncolor1  %s\ncolor2  %s\ncolor3  %s\n"
      "color4  %s\ncolor5  %s\ncolor6  %s\ncolor7  %s\n"
      "color8  %s\ncolor9  %s\ncolor10 %s\ncolor11 %s\n"
      "color12 %s\ncolor13 %s\ncolor14 %s\ncolor15 %s\n",
      pal->bg_deep, pal->fg_main, pal->bg_elevated, pal->fg_main, pal->accent1,
      pal->bg_deep, pal->accent1, pal->accent1, pal->bg_elevated, pal->accent2,
      pal->accent1, pal->bg_deep, pal->bg_card, pal->fg_muted2, pal->bg_bar,
      pal->bg_card, pal->ansi_red, pal->ansi_green, pal->ansi_yellow,
      pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan, pal->fg_muted2,
      pal->bg_elevated, pal->ansi_red, pal->ansi_green, pal->ansi_yellow,
      pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan, pal->fg_main);
  g_file_set_contents(kitty_path, kconf, -1, NULL);
  g_free(kconf);
  g_free(kitty_path);

  char *kcfg = g_build_filename(dir, "kitty.conf", NULL);
  if (g_file_test(kcfg, G_FILE_TEST_EXISTS)) {
    ensure_line_at_end(kcfg, "colors.conf", "include ./colors.conf");
  }
  g_free(kcfg);
  g_free(dir);

  char *k_cmd[] = {"pkill", "-USR1", "kitty", NULL};
  g_spawn_async(NULL, k_cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static gboolean foot_uses_theme_sections(void) {
  // foot 1.26 split [colors] into [colors-dark] and [colors-light].
  gchar *out = NULL;
  gboolean modern = TRUE;
  if (g_spawn_command_line_sync("foot --version", &out, NULL, NULL, NULL) &&
      out) {
    const char *p = strstr(out, "version: ");
    int major = 0, minor = 0;
    if (p && sscanf(p + 9, "%d.%d", &major, &minor) >= 2)
      modern = major > 1 || (major == 1 && minor >= 26);
  }
  g_free(out);
  return modern;
}

// Append our include through a reopened [main] section so the palette wins
// over any earlier [colors-*] sections in the user config.
static void ensure_foot_include(const char *file_path, const char *theme_path) {
  char *txt = NULL;
  gboolean exists = g_file_get_contents(file_path, &txt, NULL, NULL);
  GString *out = g_string_new("");

  if (exists) {
    char **lines = g_strsplit(txt, "\n", -1);
    gboolean in_block = FALSE;
    for (int i = 0; lines[i]; i++) {
      if (!in_block && g_str_has_prefix(lines[i], "# >>> RehamPrism >>>")) {
        in_block = TRUE;
        continue;
      }
      if (in_block) {
        if (g_str_has_prefix(lines[i], "# <<< RehamPrism <<<"))
          in_block = FALSE;
        continue;
      }
      if (strstr(lines[i], "rehamprism-colors.ini"))
        continue;
      g_string_append(out, lines[i]);
      g_string_append_c(out, '\n');
    }
    g_strfreev(lines);

    while (out->len > 0 && (out->str[out->len - 1] == '\n' ||
                            out->str[out->len - 1] == '\r'))
      g_string_truncate(out, out->len - 1);
  }

  if (out->len > 0)
    g_string_append(out, "\n\n");
  g_string_append_printf(out,
                         "# >>> RehamPrism >>>\n"
                         "[main]\n"
                         "include=%s\n"
                         "# <<< RehamPrism <<<\n",
                         theme_path);

  if (!exists || strcmp(out->str, txt) != 0) {
    if (exists) {
      char *bak = g_strdup_printf("%s.bak_rehamprism", file_path);
      if (!g_file_test(bak, G_FILE_TEST_EXISTS))
        g_file_set_contents(bak, txt, -1, NULL);
      g_free(bak);
    }
    g_file_set_contents(file_path, out->str, -1, NULL);
  }

  g_string_free(out, TRUE);
  g_free(txt);
}

static void apply_target_foot(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/foot", NULL);
  g_mkdir_with_parents(dir, 0755);

  char *theme_path = g_build_filename(dir, "rehamprism-colors.ini", NULL);
  GString *body = g_string_new("");
  g_string_append_printf(
      body,
      "background=%s\n"
      "foreground=%s\n"
      "selection-background=%s\n"
      "selection-foreground=%s\n"
      "cursor=%s %s\n"
      "urls=%s\n"
      "regular0=%s\nregular1=%s\nregular2=%s\nregular3=%s\n"
      "regular4=%s\nregular5=%s\nregular6=%s\nregular7=%s\n"
      "bright0=%s\nbright1=%s\nbright2=%s\nbright3=%s\n"
      "bright4=%s\nbright5=%s\nbright6=%s\nbright7=%s\n",
      pal->bg_deep + 1, pal->fg_main + 1, pal->bg_elevated + 1,
      pal->fg_main + 1, pal->bg_deep + 1, pal->accent1 + 1,
      pal->accent1 + 1, pal->bg_card + 1, pal->ansi_red + 1,
      pal->ansi_green + 1, pal->ansi_yellow + 1, pal->ansi_blue + 1,
      pal->ansi_magenta + 1, pal->ansi_cyan + 1, pal->fg_muted2 + 1,
      pal->bg_elevated + 1, pal->ansi_red + 1, pal->ansi_green + 1,
      pal->ansi_yellow + 1, pal->ansi_blue + 1, pal->ansi_magenta + 1,
      pal->ansi_cyan + 1, pal->fg_main + 1);

  char *theme = NULL;
  if (foot_uses_theme_sections()) {
    theme = g_strdup_printf("# RehamPrism Dynamic Foot Colors\n"
                            "[colors-dark]\n%s"
                            "\n[colors-light]\n%s",
                            body->str, body->str);
  } else {
    theme = g_strdup_printf("# RehamPrism Dynamic Foot Colors\n"
                            "[colors]\n%s",
                            body->str);
  }
  g_file_set_contents(theme_path, theme, -1, NULL);
  g_free(theme);
  g_string_free(body, TRUE);

  char *cfg_path = g_build_filename(dir, "foot.ini", NULL);
  ensure_foot_include(cfg_path, theme_path);
  g_free(cfg_path);
  g_free(theme_path);
  g_free(dir);
}

static void apply_target_starship(char old_h[11][8], char new_h[11][8]) {
  char *st_path =
      g_build_filename(g_get_home_dir(), ".config/starship.toml", NULL);
  char *star_txt = NULL;
  if (g_file_get_contents(st_path, &star_txt, NULL, NULL)) {
    // Keep one backup before changing the user's starship config.
    char *bak = g_strdup_printf("%s.bak_rehamprism", st_path);
    if (!g_file_test(bak, G_FILE_TEST_EXISTS))
      g_file_set_contents(bak, star_txt, -1, NULL);
    g_free(bak);
    char *updated = replace_ci_multi(star_txt, old_h, new_h);
    g_file_set_contents(st_path, updated, -1, NULL);
    g_free(updated);
    g_free(star_txt);
  }
  g_free(st_path);
}

static void apply_target_hyprland(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/hypr", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-colors.conf", NULL);
  char *conf = g_strdup_printf("# RehamPrism Dynamic Hyprland Colors\n"
                               "$rp_accent = rgb(%s)\n"
                               "$rp_inactive = rgb(%s)\n\n"
                               "general {\n"
                               "    col.active_border = rgb(%s)\n"
                               "    col.inactive_border = rgb(%s)\n"
                               "}\n",
                               pal->accent1 + 1, pal->bg_elevated + 1,
                               pal->accent1 + 1, pal->bg_elevated + 1);
  g_file_set_contents(cpath, conf, -1, NULL);
  g_free(conf);
  g_free(cpath);

  // Lua copy for newer Hyprland configs
  char *lpath = g_build_filename(dir, "rehamprism-colors.lua", NULL);
  char *lua = g_strdup_printf("-- RehamPrism Dynamic Hyprland Colors\n"
                              "hl.config({\n"
                              "  general = {\n"
                              "    col = {\n"
                              "      active_border = \"rgb(%s)\",\n"
                              "      inactive_border = \"rgb(%s)\",\n"
                              "    },\n"
                              "  },\n"
                              "})\n",
                              pal->accent1 + 1, pal->bg_elevated + 1);
  g_file_set_contents(lpath, lua, -1, NULL);
  g_free(lua);
  g_free(lpath);

  char *hcfg = g_build_filename(dir, "hyprland.conf", NULL);
  if (g_file_test(hcfg, G_FILE_TEST_EXISTS)) {
    ensure_line_at_end(hcfg, "rehamprism-colors.conf",
                       "source = ~/.config/hypr/rehamprism-colors.conf");
  }
  g_free(hcfg);

  char *hlua = g_build_filename(dir, "hyprland.lua", NULL);
  if (g_file_test(hlua, G_FILE_TEST_EXISTS)) {
    ensure_line_at_end(hlua, "rehamprism-colors.lua",
                       "dofile(os.getenv(\"HOME\") .. "
                       "\"/.config/hypr/rehamprism-colors.lua\")");
  }
  g_free(hlua);
  g_free(dir);

  char *hcmd = g_strdup_printf(
      "hyprctl keyword general:col.active_border \"rgb(%s)\" >/dev/null 2>&1; "
      "hyprctl keyword general:col.inactive_border \"rgb(%s)\" >/dev/null 2>&1",
      pal->accent1 + 1, pal->bg_elevated + 1);
  char *h_argv[] = {"sh", "-c", hcmd, NULL};
  g_spawn_async(NULL, h_argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                NULL);
  g_free(hcmd);
}

static void apply_target_vesktop(const Palette *pal) {
  const char *home = g_get_home_dir();
  char *p1 =
      g_build_filename(home, ".config/vesktop/themes/system24.theme.css", NULL);
  char *p2 = g_build_filename(
      home,
      ".var/app/dev.vencord.Vesktop/config/vesktop/themes/system24.theme.css",
      NULL);
  char *p2_root = g_build_filename(home, ".var/app/dev.vencord.Vesktop", NULL);
  write_discord_system24(p1, pal);
  if (g_file_test(p2_root, G_FILE_TEST_IS_DIR)) {
    write_discord_system24(p2, pal);
  }
  g_free(p1);
  g_free(p2);
  g_free(p2_root);
}

static void apply_target_discord_clients(const Palette *pal) {
  const char *home = g_get_home_dir();
  const char *clients[] = {
      ".config/Vencord/themes", ".config/BetterDiscord/themes",
      ".config/Equicord/themes", ".config/legcord/themes", NULL};
  for (int i = 0; clients[i]; i++) {
    char *dir = g_build_filename(home, clients[i], NULL);
    char *parent = g_path_get_dirname(dir);
    if (g_file_test(parent, G_FILE_TEST_IS_DIR)) {
      char *tpath =
          g_build_filename(dir, "rehamprism-system24.theme.css", NULL);
      write_discord_system24(tpath, pal);
      g_free(tpath);
    }
    g_free(parent);
    g_free(dir);
  }
}

static void sync_all_themes(const Palette *pal) {
  char old_h[11][8];
  read_saved_palette(NULL, old_h);

  char new_h[11][8];
  memcpy(new_h[0], pal->bg_deep, 8);
  memcpy(new_h[1], pal->bg_bar, 8);
  memcpy(new_h[2], pal->bg_card, 8);
  memcpy(new_h[3], pal->bg_elevated, 8);
  memcpy(new_h[4], pal->bg_border, 8);
  memcpy(new_h[5], pal->fg_main, 8);
  memcpy(new_h[6], pal->fg_muted1, 8);
  memcpy(new_h[7], pal->fg_muted2, 8);
  memcpy(new_h[8], pal->accent1, 8);
  memcpy(new_h[9], pal->accent2, 8);
  memcpy(new_h[10], pal->accent3, 8);

  if (g_state.cfg.quickshell)
    apply_target_quickshell(pal, old_h, new_h);
  if (g_state.cfg.waybar)
    apply_target_waybar(pal, old_h, new_h);
  if (g_state.cfg.hyprpanel)
    apply_target_hyprpanel(pal);
  if (g_state.cfg.ags)
    apply_target_scss_bar(
        ".config/ags", "style.scss", "@import './rehamprism-colors.scss';",
        "ags -q; nohup ags >/dev/null 2>&1 &", pal, old_h, new_h);
  if (g_state.cfg.eww)
    apply_target_scss_bar(
        ".config/eww", "eww.scss", "@import \"./rehamprism-colors.scss\";",
        "eww reload >/dev/null 2>&1 || true", pal, old_h, new_h);
  if (g_state.cfg.polybar)
    apply_target_polybar(pal, old_h, new_h);
  if (g_state.cfg.swaync)
    apply_target_swaync(pal, old_h, new_h);
  if (g_state.cfg.kitty)
    apply_target_kitty(pal);
  if (g_state.cfg.foot)
    apply_target_foot(pal);
  if (g_state.cfg.starship)
    apply_target_starship(old_h, new_h);
  if (g_state.cfg.hyprland)
    apply_target_hyprland(pal);
  if (g_state.cfg.vesktop)
    apply_target_vesktop(pal);
  if (g_state.cfg.discord_clients)
    apply_target_discord_clients(pal);

  char *state_path = g_build_filename(g_get_home_dir(),
                                      ".config/rehamprism/palette.state", NULL);
  GString *st_out = g_string_new("");
  for (int i = 0; i < 11; i++)
    g_string_append_printf(st_out, "%s\n", new_h[i]);
  g_file_set_contents(state_path, st_out->str, -1, NULL);
  g_string_free(st_out, TRUE);
  g_free(state_path);
}

static void get_active_palette(Palette *pal) {
  char *last_file = g_build_filename(g_get_home_dir(),
                                     ".config/rehamprism/last_wallpaper", NULL);
  char *wp = NULL;
  if (g_file_get_contents(last_file, &wp, NULL, NULL)) {
    g_strstrip(wp);
    if (wp[0] != '\0' && g_file_test(wp, G_FILE_TEST_EXISTS)) {
      char ext[16] = {0};
      gboolean vid = has_ext(wp, VID_EXTS, ext, sizeof(ext));
      extract_palette(wp, NULL, vid, pal);
      g_free(wp);
      g_free(last_file);
      return;
    }
    g_free(wp);
  }
  g_free(last_file);

  char dummy[11][8];
  read_saved_palette(pal, dummy);
}

static gboolean tool_available(const char *name);

static gboolean path_is_gif(const char *path) {
  if (!path) return FALSE;
  const char *dot = strrchr(path, '.');
  return dot && strcasecmp(dot, ".gif") == 0;
}

static void apply_wallpaper_media(const char *path, const char *thumb_path,
                                  gboolean is_video, gboolean sync_colors) {
  char *last_file = g_build_filename(g_get_home_dir(),
                                     ".config/rehamprism/last_wallpaper", NULL);
  g_file_set_contents(last_file, path, -1, NULL);
  g_free(last_file);

  // Kill old wallpaper services via /proc (catches NixOS wrappers too)
  kill_proc_like("mpvpaper");
  kill_proc_like("mpvpaper-holder");
  kill_proc_like("hyprpaper");
  kill_proc_like("swaybg");

  // mpvpaper plays animated gifs more reliably than image backends
  gboolean use_mpv_for_gif =
      !is_video && path_is_gif(path) && tool_available("mpvpaper");

  char *q = g_shell_quote(path);
  char *cmd = NULL;

  if (is_video || use_mpv_for_gif) {
    kill_proc_like("awww-daemon");
    kill_proc_like("swww-daemon");
    usleep(120000);
    cmd =
        g_strdup_printf("nohup mpvpaper -o \"no-audio loop panscan=1.0 "
                        "hwdec=auto\" \"*\" %s >/tmp/rehamprism-wp.log 2>&1 &",
                        q);
  } else {
    usleep(100000);
    // Check each daemon and prepare its start command if it is down
    char *awww_start = proc_is_running("awww-daemon")
                           ? ""
                           : "(nohup awww-daemon >/dev/null 2>&1 &); ";
    char *swww_start = proc_is_running("swww-daemon")
                           ? ""
                           : "(nohup swww-daemon >/dev/null 2>&1 &); ";
    cmd = g_strdup_printf(
        "if command -v awww >/dev/null 2>&1; then "
        "%si=0; while [ $i -lt 30 ]; do awww query >/dev/null 2>&1 && break; "
        "sleep 0.08; i=$((i+1)); done; "
        "awww img %s --transition-type fade --transition-duration 0.5 || nohup "
        "mpvpaper -o \"no-audio loop panscan=1.0\" \"*\" %s "
        ">/tmp/rehamprism-wp.log 2>&1 & "
        "elif command -v swww >/dev/null 2>&1; then "
        "%si=0; while [ $i -lt 30 ]; do swww query >/dev/null 2>&1 && break; "
        "sleep 0.08; i=$((i+1)); done; "
        "swww img %s --transition-type fade --transition-duration 0.5 || nohup "
        "mpvpaper -o \"no-audio loop panscan=1.0\" \"*\" %s "
        ">/tmp/rehamprism-wp.log 2>&1 & "
        "elif command -v hyprpaper >/dev/null 2>&1; then "
        "(nohup hyprpaper >/dev/null 2>&1 &); sleep 0.4; "
        "hyprctl hyprpaper unload all >/dev/null 2>&1; "
        "hyprctl hyprpaper preload %s >/dev/null 2>&1; "
        "hyprctl hyprpaper wallpaper \",%s\" >/dev/null 2>&1; "
        "elif command -v swaybg >/dev/null 2>&1; then "
        "(nohup swaybg -i %s -m fill >/dev/null 2>&1 &); "
        "else "
        "nohup mpvpaper -o \"no-audio loop panscan=1.0\" \"*\" %s "
        ">/tmp/rehamprism-wp.log 2>&1 & "
        "fi",
        awww_start, q, q, swww_start, q, q, q, q, q, q);
  }
  g_free(q);

  char *argv[] = {"sh", "-c", cmd, NULL};
  g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
  g_free(cmd);

  if (sync_colors) {
    Palette pal;
    extract_palette(path, thumb_path, is_video, &pal);
    sync_all_themes(&pal);
  }
}

typedef struct {
  GtkWidget *pic;
  char *load_path;
} IdleThumbUpdate;

static gboolean on_thumb_ready_idle(gpointer data) {
  IdleThumbUpdate *u = (IdleThumbUpdate *)data;
  if (!g_atomic_int_get(&g_state.quitting) && u->pic &&
      GTK_IS_PICTURE(u->pic)) {
    if (u->load_path && file_non_empty(u->load_path)) {
      gtk_picture_set_filename(GTK_PICTURE(u->pic), u->load_path);
      gtk_widget_queue_draw(u->pic);
    }
  }
  if (u->pic)
    g_object_unref(u->pic);
  g_free(u->load_path);
  g_free(u);
  return G_SOURCE_REMOVE;
}

// Center-crop the image so every card has the same size
static GdkPixbuf *make_cover_thumb(const char *path) {
  // Decode at higher resolution to keep thumbnails sharp
  GdkPixbuf *src = gdk_pixbuf_new_from_file_at_scale(
      path, THUMB_W * 2, THUMB_H * 2, FALSE, NULL);
  if (!src)
    return NULL;
  int sw = gdk_pixbuf_get_width(src);
  int sh = gdk_pixbuf_get_height(src);
  if (sw < 1 || sh < 1) {
    g_object_unref(src);
    return NULL;
  }
  double s = MAX((double)THUMB_W / sw, (double)THUMB_H / sh);
  int nw = MAX(THUMB_W, (int)llround(sw * s));
  int nh = MAX(THUMB_H, (int)llround(sh * s));
  GdkPixbuf *scaled = gdk_pixbuf_scale_simple(src, nw, nh, GDK_INTERP_BILINEAR);
  g_object_unref(src);
  if (!scaled)
    return NULL;
  int ox = (nw - THUMB_W) / 2;
  int oy = (nh - THUMB_H) / 2;
  GdkPixbuf *sub =
      gdk_pixbuf_new_subpixbuf(scaled, ox, oy, THUMB_W, THUMB_H);
  GdkPixbuf *out = sub ? gdk_pixbuf_copy(sub) : NULL;
  if (sub)
    g_object_unref(sub);
  g_object_unref(scaled);
  return out;
}

static void thumb_task_func(gpointer data, gpointer user_data) {
  (void)user_data;
  WallItem *it = (WallItem *)data;
  if (!it || g_atomic_int_get(&g_state.quitting))
    return;
  if (file_non_empty(it->thumb))
    return;

  char *tmp = g_strdup_printf("%s.tmp.%ld.jpg", it->thumb,
                              (long)g_get_monotonic_time());
  gboolean ok = FALSE;

  if (!it->is_video && !it->is_gif) {
    GdkPixbuf *pb = make_cover_thumb(it->path);
    if (pb) {
      if (gdk_pixbuf_save(pb, tmp, "jpeg", NULL, "quality", "88", NULL) &&
          file_non_empty(tmp)) {
        rename(tmp, it->thumb);
        ok = TRUE;
      }
      g_object_unref(pb);
    }
  }

  if (!ok) {
    char *qs = g_shell_quote(it->path);
    char *qt = g_shell_quote(tmp);
    char *vfilter = g_strdup_printf(
        "scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d",
        THUMB_W, THUMB_H, THUMB_W, THUMB_H);
    if (it->is_video) {
      char *cmd1 = g_strdup_printf(
          "ffmpeg -y -loglevel error -ss 00:00:01 -i %s -vframes 1 -vf "
          "\"%s\" -f image2 %s 2>/dev/null",
          qs, vfilter, qt);
      int rc1 = system(cmd1);
      (void)rc1;
      g_free(cmd1);
    }
    if (!file_non_empty(tmp)) {
      char *cmd2 = g_strdup_printf(
          "ffmpeg -y -loglevel error -i %s -vframes 1 -vf \"%s\" -f image2 %s "
          "2>/dev/null",
          qs, vfilter, qt);
      int rc2 = system(cmd2);
      (void)rc2;
      g_free(cmd2);
    }
    g_free(vfilter);
    g_free(qs);
    g_free(qt);

    if (file_non_empty(tmp)) {
      rename(tmp, it->thumb);
      ok = TRUE;
    } else {
      unlink(tmp);
    }
  }
  g_free(tmp);

  if (!g_atomic_int_get(&g_state.quitting) && it->pic) {
    IdleThumbUpdate *u = g_new0(IdleThumbUpdate, 1);
    u->pic = g_object_ref(it->pic);
    u->load_path = g_strdup(ok ? it->thumb : (!it->is_video ? it->path : ""));
    g_idle_add(on_thumb_ready_idle, u);
  }
}

static void scan_dir(const char *dir_path, int depth) {
  if (depth > 5)
    return;
  GDir *d = g_dir_open(dir_path, 0, NULL);
  if (!d)
    return;
  const char *name;
  while ((name = g_dir_read_name(d)) != NULL) {
    if (is_ignored_file(name))
      continue;
    char *full = g_build_filename(dir_path, name, NULL);
    if (g_file_test(full, G_FILE_TEST_IS_DIR)) {
      scan_dir(full, depth + 1);
      g_free(full);
      continue;
    }
    char ext[16] = {0};
    gboolean vid = has_ext(name, VID_EXTS, ext, sizeof(ext));
    gboolean img = !vid && has_ext(name, IMG_EXTS, ext, sizeof(ext));
    if (!vid && !img) {
      g_free(full);
      continue;
    }

    gboolean dup = FALSE;
    for (guint i = 0; i < g_state.items->len; i++) {
      WallItem *ex = g_ptr_array_index(g_state.items, i);
      if (strcmp(ex->path, full) == 0) {
        dup = TRUE;
        break;
      }
    }
    if (dup) {
      g_free(full);
      continue;
    }

    WallItem *it = g_new0(WallItem, 1);
    it->path = full;
    it->name = g_strdup(name);
    it->ext = g_strdup(ext);
    it->is_video = vid;
    it->is_gif = (strcasecmp(ext, "GIF") == 0);

    // v4 = cropped to the card ratio with higher quality
    char *hash = g_compute_checksum_for_string(G_CHECKSUM_MD5, full, -1);
    it->thumb = g_strdup_printf("%s/.cache/rehamprism/thumbs/v4-%s.jpg",
                                g_get_home_dir(), hash);
    g_free(hash);

    g_ptr_array_add(g_state.items, it);
  }
  g_dir_close(d);
}

static gint cmp_wall_items(gconstpointer a, gconstpointer b) {
  const WallItem *wa = *(const WallItem *const *)a;
  const WallItem *wb = *(const WallItem *const *)b;
  return strcasecmp(wa->name, wb->name);
}

static void load_all_wallpapers(const char *override_dir) {
  g_state.items = g_ptr_array_new();

  // Create the thumbnail folder before saving into it
  char *thumbs_dir =
      g_build_filename(g_get_home_dir(), ".cache/rehamprism/thumbs", NULL);
  g_mkdir_with_parents(thumbs_dir, 0755);
  g_free(thumbs_dir);

  if (override_dir && g_file_test(override_dir, G_FILE_TEST_IS_DIR)) {
    scan_dir(override_dir, 0);
    g_ptr_array_sort(g_state.items, cmp_wall_items);
    return;
  }
  char *dirs_file =
      g_build_filename(g_get_home_dir(), ".config/rehamprism/dirs.txt", NULL);
  char *txt = NULL;
  // Create a starter file on first run so the path is easy to edit
  if (!g_file_get_contents(dirs_file, &txt, NULL, NULL)) {
    g_file_set_contents(dirs_file, "~/Pictures/walls\n", -1, NULL);
    g_file_get_contents(dirs_file, &txt, NULL, NULL);
  }
  if (txt) {
    char **lines = g_strsplit(txt, "\n", -1);
    for (int i = 0; lines[i]; i++) {
      g_strstrip(lines[i]);
      if (lines[i][0] == '\0' || lines[i][0] == '#')
        continue;
      char *expanded =
          (lines[i][0] == '~')
              ? g_strdup_printf("%s%s", g_get_home_dir(), lines[i] + 1)
              : g_strdup(lines[i]);
      if (g_file_test(expanded, G_FILE_TEST_IS_DIR))
        scan_dir(expanded, 0);
      g_free(expanded);
    }
    g_strfreev(lines);
    g_free(txt);
  }
  g_free(dirs_file);

  // Fall back to the default folder when nothing is found
  if (g_state.items->len == 0) {
    char *def_dir = g_build_filename(g_get_home_dir(), "Pictures/walls", NULL);
    if (g_file_test(def_dir, G_FILE_TEST_IS_DIR))
      scan_dir(def_dir, 0);
    g_free(def_dir);
  }
  g_ptr_array_sort(g_state.items, cmp_wall_items);
}

// Read the last applied wallpaper so we can mark it with a check
static void load_current_wallpaper(void) {
  g_free(g_state.current_wallpaper);
  g_state.current_wallpaper = NULL;
  char *last_file = g_build_filename(
      g_get_home_dir(), ".config/rehamprism/last_wallpaper", NULL);
  char *txt = NULL;
  if (g_file_get_contents(last_file, &txt, NULL, NULL)) {
    g_strstrip(txt);
    if (txt[0] != '\0')
      g_state.current_wallpaper = g_strdup(txt);
    g_free(txt);
  }
  g_free(last_file);
}

static gboolean item_matches_filter(const WallItem *it) {
  if (!it)
    return FALSE;
  if (g_state.current_filter[0] == '\0')
    return TRUE;
  return it->name && strcasestr(it->name, g_state.current_filter) != NULL;
}

static void update_count_label(void) {
  if (!g_state.count_lbl)
    return;
  int total = g_state.items ? (int)g_state.items->len : 0;
  int shown = 0;
  if (g_state.items) {
    for (guint i = 0; i < g_state.items->len; i++) {
      WallItem *it = g_ptr_array_index(g_state.items, i);
      if (item_matches_filter(it))
        shown++;
    }
  }
  char *txt;
  if (shown == total)
    txt = g_strdup_printf("%d wallpaper%s", total, total == 1 ? "" : "s");
  else
    txt = g_strdup_printf("%d of %d wallpapers", shown, total);
  gtk_label_set_text(GTK_LABEL(g_state.count_lbl), txt);
  g_free(txt);

  // Fix grid height to visible rows so cards do not stretch
  if (g_state.flow) {
    int cols = g_state.grid_cols > 0 ? g_state.grid_cols : GRID_COLS;
    int rows = (shown + cols - 1) / cols;
    int h = rows > 0 ? rows * CARD_H + (rows - 1) * GRID_GAP : 1;
    gtk_widget_set_size_request(g_state.flow, -1, h);
  }
  if (g_state.empty_lbl) {
    if (total > 0 && shown == 0) {
      char *msg =
          g_strdup_printf("No wallpapers match “%s”", g_state.current_filter);
      gtk_label_set_text(GTK_LABEL(g_state.empty_lbl), msg);
      g_free(msg);
      gtk_widget_set_visible(g_state.empty_lbl, TRUE);
    } else {
      gtk_widget_set_visible(g_state.empty_lbl, FALSE);
    }
  }
}

static WallItem *selected_item(void) {
  if (!g_state.flow)
    return NULL;
  WallItem *it = NULL;
  GList *sel = gtk_flow_box_get_selected_children(GTK_FLOW_BOX(g_state.flow));
  if (sel) {
    it = g_object_get_data(G_OBJECT(sel->data), "wall-item");
    g_list_free(sel);
  }
  return it;
}

static WallItem *first_visible_item(void) {
  if (!g_state.items)
    return NULL;
  for (guint i = 0; i < g_state.items->len; i++) {
    WallItem *it = g_ptr_array_index(g_state.items, i);
    if (item_matches_filter(it))
      return it;
  }
  return NULL;
}

static void select_wall_item(WallItem *it, gboolean focus) {
  if (!it || !it->child || !g_state.flow || !item_matches_filter(it))
    return;
  gtk_flow_box_select_child(GTK_FLOW_BOX(g_state.flow),
                            GTK_FLOW_BOX_CHILD(it->child));
  if (focus)
    gtk_widget_grab_focus(it->child);
}

static void select_first_visible(void) {
  WallItem *it = first_visible_item();
  if (it)
    select_wall_item(it, FALSE);
  else if (g_state.flow)
    gtk_flow_box_unselect_all(GTK_FLOW_BOX(g_state.flow));
}

// ---------- Smooth scroll ----------
static guint g_scroll_anim = 0;
static double g_scroll_target = 0.0;

static GtkAdjustment *grid_vadjustment(void) {
  if (!g_state.scroll)
    return NULL;
  return gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(g_state.scroll));
}

static gboolean scroll_anim_cb(gpointer data) {
  (void)data;
  GtkAdjustment *adj = grid_vadjustment();
  if (!adj) {
    g_scroll_anim = 0;
    return G_SOURCE_REMOVE;
  }
  double cur = gtk_adjustment_get_value(adj);
  double diff = g_scroll_target - cur;
  if (fabs(diff) < 0.5) {
    gtk_adjustment_set_value(adj, g_scroll_target);
    g_scroll_anim = 0;
    return G_SOURCE_REMOVE;
  }
  // Ease out toward the target
  gtk_adjustment_set_value(adj, cur + diff * 0.24);
  return G_SOURCE_CONTINUE;
}

static void animate_scroll_to(double target) {
  GtkAdjustment *adj = grid_vadjustment();
  if (!adj)
    return;
  double lower = gtk_adjustment_get_lower(adj);
  double maxv =
      gtk_adjustment_get_upper(adj) - gtk_adjustment_get_page_size(adj);
  if (maxv < lower)
    maxv = lower;
  target = CLAMP(target, lower, maxv);
  if (fabs(target - gtk_adjustment_get_value(adj)) < 1.0)
    return;
  g_scroll_target = target;
  if (!g_scroll_anim)
    g_scroll_anim = g_timeout_add(16, scroll_anim_cb, NULL);
}

// Scroll only as much as needed to show the whole card
static void ensure_item_visible(WallItem *it) {
  if (!it || !it->child || !g_state.flow || !g_state.scroll)
    return;
  graphene_rect_t r;
  if (!gtk_widget_compute_bounds(it->child, g_state.flow, &r))
    return;
  GtkAdjustment *adj = grid_vadjustment();
  if (!adj)
    return;
  double page = gtk_adjustment_get_page_size(adj);
  double cur = gtk_adjustment_get_value(adj);
  double top = r.origin.y;
  double bottom = top + r.size.height;
  double margin = 6.0;
  double target = cur;
  if (top < cur + margin)
    target = top - margin;
  else if (bottom > cur + page - margin)
    target = bottom - page + margin;
  // Snap to whole rows so the grid never stops mid-row.
  // Round up when scrolling down so the card is not cut at the bottom.
  double pitch = CARD_H + GRID_GAP;
  if (page > pitch) {
    if (target > cur)
      target = ceil(target / pitch) * pitch;
    else
      target = floor(target / pitch) * pitch;
  }
  animate_scroll_to(target);
}

// The first layout pass has no page size yet, so scroll once more after map.
static gboolean scroll_to_selected_idle(gpointer data) {
  (void)data;
  ensure_item_visible(selected_item());
  return G_SOURCE_REMOVE;
}

static void on_flow_selection_changed(GtkFlowBox *box, gpointer user_data) {
  (void)box;
  (void)user_data;
  if (g_state.items) {
    for (guint i = 0; i < g_state.items->len; i++) {
      WallItem *it = g_ptr_array_index(g_state.items, i);
      if (!it->card || !it->child)
        continue;
      gboolean sel =
          gtk_flow_box_child_is_selected(GTK_FLOW_BOX_CHILD(it->child));
      if (sel)
        gtk_widget_add_css_class(it->card, "card-selected");
      else
        gtk_widget_remove_css_class(it->card, "card-selected");
    }
  }
  if (g_state.hdr_apply_sel_btn)
    gtk_widget_set_sensitive(g_state.hdr_apply_sel_btn, selected_item() != NULL);
  ensure_item_visible(selected_item());
}

// Move the selection by a number of cards and animate the scroll
static void move_grid_selection(int delta) {
  if (!g_state.items || !g_state.flow)
    return;
  WallItem *sel = selected_item();
  int count = 0;
  int idx = -1;
  for (guint i = 0; i < g_state.items->len; i++) {
    WallItem *it = g_ptr_array_index(g_state.items, i);
    if (!item_matches_filter(it))
      continue;
    if (it == sel)
      idx = count;
    count++;
  }
  if (count == 0)
    return;
  int target = (idx < 0) ? 0 : idx + delta;
  target = CLAMP(target, 0, count - 1);
  int n = 0;
  for (guint i = 0; i < g_state.items->len; i++) {
    WallItem *it = g_ptr_array_index(g_state.items, i);
    if (!item_matches_filter(it))
      continue;
    if (n == target) {
      select_wall_item(it, FALSE);
      return;
    }
    n++;
  }
}

static void move_grid_edge(gboolean first) {
  WallItem *it = NULL;
  if (!g_state.items)
    return;
  if (first) {
    it = first_visible_item();
  } else {
    for (guint i = g_state.items->len; i > 0; i--) {
      WallItem *cand = g_ptr_array_index(g_state.items, i - 1);
      if (item_matches_filter(cand)) {
        it = cand;
        break;
      }
    }
  }
  if (it)
    select_wall_item(it, FALSE);
}

static gboolean flow_filter_child(GtkFlowBoxChild *child, gpointer user_data) {
  (void)user_data;
  WallItem *it = g_object_get_data(G_OBJECT(child), "wall-item");
  return it ? item_matches_filter(it) : TRUE;
}

static void on_search_changed(GtkEditable *editable, gpointer user_data) {
  (void)user_data;
  const char *t = gtk_editable_get_text(editable);
  snprintf(g_state.current_filter, sizeof(g_state.current_filter), "%s",
           t ? t : "");
  if (g_state.flow)
    gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(g_state.flow));
  if (g_state.search_placeholder)
    gtk_widget_set_visible(g_state.search_placeholder, !t || t[0] == '\0');
  update_count_label();
  select_first_visible();
  if (!first_visible_item())
    set_status_msg(g_state.current_filter[0]
                       ? "No wallpapers match your search"
                       : "Select a wallpaper to begin");
  else if (g_state.current_filter[0] == '\0')
    show_default_status();
}

static gboolean tool_available(const char *name) {
  char *p = g_find_program_in_path(name);
  if (!p)
    return FALSE;
  g_free(p);
  return TRUE;
}

// Check that at least one wallpaper backend is installed
static gboolean wallpaper_backend_available(const WallItem *it) {
  if (!it) return FALSE;
  if (it->is_video) return tool_available("mpvpaper");
  if (it->is_gif && !tool_available("awww") && !tool_available("swww"))
    return tool_available("mpvpaper");
  return tool_available("awww") || tool_available("swww") ||
         tool_available("hyprpaper") || tool_available("swaybg") ||
         tool_available("mpvpaper");
}

static void apply_item_and_quit(WallItem *it) {
  if (!it) return;
  if (!wallpaper_backend_available(it)) {
    set_status_msg(it->is_video
                       ? "Video wallpapers need mpvpaper (not installed)"
                       : it->is_gif
                             ? "Gif wallpapers need mpvpaper or awww or swww"
                             : "No wallpaper backend found (install awww or "
                               "swww)");
    return;
  }
  g_atomic_int_set(&g_state.quitting, 1);
  apply_wallpaper_media(it->path, it->thumb, it->is_video, TRUE);
  g_application_quit(G_APPLICATION(g_state.app));
}

static void on_tile_activated(GtkFlowBox *box, GtkFlowBoxChild *child,
                              gpointer user_data) {
  (void)box;
  (void)user_data;
  if (!child)
    return;
  WallItem *it = g_object_get_data(G_OBJECT(child), "wall-item");
  // Never activate a card hidden by the search filter
  if (!it || !item_matches_filter(it))
    return;
  apply_item_and_quit(it);
}

static void on_apply_selected_clicked(GtkButton *btn, gpointer user_data) {
  (void)btn;
  (void)user_data;
  WallItem *it = selected_item();
  if (!it)
    it = first_visible_item();
  if (!it) {
    set_status_msg("Select a wallpaper first");
    return;
  }
  apply_item_and_quit(it);
}

static void draw_shuffle_icon(GtkDrawingArea *area, cairo_t *cr, int width,
                              int height, gpointer user_data) {
  (void)user_data;
  GdkRGBA color;
#if GTK_CHECK_VERSION(4, 10, 0)
  gtk_widget_get_color(GTK_WIDGET(area), &color);
#else
  GtkStyleContext *ctx = gtk_widget_get_style_context(GTK_WIDGET(area));
  gtk_style_context_get_color(ctx, &color);
#endif
  gdk_cairo_set_source_rgba(cr, &color);
  cairo_set_line_width(cr, 1.7);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

  double w = width, h = height;
  double left = w * 0.16, right = w * 0.84;
  double top = h * 0.30, bottom = h * 0.70;

  // Two crossing arrows pointing right.
  cairo_move_to(cr, left, top);
  cairo_curve_to(cr, w * 0.42, top, w * 0.58, bottom, right, bottom);
  cairo_stroke(cr);
  cairo_move_to(cr, left, bottom);
  cairo_curve_to(cr, w * 0.42, bottom, w * 0.58, top, right, top);
  cairo_stroke(cr);

  double head = w * 0.15;
  cairo_move_to(cr, right, bottom);
  cairo_line_to(cr, right - head, bottom - head * 0.7);
  cairo_move_to(cr, right, bottom);
  cairo_line_to(cr, right - head, bottom + head * 0.7);
  cairo_stroke(cr);
  cairo_move_to(cr, right, top);
  cairo_line_to(cr, right - head, top - head * 0.7);
  cairo_move_to(cr, right, top);
  cairo_line_to(cr, right - head, top + head * 0.7);
  cairo_stroke(cr);
}

static void on_random_clicked(GtkButton *btn, gpointer user_data) {
  (void)btn;
  (void)user_data;
  if (!g_state.items || g_state.items->len == 0) {
    set_status_msg("No wallpapers available");
    return;
  }
  int shown = 0;
  for (guint i = 0; i < g_state.items->len; i++)
    if (item_matches_filter(g_ptr_array_index(g_state.items, i)))
      shown++;
  if (shown == 0) {
    set_status_msg("No wallpaper matches your search");
    return;
  }
  int pick = g_random_int_range(0, shown);
  WallItem *chosen = NULL;
  for (guint i = 0; i < g_state.items->len; i++) {
    WallItem *it = g_ptr_array_index(g_state.items, i);
    if (!item_matches_filter(it))
      continue;
    if (pick-- == 0) {
      chosen = it;
      break;
    }
  }
  if (chosen) {
    select_wall_item(chosen, TRUE);
    apply_item_and_quit(chosen);
  }
}

static void show_default_status(void) {
  if (g_state.current_wallpaper) {
    char *base = g_path_get_basename(g_state.current_wallpaper);
    char *msg = g_strdup_printf("Current: %s", base);
    set_status_msg(msg);
    g_free(msg);
    g_free(base);
  } else {
    set_status_msg("Select a wallpaper to begin");
  }
}

static void switch_page(const char *page) {
  gtk_stack_set_visible_child_name(GTK_STACK(g_state.stack), page);
  gboolean is_set = (strcmp(page, "settings") == 0);
  gtk_widget_set_visible(g_state.search, !is_set);
  gtk_widget_set_visible(g_state.hdr_gear_btn, !is_set);
  gtk_widget_set_visible(g_state.hdr_random_btn, !is_set);
  gtk_widget_set_visible(g_state.hdr_apply_sel_btn, !is_set);
  gtk_widget_set_visible(g_state.hdr_back_btn, is_set);
  gtk_widget_set_visible(g_state.hdr_settings_title, is_set);
  gtk_widget_set_visible(g_state.hdr_apply_btn, is_set);
  if (g_state.hint_lbl)
    gtk_label_set_text(GTK_LABEL(g_state.hint_lbl),
                       is_set
                           ? "Toggle a target · Esc to go back"
                           : "Click to select · Double-click or Enter to apply");
  if (is_set)
    set_status_msg("Changes are applied instantly");
  else
    show_default_status();
  if (!is_set && g_state.search)
    gtk_widget_grab_focus(g_state.search);
}

static void on_gear_clicked(GtkButton *btn, gpointer user_data) {
  (void)btn;
  (void)user_data;
  switch_page("settings");
}

static void on_back_clicked(GtkButton *btn, gpointer user_data) {
  (void)btn;
  (void)user_data;
  switch_page("wallpapers");
}

static void set_status_msg(const char *msg) {
  if (g_state.status_lbl)
    gtk_label_set_text(GTK_LABEL(g_state.status_lbl), msg);
}

static void on_apply_now_clicked(GtkButton *btn, gpointer user_data) {
  (void)btn;
  (void)user_data;
  Palette pal;
  get_active_palette(&pal);
  sync_all_themes(&pal);
  load_dynamic_css();
  set_status_msg("Applied current palette to all enabled targets");
}

enum {
  OPT_QUICKSHELL = 1,
  OPT_WAYBAR,
  OPT_HYPRPANEL,
  OPT_AGS,
  OPT_EWW,
  OPT_POLYBAR,
  OPT_SWAYNC,
  OPT_KITTY,
  OPT_FOOT,
  OPT_STARSHIP,
  OPT_HYPRLAND,
  OPT_VESKTOP,
  OPT_DISCORD_CLIENTS
};

static void on_switch_toggled(GObject *obj, GParamSpec *pspec,
                              gpointer user_data) {
  (void)pspec;
  int id = GPOINTER_TO_INT(user_data);
  gboolean active = gtk_switch_get_active(GTK_SWITCH(obj));

  switch (id) {
  case OPT_QUICKSHELL:
    g_state.cfg.quickshell = active;
    break;
  case OPT_WAYBAR:
    g_state.cfg.waybar = active;
    break;
  case OPT_HYPRPANEL:
    g_state.cfg.hyprpanel = active;
    break;
  case OPT_AGS:
    g_state.cfg.ags = active;
    break;
  case OPT_EWW:
    g_state.cfg.eww = active;
    break;
  case OPT_POLYBAR:
    g_state.cfg.polybar = active;
    break;
  case OPT_SWAYNC:
    g_state.cfg.swaync = active;
    break;
  case OPT_KITTY:
    g_state.cfg.kitty = active;
    break;
  case OPT_FOOT:
    g_state.cfg.foot = active;
    break;
  case OPT_STARSHIP:
    g_state.cfg.starship = active;
    break;
  case OPT_HYPRLAND:
    g_state.cfg.hyprland = active;
    break;
  case OPT_VESKTOP:
    g_state.cfg.vesktop = active;
    break;
  case OPT_DISCORD_CLIENTS:
    g_state.cfg.discord_clients = active;
    break;
  }
  save_settings();

  if (active) {
    Palette pal;
    char old_h[11][8];
    read_saved_palette(NULL, old_h);
    get_active_palette(&pal);

    char new_h[11][8];
    memcpy(new_h[0], pal.bg_deep, 8);
    memcpy(new_h[1], pal.bg_bar, 8);
    memcpy(new_h[2], pal.bg_card, 8);
    memcpy(new_h[3], pal.bg_elevated, 8);
    memcpy(new_h[4], pal.bg_border, 8);
    memcpy(new_h[5], pal.fg_main, 8);
    memcpy(new_h[6], pal.fg_muted1, 8);
    memcpy(new_h[7], pal.fg_muted2, 8);
    memcpy(new_h[8], pal.accent1, 8);
    memcpy(new_h[9], pal.accent2, 8);
    memcpy(new_h[10], pal.accent3, 8);

    switch (id) {
    case OPT_QUICKSHELL:
      apply_target_quickshell(&pal, old_h, new_h);
      set_status_msg("Quickshell enabled & synced");
      break;
    case OPT_WAYBAR:
      apply_target_waybar(&pal, old_h, new_h);
      set_status_msg("Waybar colors injected & synced");
      break;
    case OPT_HYPRPANEL:
      apply_target_hyprpanel(&pal);
      set_status_msg("HyprPanel theme generated & applied");
      break;
    case OPT_AGS:
      apply_target_scss_bar(
          ".config/ags", "style.scss", "@import './rehamprism-colors.scss';",
          "ags -q; nohup ags >/dev/null 2>&1 &", &pal, old_h, new_h);
      set_status_msg("AGS colors injected");
      break;
    case OPT_EWW:
      apply_target_scss_bar(
          ".config/eww", "eww.scss", "@import \"./rehamprism-colors.scss\";",
          "eww reload >/dev/null 2>&1 || true", &pal, old_h, new_h);
      set_status_msg("Eww colors injected");
      break;
    case OPT_POLYBAR:
      apply_target_polybar(&pal, old_h, new_h);
      set_status_msg("Polybar colors injected & reloaded");
      break;
    case OPT_SWAYNC:
      apply_target_swaync(&pal, old_h, new_h);
      set_status_msg("SwayNC colors injected & reloaded");
      break;
    case OPT_KITTY:
      apply_target_kitty(&pal);
      set_status_msg("Kitty colors applied");
      break;
    case OPT_FOOT:
      apply_target_foot(&pal);
      set_status_msg("Foot colors applied (new windows)");
      break;
    case OPT_STARSHIP:
      apply_target_starship(old_h, new_h);
      set_status_msg("Starship palette updated");
      break;
    case OPT_HYPRLAND:
      apply_target_hyprland(&pal);
      set_status_msg("Hyprland borders synced");
      break;
    case OPT_VESKTOP:
      apply_target_vesktop(&pal);
      set_status_msg("Vesktop system24 theme updated");
      break;
    case OPT_DISCORD_CLIENTS:
      apply_target_discord_clients(&pal);
      set_status_msg("Discord client themes updated");
      break;
    }
  } else {
    set_status_msg("Target disabled (kept existing files untouched)");
  }
}

static void focus_selected_tile(void) {
  WallItem *it = selected_item();
  if (!it)
    it = first_visible_item();
  if (it && it->child)
    gtk_widget_grab_focus(it->child);
  else if (g_state.flow)
    gtk_widget_grab_focus(g_state.flow);
}

static void apply_selected_or_first(void) {
  WallItem *it = selected_item();
  if (!it)
    it = first_visible_item();
  if (it)
    apply_item_and_quit(it);
  else
    set_status_msg("Select a wallpaper first");
}

static gboolean focus_search_idle(gpointer data) {
  (void)data;
  if (g_state.search) {
    gtk_widget_grab_focus(g_state.search);
    gtk_editable_select_region(GTK_EDITABLE(g_state.search), 0, -1);
  }
  return G_SOURCE_REMOVE;
}

// GTK4 may put focus on the text widget inside the search entry.
static gboolean search_has_focus(void) {
  if (!g_state.search || !g_state.win)
    return FALSE;
  GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(g_state.win));
  return focus && (focus == g_state.search ||
                   gtk_widget_is_ancestor(focus, g_state.search));
}

static gboolean on_key_pressed(GtkEventControllerKey *ctrl, guint keyval,
                               guint keycode, GdkModifierType state,
                               gpointer user_data) {
  (void)ctrl;
  (void)keycode;
  (void)user_data;
  const char *cur_page =
      g_state.stack ? gtk_stack_get_visible_child_name(GTK_STACK(g_state.stack))
                    : "wallpapers";
  if (keyval == GDK_KEY_Escape) {
    if (cur_page && strcmp(cur_page, "settings") == 0) {
      switch_page("wallpapers");
      return TRUE;
    }
    // Clear the search first; a second Esc closes the window.
    if (g_state.search) {
      const char *text = gtk_editable_get_text(GTK_EDITABLE(g_state.search));
      if (text && text[0] != '\0') {
        gtk_editable_set_text(GTK_EDITABLE(g_state.search), "");
        focus_selected_tile();
        return TRUE;
      }
    }
    g_atomic_int_set(&g_state.quitting, 1);
    g_application_quit(G_APPLICATION(g_state.app));
    return TRUE;
  }
  if (cur_page && strcmp(cur_page, "settings") == 0)
    return FALSE;

  GtkWidget *focus =
      g_state.win ? gtk_window_get_focus(GTK_WINDOW(g_state.win)) : NULL;
  gboolean search_focused = search_has_focus();

  // Ctrl+F jumps to the search box. "/" only works outside the search box,
  // so a slash can still be typed into a file name.
  if ((state & GDK_CONTROL_MASK) &&
      (keyval == GDK_KEY_f || keyval == GDK_KEY_F)) {
    if (!search_focused)
      g_idle_add(focus_search_idle, NULL);
    else if (g_state.search)
      gtk_editable_select_region(GTK_EDITABLE(g_state.search), 0, -1);
    return TRUE;
  }
  if (keyval == GDK_KEY_slash && !search_focused) {
    // Focus after the key event, so the slash is not typed into the box.
    g_idle_add(focus_search_idle, NULL);
    return TRUE;
  }

  if (search_focused) {
    // Arrow keys move from search into the grid
    if (keyval == GDK_KEY_Down || keyval == GDK_KEY_Up) {
      focus_selected_tile();
      return TRUE;
    }
    if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
      apply_selected_or_first();
      return TRUE;
    }
    return FALSE;
  }

  // Only handle keys inside the grid so header buttons work normally
  gboolean in_grid = (!focus || focus == g_state.flow ||
                      (g_state.flow && gtk_widget_is_ancestor(focus, g_state.flow)));
  if (!in_grid)
    return FALSE;

  // Arrows move the selection and animate the grid scroll
  if (keyval == GDK_KEY_Left) {
    move_grid_selection(-1);
    return TRUE;
  }
  if (keyval == GDK_KEY_Right) {
    move_grid_selection(1);
    return TRUE;
  }
  if (keyval == GDK_KEY_Up) {
    move_grid_selection(-g_state.grid_cols);
    return TRUE;
  }
  if (keyval == GDK_KEY_Down) {
    move_grid_selection(g_state.grid_cols);
    return TRUE;
  }
  if (keyval == GDK_KEY_Home) {
    move_grid_edge(TRUE);
    return TRUE;
  }
  if (keyval == GDK_KEY_End) {
    move_grid_edge(FALSE);
    return TRUE;
  }
  if (keyval == GDK_KEY_Page_Up) {
    move_grid_selection(-g_state.grid_cols * 2);
    return TRUE;
  }
  if (keyval == GDK_KEY_Page_Down) {
    move_grid_selection(g_state.grid_cols * 2);
    return TRUE;
  }

  // Typing inside the grid goes straight to search
  if (!(state & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK))) {
    gunichar ch = gdk_keyval_to_unicode(keyval);
    if (ch >= 0x20 && ch != 0x7f) {
      char buf[8];
      int n = g_unichar_to_utf8(ch, buf);
      buf[n] = '\0';
      const char *old =
          gtk_editable_get_text(GTK_EDITABLE(g_state.search));
      char *ntext = g_strconcat(old ? old : "", buf, NULL);
      gtk_widget_grab_focus(g_state.search);
      gtk_editable_set_text(GTK_EDITABLE(g_state.search), ntext);
      gtk_editable_set_position(GTK_EDITABLE(g_state.search), -1);
      g_free(ntext);
      return TRUE;
    }
  }

  if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) {
    apply_selected_or_first();
    return TRUE;
  }
  return FALSE;
}

static void add_section_label(GtkWidget *box, const char *title) {
  GtkWidget *lbl = gtk_label_new(title);
  gtk_widget_add_css_class(lbl, "sec-title");
  gtk_widget_set_halign(lbl, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(box), lbl);
}

static void add_toggle_row(GtkWidget *box, const char *title, const char *sub,
                           gboolean init_val, int opt_id) {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(row, "set-row");

  GtkWidget *tbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
  gtk_widget_set_hexpand(tbox, TRUE);

  GtkWidget *tlbl = gtk_label_new(title);
  gtk_widget_add_css_class(tlbl, "set-title");
  gtk_widget_set_halign(tlbl, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(tbox), tlbl);

  GtkWidget *slbl = gtk_label_new(sub);
  gtk_widget_add_css_class(slbl, "set-sub");
  gtk_widget_set_halign(slbl, GTK_ALIGN_START);
  gtk_label_set_ellipsize(GTK_LABEL(slbl), PANGO_ELLIPSIZE_MIDDLE);
  gtk_box_append(GTK_BOX(tbox), slbl);

  GtkWidget *sw = gtk_switch_new();
  gtk_widget_set_valign(sw, GTK_ALIGN_CENTER);
  gtk_switch_set_active(GTK_SWITCH(sw), init_val);
  g_signal_connect(sw, "notify::active", G_CALLBACK(on_switch_toggled),
                   GINT_TO_POINTER(opt_id));

  gtk_box_append(GTK_BOX(row), tbox);
  gtk_box_append(GTK_BOX(row), sw);
  gtk_box_append(GTK_BOX(box), row);
}

static void load_dynamic_css(void) {
  // 0=deep 1=bar 2=card 3=elevated 4=border 5=fg 6=muted1 7=muted2
  // 8=accent1 9=accent2 10=accent3
  char c[11][8] = {"#0d121a", "#10141d", "#1f2633", "#333e52", "#0d4670",
                   "#e2ecfa", "#465266", "#8896ad", "#8cc4fa", "#b8dcff",
                   "#524469"};

  char *state_path = g_build_filename(g_get_home_dir(),
                                      ".config/rehamprism/palette.state", NULL);
  char *st_txt = NULL;
  if (g_file_get_contents(state_path, &st_txt, NULL, NULL)) {
    char **lines = g_strsplit(st_txt, "\n", -1);
    int idx = 0;
    for (int i = 0; lines[i] && idx < 11; i++) {
      if (lines[i][0] == '#' && strlen(lines[i]) >= 7) {
        snprintf(c[idx], 8, "%.7s", lines[i]);
        idx++;
      }
    }
    g_strfreev(lines);
    g_free(st_txt);
  }
  g_free(state_path);

  GString *css = g_string_new(NULL);
  g_string_append_printf(
      css,
      "@define-color rp_deep %s;\n"
      "@define-color rp_bar %s;\n"
      "@define-color rp_card %s;\n"
      "@define-color rp_elev %s;\n"
      "@define-color rp_border %s;\n"
      "@define-color rp_fg %s;\n"
      "@define-color rp_muted %s;\n"
      "@define-color rp_muted2 %s;\n"
      "@define-color rp_accent %s;\n"
      "@define-color rp_accent2 %s;\n"
      "@define-color rp_accent3 %s;\n",
      c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8], c[9], c[10]);

  g_string_append(
      css,
      "window { background-color: transparent; }\n"
      ".prism-shell { background-color: @rp_deep;"
      " border: 1px solid alpha(@rp_muted, 0.22);"
      " border-radius: 0; padding: 10px; }\n"

      // Header
      ".prism-header { margin-bottom: 8px; }\n"
      "entry.prism-search { background-color: @rp_card; color: @rp_fg;"
      " border: 1px solid alpha(@rp_muted, 0.20); border-radius: 0;"
      " padding: 0 12px; min-height: 40px; font-size: 13px;"
      " box-shadow: none; outline: none;"
      " transition: border-color 150ms ease, background-color 150ms ease; }\n"
      "entry.prism-search:focus { border-color: @rp_accent;"
      " background-color: @rp_elev; }\n"
      "entry.prism-search > text { background: transparent; color: @rp_fg; }\n"
      "entry.prism-search placeholder { color: @rp_muted; }\n"
      ".search-placeholder { color: @rp_muted; font-size: 12px; }\n"

      "button.hdr-btn { background-color: @rp_card; background-image: none;"
      " color: @rp_fg; border: 1px solid alpha(@rp_muted, 0.20);"
      " border-radius: 0; padding: 0 14px; min-height: 40px; min-width: 40px;"
      " font-size: 13px; font-weight: 700; box-shadow: none;"
      " text-shadow: none; -gtk-icon-shadow: none;"
      " transition: background-color 150ms ease, border-color 150ms ease; }\n"
      "button.hdr-btn:hover { background-color: @rp_elev;"
      " border-color: alpha(@rp_accent, 0.55); }\n"
      "button.hdr-btn:active { background-color: @rp_border; }\n"
      "button.icon-btn { padding: 0; font-size: 17px; }\n"
      "button.random-btn { background-color: transparent;"
      " border-color: transparent; }\n"
      "button.random-btn:hover { background-color: transparent;"
      " border-color: transparent; opacity: 0.75; }\n"
      "button.random-btn:active { background-color: transparent;"
      " border-color: transparent; opacity: 0.55; }\n"
      "button.apply-btn { background-color: @rp_accent; background-image: none;"
      " color: @rp_deep; border: none; border-radius: 0; padding: 0 20px;"
      " min-height: 40px; font-size: 12px; font-weight: 800;"
      " letter-spacing: 0.5px; box-shadow: none; text-shadow: none; }\n"
      "button.apply-btn:hover { opacity: 0.88; }\n"
      "button.apply-btn:disabled { background-color: @rp_border;"
      " color: @rp_muted; opacity: 1.0; }\n"
      ".hdr-title { color: @rp_fg; font-size: 14px; font-weight: 800; }\n"

      // Count row
      ".section-row { padding: 0 6px 8px 6px; }\n"
      ".section-lbl { color: @rp_muted; font-size: 10px; font-weight: 800;"
      " letter-spacing: 2px; }\n"
      ".count-lbl { color: @rp_muted; font-size: 10px; font-weight: 600; }\n"

      // Grid
      "flowbox.wall-grid { background: transparent; }\n"
      "flowbox.wall-grid > flowboxchild { background: transparent;"
      " padding: 0; border: none; outline: none; border-radius: 0; }\n"
      "flowbox.wall-grid > flowboxchild:focus { outline: none; }\n"
      ".wall-card { background-color: @rp_card; border: 2px solid transparent;"
      " border-radius: 0;"
      " transition: border-color 160ms ease, background-color 160ms ease; }\n"
      "flowbox.wall-grid > flowboxchild:hover .wall-card {"
      " border-color: alpha(@rp_muted, 0.45); }\n"
      ".wall-card.card-applied { border-color: alpha(@rp_accent2, 0.50); }\n"
      ".wall-card.card-selected { border-color: @rp_accent;"
      " background-color: @rp_elev; }\n"

      ".wall-caption { background-color: alpha(@rp_deep, 0.72);"
      " padding: 8px 10px; }\n"
      ".wall-name { color: @rp_fg; font-size: 12px; font-weight: 700; }\n"

      ".applied-badge { background-color: @rp_accent; color: @rp_deep;"
      " border-radius: 0; min-width: 18px; min-height: 18px;"
      " padding: 0 5px; font-size: 11px; font-weight: 900; }\n"
      ".play-badge { color: alpha(@rp_fg, 0.90); font-size: 30px;"
      " text-shadow: 0 1px 6px alpha(@rp_deep, 0.8); }\n"
      ".empty-lbl { color: @rp_muted; font-size: 13px; }\n"

      // Footer
      ".prism-footer { padding: 6px 4px 0 4px; }\n"
      ".status-lbl { color: @rp_muted; font-size: 11px; font-weight: 600; }\n"
      ".hint-lbl { color: alpha(@rp_muted, 0.72); font-size: 10px; }\n"

      // Settings
      ".set-hint { color: @rp_muted; font-size: 11px; margin: 4px 8px 2px 8px; }\n"
      ".sec-title { color: @rp_accent; font-size: 10px; font-weight: 800;"
      " letter-spacing: 2px; margin: 14px 8px 5px 8px; }\n"
      ".set-row { background-color: @rp_card;"
      " border: 1px solid alpha(@rp_muted, 0.12); border-radius: 0;"
      " padding: 10px 14px; margin: 3px 4px;"
      " transition: border-color 150ms ease, background-color 150ms ease; }\n"
      ".set-row:hover { background-color: @rp_elev;"
      " border-color: alpha(@rp_accent, 0.35); }\n"
      ".set-title { color: @rp_fg; font-size: 12px; font-weight: 700; }\n"
      ".set-sub { color: @rp_muted; font-size: 10px; }\n"

      "switch { background-color: alpha(@rp_muted, 0.28);"
      " background-image: none; border-radius: 0; border: none;"
      " min-width: 44px; min-height: 24px; box-shadow: none;"
      " transition: background-color 150ms ease; }\n"
      "switch:checked { background-color: @rp_accent; background-image: none; }\n"
      "switch > slider { background-color: @rp_fg; background-image: none;"
      " border: none; box-shadow: none; border-radius: 0;"
      " min-width: 18px; min-height: 18px; margin: 3px; }\n"
      "switch:checked > slider { background-color: @rp_deep; }\n"

      // Tooltips and scrollbar
      "tooltip, tooltip.background, window.tooltip {"
      " background-color: @rp_elev; color: @rp_fg;"
      " border: 1px solid alpha(@rp_muted, 0.25); border-radius: 0; }\n"
      "tooltip > box, window.tooltip > box { background-color: transparent; }\n"
      "scrollbar, scrollbar.vertical { background: transparent;"
      " border: none; box-shadow: none; }\n"
      "scrollbar > range > trough { background: transparent; border: none;"
      " min-width: 8px; }\n"
      "scrollbar > range > trough > slider {"
      " background-color: alpha(@rp_muted, 0.35); background-image: none;"
      " border: none; border-radius: 0; min-width: 6px; min-height: 34px;"
      " margin: 2px 1px; }\n"
      "scrollbar > range > trough > slider:hover {"
      " background-color: alpha(@rp_muted, 0.60); }\n");

  if (!g_css_provider) {
    g_css_provider = gtk_css_provider_new();
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(), GTK_STYLE_PROVIDER(g_css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_USER + 100);
  }
  // Update the same provider instead of adding a new one
#if GTK_CHECK_VERSION(4, 12, 0)
  gtk_css_provider_load_from_string(g_css_provider, css->str);
#else
  gtk_css_provider_load_from_data(g_css_provider, css->str, -1);
#endif
  g_string_free(css, TRUE);
}

// Keep the window square and make it fit the monitor work area.
static int compute_window_side(void) {
  int side = 780;
  GdkDisplay *display = gdk_display_get_default();
  if (display) {
    GListModel *monitors = gdk_display_get_monitors(display);
    if (monitors && g_list_model_get_n_items(monitors) > 0) {
      GdkMonitor *mon = g_list_model_get_item(monitors, 0);
      if (mon) {
        GdkRectangle geo;
        gdk_monitor_get_geometry(mon, &geo);
        g_object_unref(mon);
        int max_side = MIN(geo.width, geo.height) - 80;
        if (max_side < side)
          side = max_side;
      }
    }
  }
  if (side < 420)
    side = 420;
  return side;
}

// Choose how many cards fit in one row for the current window size.
static int compute_grid_cols(int side) {
  int usable = side - 36; // shell padding and scrollbar
  int cols = (usable + GRID_GAP) / (CARD_W + GRID_GAP);
  if (cols < 1)
    cols = 1;
  if (cols > GRID_COLS)
    cols = GRID_COLS;
  return cols;
}

static void on_activate(GtkApplication *app, gpointer user_data) {
  (void)user_data;
  // Reuse the open window instead of opening another one
  if (g_state.win) {
    gtk_window_present(GTK_WINDOW(g_state.win));
    return;
  }
  g_state.app = app;
  load_settings();
  load_dynamic_css();

  GtkWidget *win = gtk_application_window_new(app);
  g_state.win = win;
  gtk_window_set_title(GTK_WINDOW(win), "RehamPrism");
  int win_side = compute_window_side();
  g_state.grid_cols = compute_grid_cols(win_side);
  gtk_window_set_default_size(GTK_WINDOW(win), win_side, win_side);
  gtk_window_set_resizable(GTK_WINDOW(win), FALSE);
  gtk_window_set_decorated(GTK_WINDOW(win), FALSE);

#ifdef HAVE_LAYER_SHELL
  gtk_layer_init_for_window(GTK_WINDOW(win));
  gtk_layer_set_layer(GTK_WINDOW(win), GTK_LAYER_SHELL_LAYER_OVERLAY);
  gtk_layer_set_keyboard_mode(GTK_WINDOW(win),
                              GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE);
  gtk_layer_set_namespace(GTK_WINDOW(win), "rehamprism");
#endif

  GtkEventController *kctrl = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(kctrl, GTK_PHASE_CAPTURE);
  g_signal_connect(kctrl, "key-pressed", G_CALLBACK(on_key_pressed), NULL);
  gtk_widget_add_controller(win, kctrl);

  GtkWidget *root_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_widget_add_css_class(root_box, "prism-shell");
  gtk_window_set_child(GTK_WINDOW(win), root_box);

  // ---------- Header ----------
  GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_add_css_class(hdr, "prism-header");
  gtk_box_append(GTK_BOX(root_box), hdr);

  GtkWidget *back_btn = gtk_button_new_with_label("← Back");
  g_state.hdr_back_btn = back_btn;
  gtk_widget_add_css_class(back_btn, "hdr-btn");
  gtk_widget_set_visible(back_btn, FALSE);
  g_signal_connect(back_btn, "clicked", G_CALLBACK(on_back_clicked), NULL);
  gtk_box_append(GTK_BOX(hdr), back_btn);

  GtkWidget *stitle = gtk_label_new("Theme Sync Settings");
  g_state.hdr_settings_title = stitle;
  gtk_widget_add_css_class(stitle, "hdr-title");
  gtk_widget_set_hexpand(stitle, TRUE);
  gtk_widget_set_halign(stitle, GTK_ALIGN_CENTER);
  gtk_widget_set_visible(stitle, FALSE);
  gtk_box_append(GTK_BOX(hdr), stitle);

  GtkWidget *apply_btn = gtk_button_new_with_label("Apply Now");
  g_state.hdr_apply_btn = apply_btn;
  gtk_widget_add_css_class(apply_btn, "apply-btn");
  gtk_widget_set_visible(apply_btn, FALSE);
  g_signal_connect(apply_btn, "clicked", G_CALLBACK(on_apply_now_clicked),
                   NULL);
  gtk_box_append(GTK_BOX(hdr), apply_btn);

  GtkWidget *search = gtk_search_entry_new();
  g_state.search = search;
  gtk_widget_add_css_class(search, "prism-search");
  gtk_widget_set_hexpand(search, TRUE);

  // GTK 4.10 added a placeholder API. Older versions get a label overlay.
  GtkWidget *search_box = gtk_overlay_new();
  gtk_widget_set_hexpand(search_box, TRUE);
  gtk_overlay_set_child(GTK_OVERLAY(search_box), search);
#if GTK_CHECK_VERSION(4, 10, 0)
  gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(search),
                                        "Search wallpapers…");
#else
  GtkWidget *placeholder = gtk_label_new("Search wallpapers…");
  gtk_widget_add_css_class(placeholder, "search-placeholder");
  gtk_widget_set_halign(placeholder, GTK_ALIGN_START);
  gtk_widget_set_valign(placeholder, GTK_ALIGN_CENTER);
  gtk_widget_set_margin_start(placeholder, 34);
  gtk_widget_set_can_target(placeholder, FALSE);
  gtk_overlay_add_overlay(GTK_OVERLAY(search_box), placeholder);
  g_state.search_placeholder = placeholder;
  gtk_widget_set_tooltip_text(search, "Search wallpapers…");
#endif
  g_signal_connect(search, "changed", G_CALLBACK(on_search_changed), NULL);
  gtk_box_append(GTK_BOX(hdr), search_box);

  GtkWidget *random_btn = gtk_button_new();
  g_state.hdr_random_btn = random_btn;
  gtk_widget_add_css_class(random_btn, "hdr-btn");
  gtk_widget_add_css_class(random_btn, "icon-btn");
  gtk_widget_add_css_class(random_btn, "random-btn");
  GtkWidget *shuffle_icon = gtk_drawing_area_new();
  gtk_widget_set_size_request(shuffle_icon, 16, 16);
  gtk_widget_set_can_target(shuffle_icon, FALSE);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(shuffle_icon),
                                 draw_shuffle_icon, NULL, NULL);
  gtk_button_set_child(GTK_BUTTON(random_btn), shuffle_icon);
  gtk_widget_set_tooltip_text(random_btn, "Random wallpaper");
  g_signal_connect(random_btn, "clicked", G_CALLBACK(on_random_clicked), NULL);
  gtk_box_append(GTK_BOX(hdr), random_btn);

  GtkWidget *applysel_btn = gtk_button_new_with_label("Apply");
  g_state.hdr_apply_sel_btn = applysel_btn;
  gtk_widget_add_css_class(applysel_btn, "apply-btn");
  gtk_widget_set_tooltip_text(applysel_btn, "Apply selected wallpaper");
  gtk_widget_set_sensitive(applysel_btn, FALSE);
  g_signal_connect(applysel_btn, "clicked",
                   G_CALLBACK(on_apply_selected_clicked), NULL);
  gtk_box_append(GTK_BOX(hdr), applysel_btn);

  GtkWidget *gear_btn = gtk_button_new_with_label("⚙");
  g_state.hdr_gear_btn = gear_btn;
  gtk_widget_add_css_class(gear_btn, "hdr-btn");
  gtk_widget_add_css_class(gear_btn, "icon-btn");
  gtk_widget_set_tooltip_text(gear_btn, "Theme Sync Settings");
  g_signal_connect(gear_btn, "clicked", G_CALLBACK(on_gear_clicked), NULL);
  gtk_box_append(GTK_BOX(hdr), gear_btn);

  // ---------- Pages ----------
  GtkWidget *stack = gtk_stack_new();
  g_state.stack = stack;
  gtk_stack_set_transition_type(GTK_STACK(stack),
                                GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
  gtk_stack_set_transition_duration(GTK_STACK(stack), 180);
  gtk_widget_set_vexpand(stack, TRUE);
  gtk_box_append(GTK_BOX(root_box), stack);

  GtkWidget *wall_page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

  GtkWidget *srow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_add_css_class(srow, "section-row");
  GtkWidget *slbl = gtk_label_new("WALLPAPERS");
  gtk_widget_add_css_class(slbl, "section-lbl");
  gtk_widget_set_halign(slbl, GTK_ALIGN_START);
  gtk_widget_set_hexpand(slbl, TRUE);
  gtk_box_append(GTK_BOX(srow), slbl);

  GtkWidget *count_lbl = gtk_label_new("");
  g_state.count_lbl = count_lbl;
  gtk_widget_add_css_class(count_lbl, "count-lbl");
  gtk_widget_set_halign(count_lbl, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(srow), count_lbl);
  gtk_box_append(GTK_BOX(wall_page), srow);

  GtkWidget *scroll = gtk_scrolled_window_new();
  g_state.scroll = scroll;
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(scroll, TRUE);

  GtkWidget *flow = gtk_flow_box_new();
  g_state.flow = flow;
  gtk_widget_add_css_class(flow, "wall-grid");
  gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_SINGLE);
  gtk_flow_box_set_activate_on_single_click(GTK_FLOW_BOX(flow), FALSE);
  gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), TRUE);
  gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(flow),
                                         g_state.grid_cols);
  gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow),
                                         g_state.grid_cols);
  gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), GRID_GAP);
  gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), GRID_GAP);
  gtk_flow_box_set_filter_func(GTK_FLOW_BOX(flow), flow_filter_child, NULL,
                               NULL);
  // Size the grid to its content instead of stretching the last row
  gtk_widget_set_vexpand(flow, FALSE);
  gtk_widget_set_valign(flow, GTK_ALIGN_START);
  g_signal_connect(flow, "selected-children-changed",
                   G_CALLBACK(on_flow_selection_changed), NULL);
  g_signal_connect(flow, "child-activated", G_CALLBACK(on_tile_activated),
                   NULL);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), flow);

  // Friendly message when the search finds nothing
  GtkWidget *scroll_overlay = gtk_overlay_new();
  gtk_widget_set_vexpand(scroll_overlay, TRUE);
  gtk_overlay_set_child(GTK_OVERLAY(scroll_overlay), scroll);
  GtkWidget *no_results = gtk_label_new("No wallpapers match your search");
  g_state.empty_lbl = no_results;
  gtk_widget_add_css_class(no_results, "empty-lbl");
  gtk_widget_set_can_target(no_results, FALSE);
  gtk_widget_set_halign(no_results, GTK_ALIGN_CENTER);
  gtk_widget_set_valign(no_results, GTK_ALIGN_CENTER);
  gtk_widget_set_visible(no_results, FALSE);
  gtk_overlay_add_overlay(GTK_OVERLAY(scroll_overlay), no_results);
  gtk_box_append(GTK_BOX(wall_page), scroll_overlay);
  gtk_stack_add_named(GTK_STACK(stack), wall_page, "wallpapers");

  if (g_state.items->len == 0) {
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    GtkWidget *empty = gtk_label_new(
        "No wallpapers found.\nAdd folders to ~/.config/rehamprism/dirs.txt");
    gtk_widget_add_css_class(empty, "empty-lbl");
    gtk_widget_set_halign(empty, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(empty, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(empty, 40);
    gtk_widget_set_margin_bottom(empty, 40);
    GtkWidget *ec = gtk_flow_box_child_new();
    gtk_flow_box_child_set_child(GTK_FLOW_BOX_CHILD(ec), empty);
    gtk_flow_box_append(GTK_FLOW_BOX(flow), ec);
  } else {
    g_state.pool = g_thread_pool_new(thumb_task_func, NULL, 4, FALSE, NULL);
    for (guint i = 0; i < g_state.items->len; i++) {
      WallItem *it = g_ptr_array_index(g_state.items, i);

      GtkWidget *child = gtk_flow_box_child_new();
      it->child = child;
      g_object_set_data(G_OBJECT(child), "wall-item", it);
      gtk_widget_set_tooltip_text(child, it->name);

      GtkWidget *card = gtk_overlay_new();
      it->card = card;
      gtk_widget_add_css_class(card, "wall-card");
      gboolean is_current =
          g_state.current_wallpaper &&
          strcmp(it->path, g_state.current_wallpaper) == 0;
      if (is_current)
        gtk_widget_add_css_class(card, "card-applied");
      gtk_widget_set_overflow(card, GTK_OVERFLOW_HIDDEN);
      gtk_widget_set_size_request(card, CARD_W, CARD_H);
      gtk_widget_set_hexpand(card, TRUE);
      gtk_widget_set_vexpand(card, FALSE);

      GtkWidget *pic =
          file_non_empty(it->thumb) ? gtk_picture_new_for_filename(it->thumb)
                                    : gtk_picture_new();
      it->pic = pic;
#if GTK_CHECK_VERSION(4, 8, 0)
      gtk_picture_set_content_fit(GTK_PICTURE(pic), GTK_CONTENT_FIT_COVER);
#else
      gtk_picture_set_keep_aspect_ratio(GTK_PICTURE(pic), TRUE);
#endif
      gtk_picture_set_can_shrink(GTK_PICTURE(pic), TRUE);
      gtk_widget_set_hexpand(pic, TRUE);
      gtk_widget_set_vexpand(pic, TRUE);
      gtk_widget_set_can_target(pic, FALSE);
      gtk_overlay_set_child(GTK_OVERLAY(card), pic);

      GtkWidget *cap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
      gtk_widget_add_css_class(cap, "wall-caption");
      gtk_widget_set_can_target(cap, FALSE);
      gtk_widget_set_valign(cap, GTK_ALIGN_END);
      gtk_widget_set_hexpand(cap, TRUE);

      GtkWidget *name_lbl = gtk_label_new(it->name);
      gtk_widget_add_css_class(name_lbl, "wall-name");
      gtk_label_set_ellipsize(GTK_LABEL(name_lbl), PANGO_ELLIPSIZE_END);
      gtk_label_set_single_line_mode(GTK_LABEL(name_lbl), TRUE);
      gtk_label_set_xalign(GTK_LABEL(name_lbl), 0.0f);
      gtk_widget_set_halign(name_lbl, GTK_ALIGN_FILL);
      gtk_box_append(GTK_BOX(cap), name_lbl);
      gtk_overlay_add_overlay(GTK_OVERLAY(card), cap);

      if (it->is_video || it->is_gif) {
        GtkWidget *play = gtk_label_new("▶");
        gtk_widget_add_css_class(play, "play-badge");
        gtk_widget_set_can_target(play, FALSE);
        gtk_widget_set_halign(play, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(play, GTK_ALIGN_CENTER);
        gtk_overlay_add_overlay(GTK_OVERLAY(card), play);
      }

      GtkWidget *applied = gtk_label_new("✓");
      gtk_widget_add_css_class(applied, "applied-badge");
      gtk_widget_set_can_target(applied, FALSE);
      gtk_label_set_xalign(GTK_LABEL(applied), 0.5f);
      gtk_widget_set_halign(applied, GTK_ALIGN_START);
      gtk_widget_set_valign(applied, GTK_ALIGN_START);
      gtk_widget_set_margin_top(applied, 7);
      gtk_widget_set_margin_start(applied, 7);
      gtk_widget_set_visible(applied, is_current);
      gtk_overlay_add_overlay(GTK_OVERLAY(card), applied);

      gtk_flow_box_child_set_child(GTK_FLOW_BOX_CHILD(child), card);
      gtk_flow_box_append(GTK_FLOW_BOX(flow), child);

      if (!file_non_empty(it->thumb))
        g_thread_pool_push(g_state.pool, it, NULL);
    }

    WallItem *target = first_visible_item();
    if (g_state.current_wallpaper) {
      for (guint i = 0; i < g_state.items->len; i++) {
        WallItem *it = g_ptr_array_index(g_state.items, i);
        if (strcmp(it->path, g_state.current_wallpaper) == 0) {
          target = it;
          break;
        }
      }
    }
    if (target)
      select_wall_item(target, FALSE);
  }
  update_count_label();

  // ---------- Settings ----------
  GtkWidget *set_scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(set_scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(set_scroll, TRUE);

  GtkWidget *set_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_margin_start(set_box, 18);
  gtk_widget_set_margin_end(set_box, 18);
  gtk_widget_set_margin_top(set_box, 2);
  gtk_widget_set_margin_bottom(set_box, 10);

  GtkWidget *set_hint =
      gtk_label_new("Choose which apps receive the current wallpaper palette.");
  gtk_widget_add_css_class(set_hint, "set-hint");
  gtk_widget_set_halign(set_hint, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(set_box), set_hint);

  add_section_label(set_box, "STATUS BARS");
  add_toggle_row(set_box, "Quickshell", "~/.config/quickshell/shell.qml",
                 g_state.cfg.quickshell, OPT_QUICKSHELL);
  add_toggle_row(set_box, "Waybar",
                 "~/.config/waybar/style.css (full bar color override)",
                 g_state.cfg.waybar, OPT_WAYBAR);
  add_toggle_row(set_box, "HyprPanel",
                 "~/.config/hyprpanel/rehamprism-theme.json",
                 g_state.cfg.hyprpanel, OPT_HYPRPANEL);
  add_toggle_row(set_box, "AGS / Astal", "~/.config/ags/rehamprism-colors.scss",
                 g_state.cfg.ags, OPT_AGS);
  add_toggle_row(set_box, "Eww", "~/.config/eww/rehamprism-colors.scss",
                 g_state.cfg.eww, OPT_EWW);
  add_toggle_row(set_box, "Polybar", "~/.config/polybar/rehamprism-colors.ini",
                 g_state.cfg.polybar, OPT_POLYBAR);
  add_toggle_row(set_box, "SwayNC", "~/.config/swaync/rehamprism-colors.css",
                 g_state.cfg.swaync, OPT_SWAYNC);

  add_section_label(set_box, "TERMINAL & WINDOW MANAGER");
  add_toggle_row(set_box, "Kitty", "~/.config/kitty/colors.conf (live reload)",
                 g_state.cfg.kitty, OPT_KITTY);
  add_toggle_row(set_box, "Foot", "~/.config/foot/foot.ini (new windows)",
                 g_state.cfg.foot, OPT_FOOT);
  add_toggle_row(set_box, "Starship", "~/.config/starship.toml",
                 g_state.cfg.starship, OPT_STARSHIP);
  add_toggle_row(set_box, "Hyprland Borders",
                 "~/.config/hypr/rehamprism-colors.conf", g_state.cfg.hyprland,
                 OPT_HYPRLAND);

  add_section_label(set_box, "DISCORD THEMES");
  add_toggle_row(set_box, "Vesktop (system24)",
                 "~/.config/vesktop/themes/system24.theme.css",
                 g_state.cfg.vesktop, OPT_VESKTOP);
  add_toggle_row(set_box, "Vencord / BetterDiscord / Equicord",
                 "Auto-sync rehamprism-system24.theme.css",
                 g_state.cfg.discord_clients, OPT_DISCORD_CLIENTS);

  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(set_scroll), set_box);
  gtk_stack_add_named(GTK_STACK(stack), set_scroll, "settings");

  // ---------- Footer ----------
  GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_add_css_class(footer, "prism-footer");
  gtk_box_append(GTK_BOX(root_box), footer);

  GtkWidget *status_lbl = gtk_label_new("");
  g_state.status_lbl = status_lbl;
  gtk_widget_add_css_class(status_lbl, "status-lbl");
  gtk_widget_set_halign(status_lbl, GTK_ALIGN_START);
  gtk_widget_set_hexpand(status_lbl, TRUE);
  gtk_label_set_ellipsize(GTK_LABEL(status_lbl), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign(GTK_LABEL(status_lbl), 0.0f);
  gtk_box_append(GTK_BOX(footer), status_lbl);

  GtkWidget *hint_lbl =
      gtk_label_new("Click to select · Double-click or Enter · / to search");
  g_state.hint_lbl = hint_lbl;
  gtk_widget_add_css_class(hint_lbl, "hint-lbl");
  gtk_widget_set_halign(hint_lbl, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(footer), hint_lbl);

  gtk_stack_set_visible_child_name(GTK_STACK(stack), "wallpapers");
  show_default_status();

  gtk_window_present(GTK_WINDOW(win));
  g_idle_add(scroll_to_selected_idle, NULL);
  if (g_state.search)
    gtk_widget_grab_focus(g_state.search);
}

int main(int argc, char **argv) {
  // Keep the X11 WM class equal to the desktop app ID.
  g_set_prgname("dev.reham.prism");
  if (argc >= 2 &&
      (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
    g_print("RehamPrism %s\n"
            "Usage: rehamprism [OPTION] [DIRECTORY]\n"
            "  --restore   re-apply the last wallpaper and exit\n"
            "  --version   print the version and exit\n"
            "  --help      show this help and exit\n"
            "  DIRECTORY   load wallpapers from this folder for one run\n",
            RP_VERSION);
    return 0;
  }
  if (argc >= 2 && strcmp(argv[1], "--version") == 0) {
    g_print("RehamPrism %s\n", RP_VERSION);
    return 0;
  }

  load_settings();
  load_current_wallpaper();

  if (argc >= 2 && strcmp(argv[1], "--restore") == 0) {
    char *last_file = g_build_filename(
        g_get_home_dir(), ".config/rehamprism/last_wallpaper", NULL);
    char *wp = NULL;
    if (g_file_get_contents(last_file, &wp, NULL, NULL)) {
      g_strstrip(wp);
      if (wp[0] != '\0' && g_file_test(wp, G_FILE_TEST_EXISTS)) {
        char ext[16] = {0};
        gboolean vid = has_ext(wp, VID_EXTS, ext, sizeof(ext));
        apply_wallpaper_media(wp, NULL, vid, FALSE);
      }
      g_free(wp);
    }
    g_free(last_file);
    return 0;
  }

  const char *override_dir = (argc >= 2 && argv[1][0] != '-') ? argv[1] : NULL;
  load_all_wallpapers(override_dir);

  GtkApplication *app =
      gtk_application_new("dev.reham.prism", RP_APP_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
  int st = g_application_run(G_APPLICATION(app), 1, argv);
  g_atomic_int_set(&g_state.quitting, 1);
  if (g_state.pool)
    g_thread_pool_free(g_state.pool, TRUE, TRUE);
  g_object_unref(app);
  return st;
}
