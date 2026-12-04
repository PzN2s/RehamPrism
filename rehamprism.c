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
#include <fcntl.h>

// Older GLib releases use the deprecated name for the default flags.
#if GLIB_CHECK_VERSION(2, 74, 0)
#define RP_APP_FLAGS G_APPLICATION_DEFAULT_FLAGS
#else
#define RP_APP_FLAGS G_APPLICATION_FLAGS_NONE
#endif

#define RP_VERSION "1.1.3"

#define GRID_COLS 5
#define GRID_GAP 10
#define CHILD_PAD 2
#define CARD_W 192
#define CARD_H 108
#define THUMB_W 680
#define THUMB_H 380
#define MAX_PIX 4096
#define K_CLUSTERS 6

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

typedef struct {
  char *path;
  char *name;
  char *thumb;
  char *ext;
  char *dims;
  gboolean meta_loaded;
  gboolean meta_probing;
  gboolean is_video;
  gboolean is_gif;
  gboolean is_fav;
  gboolean has_pal;
  Palette cached_pal;
  GtkWidget *child;
  GtkWidget *card;
  GtkWidget *pic;
  GtkWidget *fav_badge;
  gint ref_count;
} WallItem;

// Forward declarations for reference counting functions
static void wall_item_ref(WallItem *it);
static void wall_item_unref(WallItem *it);
static void free_wall_item(WallItem *it);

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
  gboolean ghostty;
  gboolean alacritty;
  gboolean wezterm;
  gboolean starship;
  gboolean hyprland;
  gboolean niri;
  gboolean sway;
  gboolean rofi;
  gboolean wofi;
  gboolean fuzzel;
  gboolean hyprlock;
  gboolean notif;
  gboolean gtk34;
  gboolean pywalfox;
  gboolean neovim;
  gboolean btop;
  gboolean yazi;
  gboolean cava;
  gboolean vesktop;
  gboolean discord_clients;
  gboolean hook;
  gboolean light_mode;
  char transition[16];
} Settings;

typedef struct {
  GtkApplication *app;
  GtkWidget *win;
  GtkWidget *stack;
  GtkWidget *search;
  GtkWidget *search_placeholder;
  GtkWidget *top_pin_btn;
  GtkWidget *pin_icon_area;
  gboolean cur_is_fav;
  GtkWidget *top_info_lbl;
  GtkWidget *pos_lbl;
  GtkWidget *swatch_area;
  GtkWidget *accent_hex_lbl;
  GtkWidget *status_lbl;
  GtkWidget *hint_lbl;
  GtkWidget *ftr_filters_box;
  GtkWidget *filter_btns[4];
  GtkWidget *ftr_actions_box;
  GtkWidget *ftr_gear_btn;
  GtkWidget *ftr_apply_btn;
  GtkWidget *empty_lbl;
  GtkWidget *scroll;
  GtkWidget *flow;
  GPtrArray *items;
  GHashTable *favs;
  GThreadPool *pool;
  Settings cfg;
  Palette preview_pal;
  gboolean has_preview_pal;
  WallItem *prev_selected;
  int filter_mode;
  char current_filter[256];
  int grid_cols;
  int monitor_fps;
  char *current_wallpaper;
  volatile gint quitting;
} AppState;

static AppState g_state = {.monitor_fps = 60,
                           .cfg = {.quickshell = TRUE,
                                   .waybar = FALSE,
                                   .hyprpanel = FALSE,
                                   .ags = FALSE,
                                   .eww = FALSE,
                                   .polybar = FALSE,
                                   .swaync = FALSE,
                                   .kitty = FALSE,
                                   .foot = FALSE,
                                   .ghostty = FALSE,
                                   .alacritty = FALSE,
                                   .wezterm = FALSE,
                                   .starship = TRUE,
                                   .hyprland = TRUE,
                                   .niri = FALSE,
                                   .sway = FALSE,
                                   .rofi = FALSE,
                                   .wofi = FALSE,
                                   .fuzzel = FALSE,
                                   .hyprlock = FALSE,
                                   .notif = FALSE,
                                   .gtk34 = FALSE,
                                   .pywalfox = FALSE,
                                   .neovim = FALSE,
                                   .btop = FALSE,
                                   .yazi = FALSE,
                                   .cava = FALSE,
                                   .vesktop = TRUE,
                                   .discord_clients = FALSE,
                                   .hook = TRUE,
                                   .light_mode = FALSE,
                                   .transition = "wave"}};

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

static const char *TRANSITION_MODES[] = {"wave",  "grow", "wipe",
                                         "outer", "fade", "random", NULL};

static const char *sanitize_transition(const char *t) {
  if (!t || t[0] == '\0')
    return "wave";
  for (int i = 0; TRANSITION_MODES[i]; i++) {
    if (strcasecmp(t, TRANSITION_MODES[i]) == 0)
      return TRANSITION_MODES[i];
  }
  return "wave";
}

static void load_settings(void) {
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
      const char *val = eq + 1;
      gboolean v = (atoi(val) != 0);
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
      else if (strcmp(k, "ghostty") == 0)
        g_state.cfg.ghostty = v;
      else if (strcmp(k, "alacritty") == 0)
        g_state.cfg.alacritty = v;
      else if (strcmp(k, "wezterm") == 0)
        g_state.cfg.wezterm = v;
      else if (strcmp(k, "starship") == 0)
        g_state.cfg.starship = v;
      else if (strcmp(k, "hyprland") == 0)
        g_state.cfg.hyprland = v;
      else if (strcmp(k, "niri") == 0)
        g_state.cfg.niri = v;
      else if (strcmp(k, "sway") == 0)
        g_state.cfg.sway = v;
      else if (strcmp(k, "vesktop") == 0)
        g_state.cfg.vesktop = v;
      else if (strcmp(k, "discord_clients") == 0)
        g_state.cfg.discord_clients = v;
      else if (strcmp(k, "rofi") == 0)
        g_state.cfg.rofi = v;
      else if (strcmp(k, "wofi") == 0)
        g_state.cfg.wofi = v;
      else if (strcmp(k, "fuzzel") == 0)
        g_state.cfg.fuzzel = v;
      else if (strcmp(k, "hyprlock") == 0)
        g_state.cfg.hyprlock = v;
      else if (strcmp(k, "notif") == 0)
        g_state.cfg.notif = v;
      else if (strcmp(k, "gtk34") == 0)
        g_state.cfg.gtk34 = v;
      else if (strcmp(k, "pywalfox") == 0)
        g_state.cfg.pywalfox = v;
      else if (strcmp(k, "neovim") == 0)
        g_state.cfg.neovim = v;
      else if (strcmp(k, "btop") == 0)
        g_state.cfg.btop = v;
      else if (strcmp(k, "yazi") == 0)
        g_state.cfg.yazi = v;
      else if (strcmp(k, "cava") == 0)
        g_state.cfg.cava = v;
      else if (strcmp(k, "hook") == 0)
        g_state.cfg.hook = v;
      else if (strcmp(k, "light_mode") == 0)
        g_state.cfg.light_mode = v;
      else if (strcmp(k, "transition") == 0)
        snprintf(g_state.cfg.transition, sizeof(g_state.cfg.transition), "%s",
                 sanitize_transition(val));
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
      "quickshell=%d\nwaybar=%d\nhyprpanel=%d\nags=%d\neww=%d\npolybar=%d\n"
      "swaync=%d\nkitty=%d\nfoot=%d\nghostty=%d\nalacritty=%d\nwezterm=%d\n"
      "starship=%d\nhyprland=%d\nniri=%d\nsway=%d\nrofi=%d\nwofi=%d\n"
      "fuzzel=%d\nhyprlock=%d\nnotif=%d\ngtk34=%d\npywalfox=%d\nneovim=%d\n"
      "btop=%d\nyazi=%d\ncava=%d\nvesktop=%d\ndiscord_clients=%d\nhook=%d\n"
      "light_mode=%d\ntransition=%s\n",
      g_state.cfg.quickshell ? 1 : 0, g_state.cfg.waybar ? 1 : 0,
      g_state.cfg.hyprpanel ? 1 : 0, g_state.cfg.ags ? 1 : 0,
      g_state.cfg.eww ? 1 : 0, g_state.cfg.polybar ? 1 : 0,
      g_state.cfg.swaync ? 1 : 0, g_state.cfg.kitty ? 1 : 0,
      g_state.cfg.foot ? 1 : 0, g_state.cfg.ghostty ? 1 : 0,
      g_state.cfg.alacritty ? 1 : 0, g_state.cfg.wezterm ? 1 : 0,
      g_state.cfg.starship ? 1 : 0, g_state.cfg.hyprland ? 1 : 0,
      g_state.cfg.niri ? 1 : 0, g_state.cfg.sway ? 1 : 0,
      g_state.cfg.rofi ? 1 : 0, g_state.cfg.wofi ? 1 : 0,
      g_state.cfg.fuzzel ? 1 : 0, g_state.cfg.hyprlock ? 1 : 0,
      g_state.cfg.notif ? 1 : 0, g_state.cfg.gtk34 ? 1 : 0,
      g_state.cfg.pywalfox ? 1 : 0, g_state.cfg.neovim ? 1 : 0,
      g_state.cfg.btop ? 1 : 0, g_state.cfg.yazi ? 1 : 0,
      g_state.cfg.cava ? 1 : 0, g_state.cfg.vesktop ? 1 : 0,
      g_state.cfg.discord_clients ? 1 : 0, g_state.cfg.hook ? 1 : 0,
      g_state.cfg.light_mode ? 1 : 0,
      sanitize_transition(g_state.cfg.transition));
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

  double sat_sum = 0.0, luma_sum = 0.0;
  int colorful_cnt = 0;
  double dark_sin = 0.0, dark_cos = 0.0, dark_w = 0.0;

  for (int i = 0; i < npix; i++) {
    double h, s, l;
    rgb_to_hsl(pr[i], pg[i], pb[i], &h, &s, &l);
    sat_sum += s;
    luma_sum += l;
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
  double avg_luma = npix > 0 ? (luma_sum / npix) : 0.2;
  double colorful_ratio = npix > 0 ? ((double)colorful_cnt / npix) : 0.0;
  gboolean use_light = (g_state.cfg.light_mode && avg_luma > 0.60);

  if (npix == 0 || colorful_ratio < 0.055 || avg_sat < 0.075) {
    pal->is_mono = TRUE;
    if (use_light) {
      snprintf(pal->bg_deep, 8, "#f4f4f6");
      snprintf(pal->bg_bar, 8, "#eaecef");
      snprintf(pal->bg_card, 8, "#dfe2e7");
      snprintf(pal->bg_elevated, 8, "#cfd4dc");
      snprintf(pal->bg_border, 8, "#bcc2cd");
      snprintf(pal->fg_main, 8, "#16181d");
      snprintf(pal->fg_muted1, 8, "#747b89");
      snprintf(pal->fg_muted2, 8, "#525866");
      snprintf(pal->accent1, 8, "#1e2028");
      snprintf(pal->accent2, 8, "#454a57");
      snprintf(pal->accent3, 8, "#0d0e12");
      populate_harmonious_ansi(pal);
      g_free(pr); g_free(pg); g_free(pb);
      return;
    }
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
  if (use_light) {
    double ls = fmin(0.18, bg_s);
    hsl_to_hex(base_h, ls, 0.955, pal->bg_deep);
    hsl_to_hex(base_h, ls, 0.920, pal->bg_bar);
    hsl_to_hex(base_h, ls, 0.865, pal->bg_card);
    hsl_to_hex(base_h, ls, 0.785, pal->bg_elevated);
    hsl_to_hex(base_h, ls, 0.720, pal->bg_border);

    hsl_to_hex(base_h, 0.14, 0.120, pal->fg_main);
    hsl_to_hex(base_h, ls, 0.500, pal->fg_muted1);
    hsl_to_hex(base_h, ls, 0.360, pal->fg_muted2);

    hsl_to_hex(h1, CLAMP(s1, 0.45, 0.82), 0.440, pal->accent1);
    hsl_to_hex(h2, CLAMP(s2, 0.40, 0.78), 0.480, pal->accent2);
    hsl_to_hex(h1, fmin(0.68, s1), 0.350, pal->accent3);
  } else {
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
  }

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

static gboolean is_writable_or_new(const char *path) {
  if (!path)
    return FALSE;
  if (!g_file_test(path, G_FILE_TEST_EXISTS) &&
      !g_file_test(path, G_FILE_TEST_IS_SYMLINK))
    return TRUE;
  return access(path, W_OK) == 0;
}

static void ensure_line_prefix(const char *file_path, const char *marker,
                               const char *prefix_line,
                               const char *fallback_content) {
  char *txt = NULL;
  if (!g_file_get_contents(file_path, &txt, NULL, NULL)) {
    if (fallback_content && is_writable_or_new(file_path))
      g_file_set_contents(file_path, fallback_content, -1, NULL);
    return;
  }
  if (!strstr(txt, marker) && is_writable_or_new(file_path)) {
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

static void ensure_line_at_end(const char *file_path, const char *marker,
                               const char *line) {
  if (!is_writable_or_new(file_path))
    return;
  char *txt = NULL;
  if (!g_file_get_contents(file_path, &txt, NULL, NULL))
    return;

  GString *out = g_string_new("");
  char **lines = g_strsplit(txt, "\n", -1);
  for (int i = 0; lines[i]; i++) {
    if (strstr(lines[i], marker))
      continue;
    g_string_append(out, lines[i]);
    g_string_append_c(out, '\n');
  }
  g_strfreev(lines);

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
      if (fgets(comm, sizeof(comm), f2))
        comm[strcspn(comm, "\n")] = 0;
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

static void signal_proc_like(const char *target, int sig) {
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
      if (fgets(comm, sizeof(comm), f2))
        comm[strcspn(comm, "\n")] = 0;
      fclose(f2);
    }

    if (proc_matches(comm, cmdline, target))
      kill(pid, sig);
  }
  closedir(d);
}

static void kill_proc_like(const char *target) {
  signal_proc_like(target, SIGKILL);
}

static void touch_file(const char *path) {
  if (!path || !is_writable_or_new(path))
    return;
  if (g_file_test(path, G_FILE_TEST_EXISTS))
    utimensat(AT_FDCWD, path, NULL, 0);
}

static char *build_discord_vars(const Palette *pal) {
  const char *online_c = pal->is_mono ? "#d4d4dc" : pal->ansi_green;
  const char *dnd_c = pal->is_mono ? "#a1a1aa" : pal->ansi_red;
  const char *idle_c = pal->is_mono ? "#e4e4e7" : pal->ansi_yellow;

  return g_strdup_printf(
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


}

static void write_discord_system24(const char *css_path, const Palette *pal) {
  char *dir = g_path_get_dirname(css_path);
  g_mkdir_with_parents(dir, 0755);
  g_free(dir);

  char *root_vars = build_discord_vars(pal);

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

static void write_discord_quickcss(const char *css_path, const Palette *pal) {
  char *dir = g_path_get_dirname(css_path);
  g_mkdir_with_parents(dir, 0755);
  g_free(dir);

  char *vars = build_discord_vars(pal);
  char *css = g_strdup_printf("/* RehamPrism Dynamic QuickCSS */\n%s", vars);
  g_file_set_contents(css_path, css, -1, NULL);
  g_free(css);
  g_free(vars);
}

static int update_quickshell_dir(const char *dir_path, int depth,
                                 char old_h[11][8], char new_h[11][8]) {
  if (depth > 4)
    return 0;
  GDir *d = g_dir_open(dir_path, 0, NULL);
  if (!d)
    return 0;
  int changed = 0;
  const char *name;
  while ((name = g_dir_read_name(d)) != NULL) {
    if (name[0] == '.')
      continue;
    char *full = g_build_filename(dir_path, name, NULL);
    if (g_file_test(full, G_FILE_TEST_IS_DIR)) {
      changed += update_quickshell_dir(full, depth + 1, old_h, new_h);
    } else if (g_str_has_suffix(name, ".qml") && is_writable_or_new(full)) {
      char *txt = NULL;
      if (g_file_get_contents(full, &txt, NULL, NULL)) {
        char *updated = replace_ci_multi(txt, old_h, new_h);
        if (strcmp(updated, txt) != 0) {
          g_file_set_contents(full, updated, -1, NULL);
          changed++;
        }
        g_free(updated);
        g_free(txt);
      }
    }
    g_free(full);
  }
  g_dir_close(d);
  return changed;
}

static gboolean quickshell_has_color(const char *dir_path, const char *color,
                                     int depth) {
  if (depth > 4)
    return FALSE;
  GDir *d = g_dir_open(dir_path, 0, NULL);
  if (!d)
    return FALSE;
  gboolean found = FALSE;
  const char *name;
  while (!found && (name = g_dir_read_name(d)) != NULL) {
    if (name[0] == '.')
      continue;
    char *full = g_build_filename(dir_path, name, NULL);
    if (g_file_test(full, G_FILE_TEST_IS_DIR)) {
      found = quickshell_has_color(full, color, depth + 1);
    } else if (g_str_has_suffix(name, ".qml")) {
      char *txt = NULL;
      if (g_file_get_contents(full, &txt, NULL, NULL)) {
        found = strcasestr(txt, color) != NULL;
        g_free(txt);
      }
    }
    g_free(full);
  }
  g_dir_close(d);
  return found;
}

static gboolean apply_target_quickshell(const Palette *pal, char old_h[11][8],
                                        char new_h[11][8]) {
  char *qs_dir =
      g_build_filename(g_get_home_dir(), ".config/quickshell", NULL);
  if (!g_file_test(qs_dir, G_FILE_TEST_IS_DIR)) {
    g_free(qs_dir);
    return FALSE;
  }

  // Known Quickshell palettes used when the saved state no longer matches the
  // qml files (for example after copying in a shell or restoring a backup).
  static const char *fallbacks[][11] = {
      {"#0d121a", "#10141d", "#1f2633", "#333e52", "#0d4670", "#e2ecfa",
       "#465266", "#8896ad", "#8cc4fa", "#b8dcff", "#524469"},
      {"#0c0d0f", "#131418", "#1e2025", "#32353e", "#272931", "#e6e8ed",
       "#686d7b", "#8e93a1", "#8498cd", "#cccbe1", "#d6dceb"},
      {"#080b10", "#0d121a", "#10141d", "#1e2633", "#465266", "#e2ecfa",
       "#8896ad", "#b8dcff", "#f25c6e", "#e8c47a", "#7ebae4"}};

  int changed = update_quickshell_dir(qs_dir, 0, old_h, new_h);
  for (int f = 0; changed == 0 && f < (int)G_N_ELEMENTS(fallbacks); f++) {
    char fh[11][8];
    for (int i = 0; i < 11; i++)
      g_strlcpy(fh[i], fallbacks[f][i], sizeof(fh[i]));
    changed = update_quickshell_dir(qs_dir, 0, fh, new_h);
  }
  gboolean applied = changed > 0 ||
                     quickshell_has_color(qs_dir, new_h[0], 0) ||
                     quickshell_has_color(qs_dir, new_h[8], 0);

  // Also provide JSON inside ~/.config/quickshell for FileView hot-reloading
  char *jpath = g_build_filename(qs_dir, "rehamprism-colors.json", NULL);
  if (is_writable_or_new(jpath)) {
    char *json = g_strdup_printf(
        "{\n"
        "  \"bgDeep\": \"%s\",\n  \"bgBar\": \"%s\",\n  \"bgCard\": \"%s\",\n"
        "  \"bgElevated\": \"%s\",\n  \"bgBorder\": \"%s\",\n"
        "  \"fgMain\": \"%s\",\n  \"fgMuted1\": \"%s\",\n  \"fgMuted2\": \"%s\",\n"
        "  \"accent1\": \"%s\",\n  \"accent2\": \"%s\",\n  \"accent3\": \"%s\"\n"
        "}\n",
        pal->bg_deep, pal->bg_bar, pal->bg_card, pal->bg_elevated,
        pal->bg_border, pal->fg_main, pal->fg_muted1, pal->fg_muted2,
        pal->accent1, pal->accent2, pal->accent3);
    g_file_set_contents(jpath, json, -1, NULL);
    g_free(json);
  }
  g_free(jpath);

  // Touch shell.qml if writable so Quickshell's QFileSystemWatcher fires
  char *shell_qml = g_build_filename(qs_dir, "shell.qml", NULL);
  touch_file(shell_qml);

  // Quickshell natively hot-reloads on file edits; only launch if not running
  if (!proc_is_running("quickshell") && !proc_is_running("qs") &&
      g_file_test(shell_qml, G_FILE_TEST_EXISTS)) {
    char *argv[] = {"sh", "-c",
                    "(command -v qs >/dev/null 2>&1 && nohup qs || nohup quickshell) "
                    ">/tmp/quickshell.log 2>&1 &",
                    NULL};
    g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                  NULL);
  }
  g_free(shell_qml);
  g_free(qs_dir);
  return applied;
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

  signal_proc_like("waybar", SIGUSR2);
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

  char *cmd_str = g_strdup_printf(
      "hyprpanel -r \"useTheme('%s')\" >/dev/null 2>&1 || true", tpath);
  char *cmd[] = {"sh", "-c", cmd_str, NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
  g_free(cmd_str);
  g_free(tpath);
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

  char *kcfg = g_build_filename(dir, "kitty.conf", NULL);
  if (g_file_test(kcfg, G_FILE_TEST_EXISTS))
    ensure_line_at_end(kcfg, "colors.conf", "include ./colors.conf");
  g_free(kcfg);

  // 1) Reload via NixOS-aware SIGUSR1
  signal_proc_like("kitty", SIGUSR1);
  // 2) Push OSC colors directly to all open Kitty PTYs (works even with read-only kitty.conf!)
  // 3) Also try kitty remote control if enabled
  char *qk = g_shell_quote(kitty_path);
  char *rcmd = g_strdup_printf(
      "kitty @ set-colors --all --configured %s >/dev/null 2>&1 || true", qk);
  char *k_argv[] = {"sh", "-c", rcmd, NULL};
  g_spawn_async(NULL, k_argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                NULL);
  g_free(rcmd);
  g_free(qk);
  g_free(kitty_path);
  g_free(dir);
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

  char *cfg_path = g_build_filename(dir, "foot.ini", NULL);
  
  // Write colors directly to foot.ini for reliable live reload
  GString *out = g_string_new("");
  char *txt = NULL;
  gboolean exists = g_file_get_contents(cfg_path, &txt, NULL, NULL);
  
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
  
  if (foot_uses_theme_sections()) {
    g_string_append_printf(out,
        "\n# >>> RehamPrism >>>\n"
        "[colors-dark]\n"
        "background=%s\n"
        "foreground=%s\n"
        "selection-background=%s\n"
        "selection-foreground=%s\n"
        "cursor=%s %s\n"
        "urls=%s\n"
        "regular0=%s\nregular1=%s\nregular2=%s\nregular3=%s\n"
        "regular4=%s\nregular5=%s\nregular6=%s\nregular7=%s\n"
        "bright0=%s\nbright1=%s\nbright2=%s\nbright3=%s\n"
        "bright4=%s\nbright5=%s\nbright6=%s\nbright7=%s\n"
        "# <<< RehamPrism <<<\n"
        "\n[colors-light]\n"
        "background=%s\n"
        "foreground=%s\n"
        "selection-background=%s\n"
        "selection-foreground=%s\n"
        "cursor=%s %s\n"
        "urls=%s\n"
        "regular0=%s\nregular1=%s\nregular2=%s\nregular3=%s\n"
        "regular4=%s\nregular5=%s\nregular6=%s\nregular7=%s\n"
        "bright0=%s\nbright1=%s\nbright2=%s\nbright3=%s\n"
        "bright4=%s\nbright5=%s\nbright6=%s\nbright7=%s\n"
        "# <<< RehamPrism <<<\n",
        pal->bg_deep + 1, pal->fg_main + 1, pal->bg_elevated + 1,
        pal->fg_main + 1, pal->bg_deep + 1, pal->accent1 + 1,
        pal->accent1 + 1, pal->bg_card + 1, pal->ansi_red + 1,
        pal->ansi_green + 1, pal->ansi_yellow + 1, pal->ansi_blue + 1,
        pal->ansi_magenta + 1, pal->ansi_cyan + 1, pal->fg_muted2 + 1,
        pal->bg_elevated + 1, pal->ansi_red + 1, pal->ansi_green + 1,
        pal->ansi_yellow + 1, pal->ansi_blue + 1, pal->ansi_magenta + 1,
        pal->ansi_cyan + 1, pal->fg_main + 1,
        pal->bg_deep + 1, pal->fg_main + 1, pal->bg_elevated + 1,
        pal->fg_main + 1, pal->bg_deep + 1, pal->accent1 + 1,
        pal->accent1 + 1, pal->bg_card + 1, pal->ansi_red + 1,
        pal->ansi_green + 1, pal->ansi_yellow + 1, pal->ansi_blue + 1,
        pal->ansi_magenta + 1, pal->ansi_cyan + 1, pal->fg_muted2 + 1,
        pal->bg_elevated + 1, pal->ansi_red + 1, pal->ansi_green + 1,
        pal->ansi_yellow + 1, pal->ansi_blue + 1, pal->ansi_magenta + 1,
        pal->ansi_cyan + 1, pal->fg_main + 1);
  } else {
    g_string_append_printf(out,
        "\n# >>> RehamPrism >>>\n"
        "[colors]\n"
        "background=%s\n"
        "foreground=%s\n"
        "selection-background=%s\n"
        "selection-foreground=%s\n"
        "cursor=%s %s\n"
        "urls=%s\n"
        "regular0=%s\nregular1=%s\nregular2=%s\nregular3=%s\n"
        "regular4=%s\nregular5=%s\nregular6=%s\nregular7=%s\n"
        "bright0=%s\nbright1=%s\nbright2=%s\nbright3=%s\n"
        "bright4=%s\nbright5=%s\nbright6=%s\nbright7=%s\n"
        "# <<< RehamPrism <<<\n",
        pal->bg_deep + 1, pal->fg_main + 1, pal->bg_elevated + 1,
        pal->fg_main + 1, pal->bg_deep + 1, pal->accent1 + 1,
        pal->accent1 + 1, pal->bg_card + 1, pal->ansi_red + 1,
        pal->ansi_green + 1, pal->ansi_yellow + 1, pal->ansi_blue + 1,
        pal->ansi_magenta + 1, pal->ansi_cyan + 1, pal->fg_muted2 + 1,
        pal->bg_elevated + 1, pal->ansi_red + 1, pal->ansi_green + 1,
        pal->ansi_yellow + 1, pal->ansi_blue + 1, pal->ansi_magenta + 1,
        pal->ansi_cyan + 1, pal->fg_main + 1);
  }
  
  if (!exists || strcmp(out->str, txt) != 0) {
    if (exists) {
      char *bak = g_strdup_printf("%s.bak_rehamprism", cfg_path);
      if (!g_file_test(bak, G_FILE_TEST_EXISTS))
        g_file_set_contents(bak, txt, -1, NULL);
      g_free(bak);
    }
    g_file_set_contents(cfg_path, out->str, -1, NULL);
  }
  
  g_string_free(out, TRUE);
  g_free(txt);
  
  // Touch the config file to trigger inotify/file monitoring
  touch_file(cfg_path);
  
  g_free(cfg_path);
  g_free(dir);

  // Push OSC escape sequences directly to all open foot PTYs so colors update live
  char *osc = g_strdup_printf(
      "\\033]10;%s\\007\\033]11;%s\\007\\033]12;%s\\007"
      "\\033]4;0;%s\\007\\033]4;1;%s\\007\\033]4;2;%s\\007"
      "\\033]4;3;%s\\007\\033]4;4;%s\\007\\033]4;5;%s\\007"
      "\\033]4;6;%s\\007\\033]4;7;%s\\007\\033]4;8;%s\\007"
      "\\033]4;9;%s\\007\\033]4;10;%s\\007\\033]4;11;%s\\007"
      "\\033]4;12;%s\\007\\033]4;13;%s\\007\\033]4;14;%s\\007"
      "\\033]4;15;%s\\007",
      pal->fg_main, pal->bg_deep, pal->accent1,
      pal->bg_card, pal->ansi_red, pal->ansi_green, pal->ansi_yellow,
      pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan, pal->fg_muted2,
      pal->bg_elevated, pal->ansi_red, pal->ansi_green, pal->ansi_yellow,
      pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan, pal->fg_main);
  char *cmd = g_strdup_printf(
      "for p in /dev/pts/*; do [ -w \"$p\" ] && printf '%s' > \"$p\" 2>/dev/null; done",
      osc);
  char *argv[] = {"sh", "-c", cmd, NULL};
  g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
  g_free(cmd);
  g_free(osc);
}

static gboolean apply_target_starship(char old_h[11][8], char new_h[11][8]) {
  char *st_path =
      g_build_filename(g_get_home_dir(), ".config/starship.toml", NULL);
  char *star_txt = NULL;
  gboolean applied = FALSE;
  if (g_file_get_contents(st_path, &star_txt, NULL, NULL)) {
    // Known palettes used when the saved state no longer matches the file.
    static const char *fallbacks[][11] = {
        {"#0d121a", "#10141d", "#1f2633", "#333e52", "#0d4670", "#e2ecfa",
         "#465266", "#8896ad", "#8cc4fa", "#b8dcff", "#524469"},
        {"#0b0c0f", "#121319", "#1c1e27", "#2f3140", "#252733", "#e6e7ed",
         "#64687f", "#8a8ea6", "#7397dd", "#c6c7e6", "#d1dbf0"},
        {"#0c0d0f", "#131418", "#1e2025", "#32353e", "#272931", "#e6e8ed",
         "#686d7b", "#8e93a1", "#8498cd", "#cccbe1", "#d6dceb"},
        {"#080b10", "#0d121a", "#10141d", "#1e2633", "#465266", "#e2ecfa",
         "#8896ad", "#b8dcff", "#f25c6e", "#e8c47a", "#7ebae4"}};

    char *updated = replace_ci_multi(star_txt, old_h, new_h);
    for (int f = 0; !strcmp(updated, star_txt) &&
                    f < (int)G_N_ELEMENTS(fallbacks);
         f++) {
      char fh[11][8];
      for (int i = 0; i < 11; i++)
        g_strlcpy(fh[i], fallbacks[f][i], sizeof(fh[i]));
      char *next = replace_ci_multi(star_txt, fh, new_h);
      g_free(updated);
      updated = next;
    }
    if (strcmp(updated, star_txt) != 0) {
      // Keep one backup before changing the user's starship config.
      char *bak = g_strdup_printf("%s.bak_rehamprism", st_path);
      if (!g_file_test(bak, G_FILE_TEST_EXISTS))
        g_file_set_contents(bak, star_txt, -1, NULL);
      g_free(bak);
      g_file_set_contents(st_path, updated, -1, NULL);
      applied = TRUE;
    } else {
      applied = strcasestr(star_txt, new_h[0]) != NULL ||
                strcasestr(star_txt, new_h[8]) != NULL;
    }
    g_free(updated);
    g_free(star_txt);
  }
  g_free(st_path);
  return applied;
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

  const char *quick[] = {
      ".config/vesktop/settings/quickCss.css",
      ".var/app/dev.vencord.Vesktop/config/vesktop/settings/quickCss.css",
      NULL};
  for (int i = 0; quick[i]; i++) {
    char *q = g_build_filename(home, quick[i], NULL);
    char *qdir = g_path_get_dirname(q);
    if (g_file_test(qdir, G_FILE_TEST_IS_DIR))
      write_discord_quickcss(q, pal);
    g_free(qdir);
    g_free(q);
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

  const char *quick[] = {
      ".config/Vencord/settings/quickCss.css",
      ".config/Equicord/settings/quickCss.css",
      ".config/legcord/settings/quickCss.css",
      NULL};
  for (int i = 0; quick[i]; i++) {
    char *q = g_build_filename(home, quick[i], NULL);
    char *qdir = g_path_get_dirname(q);
    if (g_file_test(qdir, G_FILE_TEST_IS_DIR))
      write_discord_quickcss(q, pal);
    g_free(qdir);
    g_free(q);
  }
}


static void apply_target_rofi(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/rofi", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-colors.rasi", NULL);
  char *rasi = g_strdup_printf(
      "/* RehamPrism Dynamic Rofi Colors */\n"
      "* {\n"
      "    background: %s;\n"
      "    background-alt: %s;\n"
      "    foreground: %s;\n"
      "    selected: %s;\n"
      "    active: %s;\n"
      "    urgent: %s;\n"
      "    border-color: %s;\n"
      "}\n",
      pal->bg_deep, pal->bg_card, pal->fg_main, pal->accent1,
      pal->accent2, pal->accent3, pal->bg_border);
  g_file_set_contents(cpath, rasi, -1, NULL);
  g_free(rasi);

  char *cfg = g_build_filename(dir, "config.rasi", NULL);
  if (g_file_test(cfg, G_FILE_TEST_EXISTS))
    ensure_line_at_end(cfg, "rehamprism-colors.rasi", "@import \"rehamprism-colors.rasi\"");
  g_free(cfg);
  g_free(cpath);
  g_free(dir);
}

static void apply_target_wofi(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/wofi", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-colors.css", NULL);
  char *css = g_strdup_printf(
      "/* RehamPrism Dynamic Wofi Colors */\n"
      "window { background-color: %s; border: 2px solid %s; color: %s; }\n"
      "#input { background-color: %s; color: %s; border: 1px solid %s; }\n"
      "#entry:selected { background-color: %s; color: %s; }\n"
      "#text:selected { color: %s; }\n",
      pal->bg_deep, pal->accent1, pal->fg_main,
      pal->bg_card, pal->fg_main, pal->bg_border,
      pal->accent1, pal->bg_deep, pal->bg_deep);
  g_file_set_contents(cpath, css, -1, NULL);
  g_free(css);

  char *scfg = g_build_filename(dir, "style.css", NULL);
  if (g_file_test(scfg, G_FILE_TEST_EXISTS))
    ensure_line_prefix(scfg, "rehamprism-colors.css", "@import \"rehamprism-colors.css\";", NULL);
  else
    g_file_set_contents(scfg, "@import \"rehamprism-colors.css\";\n", -1, NULL);
  g_free(scfg);
  g_free(cpath);
  g_free(dir);
}

static void apply_target_fuzzel(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/fuzzel", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-colors.ini", NULL);
  char *ini = g_strdup_printf(
      "# RehamPrism Dynamic Fuzzel Colors\n"
      "[colors]\n"
      "background=%sf0\n"
      "text=%sff\n"
      "match=%sff\n"
      "selection=%sff\n"
      "selection-text=%sff\n"
      "selection-match=%sff\n"
      "border=%sff\n",
      pal->bg_deep + 1, pal->fg_main + 1, pal->accent1 + 1,
      pal->bg_elevated + 1, pal->fg_main + 1, pal->accent1 + 1, pal->accent1 + 1);
  g_file_set_contents(cpath, ini, -1, NULL);
  g_free(ini);

  char *cfg = g_build_filename(dir, "fuzzel.ini", NULL);
  if (g_file_test(cfg, G_FILE_TEST_EXISTS))
    ensure_line_prefix(cfg, "rehamprism-colors.ini", "include=~/.config/fuzzel/rehamprism-colors.ini", NULL);
  g_free(cfg);
  g_free(cpath);
  g_free(dir);
}

static void apply_target_hyprlock(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/hypr", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "rehamprism-hyprlock.conf", NULL);
  char *conf = g_strdup_printf(
      "# RehamPrism Dynamic Hyprlock Colors\n"
      "$rp_hl_bg = rgb(%s)\n"
      "$rp_hl_card = rgb(%s)\n"
      "$rp_hl_fg = rgb(%s)\n"
      "$rp_hl_accent = rgb(%s)\n"
      "$rp_hl_muted = rgb(%s)\n",
      pal->bg_deep + 1, pal->bg_card + 1, pal->fg_main + 1,
      pal->accent1 + 1, pal->fg_muted2 + 1);
  g_file_set_contents(cpath, conf, -1, NULL);
  g_free(conf);

  char *hl = g_build_filename(dir, "hyprlock.conf", NULL);
  if (g_file_test(hl, G_FILE_TEST_EXISTS))
    ensure_line_prefix(hl, "rehamprism-hyprlock.conf", "source = ~/.config/hypr/rehamprism-hyprlock.conf", NULL);
  g_free(hl);
  g_free(cpath);
  g_free(dir);
}

static void apply_target_notif(const Palette *pal) {
  const char *home = g_get_home_dir();
  char *mdir = g_build_filename(home, ".config/mako", NULL);
  if (g_file_test(mdir, G_FILE_TEST_IS_DIR)) {
    char *mcfg = g_build_filename(mdir, "config", NULL);
    char *txt = NULL;
    gboolean exists = g_file_get_contents(mcfg, &txt, NULL, NULL);
    GString *out = g_string_new("");
    if (exists) {
      char **lines = g_strsplit(txt, "\n", -1);
      gboolean in_blk = FALSE;
      for (int i = 0; lines[i]; i++) {
        if (!in_blk && g_str_has_prefix(lines[i], "# >>> RehamPrism >>>")) { in_blk = TRUE; continue; }
        if (in_blk) { if (g_str_has_prefix(lines[i], "# <<< RehamPrism <<<")) in_blk = FALSE; continue; }
        g_string_append(out, lines[i]);
        g_string_append_c(out, '\n');
      }
      g_strfreev(lines);
      g_free(txt);
    }
    g_string_append_printf(out,
                           "\n# >>> RehamPrism >>>\n"
                           "background-color=%s\n"
                           "text-color=%s\n"
                           "border-color=%s\n"
                           "# <<< RehamPrism <<<\n",
                           pal->bg_bar, pal->fg_main, pal->accent1);
    g_file_set_contents(mcfg, out->str, -1, NULL);
    g_string_free(out, TRUE);
    g_free(mcfg);
    char *cmd[] = {"sh", "-c", "makoctl reload >/dev/null 2>&1 || true", NULL};
    g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
  }
  g_free(mdir);

  char *ddir = g_build_filename(home, ".config/dunst/dunstrc.d", NULL);
  char *dparent = g_path_get_dirname(ddir);
  if (g_file_test(dparent, G_FILE_TEST_IS_DIR)) {
    g_mkdir_with_parents(ddir, 0755);
    char *dpath = g_build_filename(ddir, "99-rehamprism.conf", NULL);
    char *dconf = g_strdup_printf(
        "# RehamPrism Dynamic Dunst Colors\n"
        "[global]\nframe_color = \"%s\"\n\n"
        "[urgency_low]\nbackground = \"%s\"\nforeground = \"%s\"\nframe_color = \"%s\"\n\n"
        "[urgency_normal]\nbackground = \"%s\"\nforeground = \"%s\"\nframe_color = \"%s\"\n\n"
        "[urgency_critical]\nbackground = \"%s\"\nforeground = \"%s\"\nframe_color = \"%s\"\n",
        pal->accent1,
        pal->bg_bar, pal->fg_muted2, pal->bg_border,
        pal->bg_bar, pal->fg_main, pal->accent1,
        pal->bg_card, pal->accent1, pal->accent1);
    g_file_set_contents(dpath, dconf, -1, NULL);
    g_free(dconf);
    g_free(dpath);
    char *cmd[] = {
        "sh", "-c",
        "if pgrep -x dunst >/dev/null 2>&1; then "
        "pkill -x dunst; sleep 0.2; nohup dunst >/dev/null 2>&1 & "
        "fi",
        NULL};
    g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
  }
  g_free(dparent);
  g_free(ddir);
}

static void append_json_escaped(GString *out, const char *s) {
  if (!s)
    return;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (*p == '"' || *p == '\\') {
      g_string_append_c(out, '\\');
      g_string_append_c(out, (char)*p);
    } else if (*p == '\n') {
      g_string_append(out, "\\n");
    } else if (*p == '\r') {
      g_string_append(out, "\\r");
    } else if (*p == '\t') {
      g_string_append(out, "\\t");
    } else if (*p >= 0x20) {
      g_string_append_c(out, (char)*p);
    }
  }
}

static void export_universal_palette(const Palette *pal) {
  char *cdir = g_build_filename(g_get_home_dir(), ".cache/rehamprism", NULL);
  g_mkdir_with_parents(cdir, 0755);

  char *last_file = g_build_filename(g_get_home_dir(),
                                     ".config/rehamprism/last_wallpaper", NULL);
  char *wp = NULL;
  if (g_file_get_contents(last_file, &wp, NULL, NULL))
    g_strstrip(wp);
  g_free(last_file);

  char *jpath = g_build_filename(cdir, "colors.json", NULL);
  GString *js = g_string_new("{\n  \"wallpaper\": \"");
  append_json_escaped(js, wp ? wp : "");
  g_string_append_printf(
      js,
      "\",\n"
      "  \"bg_deep\": \"%s\",\n"
      "  \"bg_bar\": \"%s\",\n"
      "  \"bg_card\": \"%s\",\n"
      "  \"bg_elevated\": \"%s\",\n"
      "  \"bg_border\": \"%s\",\n"
      "  \"fg_main\": \"%s\",\n"
      "  \"fg_muted1\": \"%s\",\n"
      "  \"fg_muted2\": \"%s\",\n"
      "  \"accent1\": \"%s\",\n"
      "  \"accent2\": \"%s\",\n"
      "  \"accent3\": \"%s\",\n"
      "  \"ansi\": {\n"
      "    \"red\": \"%s\",\n"
      "    \"green\": \"%s\",\n"
      "    \"yellow\": \"%s\",\n"
      "    \"blue\": \"%s\",\n"
      "    \"magenta\": \"%s\",\n"
      "    \"cyan\": \"%s\"\n"
      "  }\n}\n",
      pal->bg_deep, pal->bg_bar, pal->bg_card, pal->bg_elevated, pal->bg_border,
      pal->fg_main, pal->fg_muted1, pal->fg_muted2, pal->accent1, pal->accent2,
      pal->accent3, pal->ansi_red, pal->ansi_green, pal->ansi_yellow,
      pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan);
  g_file_set_contents(jpath, js->str, -1, NULL);
  g_string_free(js, TRUE);
  g_free(jpath);

  char *cpath = g_build_filename(cdir, "colors.css", NULL);
  char *css = g_strdup_printf(
      "/* RehamPrism Universal CSS Palette */\n"
      ":root {\n"
      "  --rp-bg-deep: %s;\n"
      "  --rp-bg-bar: %s;\n"
      "  --rp-bg-card: %s;\n"
      "  --rp-bg-elevated: %s;\n"
      "  --rp-bg-border: %s;\n"
      "  --rp-fg-main: %s;\n"
      "  --rp-fg-muted1: %s;\n"
      "  --rp-fg-muted2: %s;\n"
      "  --rp-accent1: %s;\n"
      "  --rp-accent2: %s;\n"
      "  --rp-accent3: %s;\n"
      "}\n",
      pal->bg_deep, pal->bg_bar, pal->bg_card, pal->bg_elevated, pal->bg_border,
      pal->fg_main, pal->fg_muted1, pal->fg_muted2, pal->accent1, pal->accent2,
      pal->accent3);
  g_file_set_contents(cpath, css, -1, NULL);
  g_free(css);
  g_free(cpath);

  char *spath = g_build_filename(cdir, "colors.sh", NULL);
  char *sh = g_strdup_printf(
      "# RehamPrism Shell Palette\n"
      "RP_BG_DEEP='%s'\nRP_BG_BAR='%s'\nRP_BG_CARD='%s'\n"
      "RP_BG_ELEVATED='%s'\nRP_BG_BORDER='%s'\nRP_FG_MAIN='%s'\n"
      "RP_FG_MUTED1='%s'\nRP_FG_MUTED2='%s'\nRP_ACCENT1='%s'\n"
      "RP_ACCENT2='%s'\nRP_ACCENT3='%s'\n",
      pal->bg_deep, pal->bg_bar, pal->bg_card, pal->bg_elevated, pal->bg_border,
      pal->fg_main, pal->fg_muted1, pal->fg_muted2, pal->accent1, pal->accent2,
      pal->accent3);
  g_file_set_contents(spath, sh, -1, NULL);
  g_free(sh);
  g_free(spath);
  g_free(cdir);

  if (g_state.cfg.hook) {
    char *hook = g_build_filename(g_get_home_dir(),
                                  ".config/rehamprism/hook.sh", NULL);
    if (g_file_test(hook, G_FILE_TEST_IS_EXECUTABLE)) {
      char *argv[] = {hook, wp ? wp : "", (char *)pal->accent1, NULL};
      g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                    NULL);
    }
    g_free(hook);
  }
  g_free(wp);
}

static void apply_target_gtk34(const Palette *pal) {
  const char *home = g_get_home_dir();
  const char *dirs[2] = {".config/gtk-3.0", ".config/gtk-4.0"};
  for (int i = 0; i < 2; i++) {
    char *dir = g_build_filename(home, dirs[i], NULL);
    g_mkdir_with_parents(dir, 0755);
    char *cpath = g_build_filename(dir, "rehamprism-colors.css", NULL);
    char *css = g_strdup_printf(
        "/* RehamPrism Dynamic GTK Colors */\n"
        "@define-color accent_color %s;\n"
        "@define-color accent_bg_color %s;\n"
        "@define-color accent_fg_color %s;\n"
        "@define-color window_bg_color %s;\n"
        "@define-color window_fg_color %s;\n"
        "@define-color view_bg_color %s;\n"
        "@define-color view_fg_color %s;\n"
        "@define-color headerbar_bg_color %s;\n"
        "@define-color headerbar_fg_color %s;\n"
        "@define-color headerbar_border_color %s;\n"
        "@define-color headerbar_backdrop_color %s;\n"
        "@define-color sidebar_bg_color %s;\n"
        "@define-color sidebar_fg_color %s;\n"
        "@define-color sidebar_backdrop_color %s;\n"
        "@define-color card_bg_color %s;\n"
        "@define-color card_fg_color %s;\n"
        "@define-color popover_bg_color %s;\n"
        "@define-color popover_fg_color %s;\n"
        "@define-color dialog_bg_color %s;\n"
        "@define-color dialog_fg_color %s;\n"
        "@define-color destructive_color %s;\n"
        "@define-color error_color %s;\n"
        "@define-color success_color %s;\n"
        "@define-color warning_color %s;\n",
        pal->accent1, pal->accent1, pal->bg_deep, pal->bg_deep, pal->fg_main,
        pal->bg_bar, pal->fg_main, pal->bg_bar, pal->fg_main, pal->bg_border,
        pal->bg_deep, pal->bg_bar, pal->fg_main, pal->bg_deep, pal->bg_card,
        pal->fg_main, pal->bg_card, pal->fg_main, pal->bg_card, pal->fg_main,
        pal->ansi_red, pal->ansi_red, pal->ansi_green, pal->ansi_yellow);
    g_file_set_contents(cpath, css, -1, NULL);
    g_free(css);

    char *gpath = g_build_filename(dir, "gtk.css", NULL);
    ensure_line_prefix(gpath, "rehamprism-colors.css",
                       "@import \"rehamprism-colors.css\";",
                       "@import \"rehamprism-colors.css\";\n");
    g_free(gpath);
    g_free(cpath);
    g_free(dir);
  }

  // Force already-open GTK3 and GTK4 windows to reload CSS live via gsettings toggle
  char *cmd[] = {
      "sh", "-c",
      "if command -v gsettings >/dev/null 2>&1; then "
      "th=$(gsettings get org.gnome.desktop.interface gtk-theme 2>/dev/null | tr -d \"'\"); "
      "if [ -n \"$th\" ]; then "
      "tmp=Adwaita; [ \"$th\" = Adwaita ] && tmp=HighContrast; "
      "gsettings set org.gnome.desktop.interface gtk-theme \"$tmp\" >/dev/null 2>&1; "
      "gsettings set org.gnome.desktop.interface gtk-theme \"$th\" >/dev/null 2>&1; "
      "fi; "
      "cs=$(gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null | tr -d \"'\"); "
      "if [ -n \"$cs\" ]; then "
      "tmp=prefer-light; [ \"$cs\" = prefer-light ] && tmp=prefer-dark; "
      "gsettings set org.gnome.desktop.interface color-scheme \"$tmp\" >/dev/null 2>&1; "
      "gsettings set org.gnome.desktop.interface color-scheme \"$cs\" >/dev/null 2>&1; "
      "fi; "
      "fi",
      NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void apply_target_ghostty(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/ghostty", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *tpath = g_build_filename(dir, "rehamprism-colors", NULL);
  char *conf = g_strdup_printf(
      "# RehamPrism Dynamic Ghostty Colors\n"
      "background = %s\n"
      "foreground = %s\n"
      "cursor-color = %s\n"
      "selection-background = %s\n"
      "selection-foreground = %s\n"
      "palette = 0=%s\npalette = 1=%s\npalette = 2=%s\npalette = 3=%s\n"
      "palette = 4=%s\npalette = 5=%s\npalette = 6=%s\npalette = 7=%s\n"
      "palette = 8=%s\npalette = 9=%s\npalette = 10=%s\npalette = 11=%s\n"
      "palette = 12=%s\npalette = 13=%s\npalette = 14=%s\npalette = 15=%s\n",
      pal->bg_deep, pal->fg_main, pal->accent1, pal->bg_elevated, pal->fg_main,
      pal->bg_card, pal->ansi_red, pal->ansi_green, pal->ansi_yellow,
      pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan, pal->fg_muted2,
      pal->bg_elevated, pal->ansi_red, pal->ansi_green, pal->ansi_yellow,
      pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan, pal->fg_main);
  g_file_set_contents(tpath, conf, -1, NULL);
  g_free(conf);
  g_free(tpath);

  char *cfg1 = g_build_filename(dir, "config.ghostty", NULL);
  char *cfg2 = g_build_filename(dir, "config", NULL);
  gboolean ghostty_cfg = FALSE;
  if (g_file_test(cfg1, G_FILE_TEST_EXISTS)) {
    ensure_line_at_end(cfg1, "rehamprism-colors",
                       "config-file = ?rehamprism-colors");
    touch_file(cfg1);
    ghostty_cfg = TRUE;
  }
  if (g_file_test(cfg2, G_FILE_TEST_EXISTS)) {
    ensure_line_at_end(cfg2, "rehamprism-colors",
                       "config-file = ?rehamprism-colors");
    touch_file(cfg2);
    ghostty_cfg = TRUE;
  }
  if (!ghostty_cfg && is_writable_or_new(cfg2)) {
    g_file_set_contents(cfg2, "config-file = ?rehamprism-colors\n", -1, NULL);
  }
  g_free(cfg1);
  g_free(cfg2);
  g_free(dir);

  // Ghostty reloads its whole configuration on SIGUSR2.
  signal_proc_like("ghostty", SIGUSR2);
}

static void apply_target_alacritty(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/alacritty", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *tpath = g_build_filename(dir, "rehamprism-colors.toml", NULL);
  char *toml = g_strdup_printf(
      "# RehamPrism Dynamic Alacritty Colors\n"
      "[colors.primary]\n"
      "background = \"%s\"\n"
      "foreground = \"%s\"\n\n"
      "[colors.cursor]\n"
      "text = \"%s\"\n"
      "cursor = \"%s\"\n\n"
      "[colors.selection]\n"
      "text = \"%s\"\n"
      "background = \"%s\"\n\n"
      "[colors.normal]\n"
      "black = \"%s\"\nred = \"%s\"\ngreen = \"%s\"\nyellow = \"%s\"\n"
      "blue = \"%s\"\nmagenta = \"%s\"\ncyan = \"%s\"\nwhite = \"%s\"\n\n"
      "[colors.bright]\n"
      "black = \"%s\"\nred = \"%s\"\ngreen = \"%s\"\nyellow = \"%s\"\n"
      "blue = \"%s\"\nmagenta = \"%s\"\ncyan = \"%s\"\nwhite = \"%s\"\n",
      pal->bg_deep, pal->fg_main, pal->bg_deep, pal->accent1, pal->fg_main,
      pal->bg_elevated, pal->bg_card, pal->ansi_red, pal->ansi_green,
      pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan,
      pal->fg_muted2, pal->bg_elevated, pal->ansi_red, pal->ansi_green,
      pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan,
      pal->fg_main);
  g_file_set_contents(tpath, toml, -1, NULL);
  g_free(toml);
  g_free(tpath);

  char *cfg = g_build_filename(dir, "alacritty.toml", NULL);
  char *legacy_yml = g_build_filename(dir, "alacritty.yml", NULL);
  char *legacy_yaml = g_build_filename(dir, "alacritty.yaml", NULL);
  char *txt = NULL;
  if (!g_file_test(cfg, G_FILE_TEST_EXISTS) &&
      !g_file_test(legacy_yml, G_FILE_TEST_EXISTS) &&
      !g_file_test(legacy_yaml, G_FILE_TEST_EXISTS) &&
      is_writable_or_new(cfg)) {
    const char *starter =
        "[general]\n"
        "import = [\"~/.config/alacritty/rehamprism-colors.toml\"]\n";
    g_file_set_contents(cfg, starter, -1, NULL);
  }
  g_free(legacy_yml);
  g_free(legacy_yaml);
  if (g_file_get_contents(cfg, &txt, NULL, NULL)) {
    if (!strstr(txt, "rehamprism-colors.toml") && is_writable_or_new(cfg)) {
      char *bak = g_strdup_printf("%s.bak_rehamprism", cfg);
      if (!g_file_test(bak, G_FILE_TEST_EXISTS))
        g_file_set_contents(bak, txt, -1, NULL);
      g_free(bak);

      const char *imp_line = "\"~/.config/alacritty/rehamprism-colors.toml\"";
      char *gen = strstr(txt, "[general]");
      char *updated = NULL;
      if (gen) {
        char *imp = strstr(gen, "import");
        char *next_sec = strstr(gen + 9, "\n[");
        if (imp && (!next_sec || imp < next_sec)) {
          char *br = strchr(imp, '[');
          if (br && (!next_sec || br < next_sec)) {
            size_t pre = (size_t)(br + 1 - txt);
            updated = g_strdup_printf("%.*s%s, %s", (int)pre, txt, imp_line,
                                      br + 1);
          }
        }
        if (!updated) {
          char *nl = strchr(gen, '\n');
          if (nl) {
            size_t pre = (size_t)(nl + 1 - txt);
            updated = g_strdup_printf("%.*simport = [%s]\n%s", (int)pre, txt,
                                      imp_line, nl + 1);
          }
        }
      }
      if (!updated) {
        updated = g_strdup_printf("[general]\nimport = [%s]\n\n%s", imp_line,
                                  txt);
      }
      g_file_set_contents(cfg, updated, -1, NULL);
      g_free(updated);
    }
    g_free(txt);
  }
  touch_file(cfg);
  g_free(cfg);
  g_free(dir);
}

static void apply_target_wezterm(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/wezterm", NULL);
  char *cdir = g_build_filename(dir, "colors", NULL);
  g_mkdir_with_parents(cdir, 0755);

  char *tpath = g_build_filename(cdir, "rehamprism.toml", NULL);
  char *toml = g_strdup_printf(
      "# RehamPrism Dynamic WezTerm Theme\n"
      "[colors]\n"
      "foreground = \"%s\"\n"
      "background = \"%s\"\n"
      "cursor_bg = \"%s\"\n"
      "cursor_fg = \"%s\"\n"
      "cursor_border = \"%s\"\n"
      "selection_fg = \"%s\"\n"
      "selection_bg = \"%s\"\n"
      "ansi = [\"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\"]\n"
      "brights = [\"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\"]\n",
      pal->fg_main, pal->bg_deep, pal->accent1, pal->bg_deep, pal->accent1,
      pal->fg_main, pal->bg_elevated, pal->bg_card, pal->ansi_red,
      pal->ansi_green, pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta,
      pal->ansi_cyan, pal->fg_muted2, pal->bg_elevated, pal->ansi_red,
      pal->ansi_green, pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta,
      pal->ansi_cyan, pal->fg_main);
  g_file_set_contents(tpath, toml, -1, NULL);
  g_free(toml);
  g_free(tpath);

  char *lpath = g_build_filename(dir, "rehamprism-colors.lua", NULL);
  char *lua = g_strdup_printf(
      "-- RehamPrism Dynamic WezTerm Colors\n"
      "return {\n"
      "  foreground = \"%s\",\n"
      "  background = \"%s\",\n"
      "  cursor_bg = \"%s\",\n"
      "  cursor_fg = \"%s\",\n"
      "  selection_fg = \"%s\",\n"
      "  selection_bg = \"%s\",\n"
      "  ansi = { \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\" },\n"
      "  brights = { \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", \"%s\" },\n"
      "}\n",
      pal->fg_main, pal->bg_deep, pal->accent1, pal->bg_deep, pal->fg_main,
      pal->bg_elevated, pal->bg_card, pal->ansi_red, pal->ansi_green,
      pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan,
      pal->fg_muted2, pal->bg_elevated, pal->ansi_red, pal->ansi_green,
      pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta, pal->ansi_cyan,
      pal->fg_main);
  g_file_set_contents(lpath, lua, -1, NULL);
  g_free(lua);
  g_free(lpath);

  char *wlua = g_build_filename(dir, "wezterm.lua", NULL);
  char *wtoml = g_build_filename(dir, "wezterm.toml", NULL);
  if (!g_file_test(wlua, G_FILE_TEST_EXISTS) &&
      !g_file_test(wtoml, G_FILE_TEST_EXISTS) && is_writable_or_new(wlua)) {
    g_file_set_contents(
        wlua,
        "local colors = require('rehamprism-colors')\n"
        "return { colors = colors }\n",
        -1, NULL);
  }
  g_free(wtoml);
  touch_file(wlua);
  g_free(wlua);
  g_free(cdir);
  g_free(dir);
}

static void apply_target_niri(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/niri", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *kpath = g_build_filename(dir, "rehamprism-colors.kdl", NULL);
  char *kdl = g_strdup_printf(
      "// RehamPrism Dynamic Niri Colors\n"
      "layout {\n"
      "    focus-ring {\n"
      "        active-color \"%s\"\n"
      "        inactive-color \"%s\"\n"
      "        urgent-color \"%s\"\n"
      "    }\n"
      "    border {\n"
      "        active-color \"%s\"\n"
      "        inactive-color \"%s\"\n"
      "        urgent-color \"%s\"\n"
      "    }\n"
      "}\n",
      pal->accent1, pal->bg_elevated, pal->ansi_red, pal->accent1,
      pal->bg_elevated, pal->ansi_red);
  g_file_set_contents(kpath, kdl, -1, NULL);
  g_free(kdl);
  g_free(kpath);

  char *cfg = g_build_filename(dir, "config.kdl", NULL);
  if (g_file_test(cfg, G_FILE_TEST_EXISTS)) {
    ensure_line_at_end(cfg, "rehamprism-colors.kdl",
                       "include \"rehamprism-colors.kdl\"");
    touch_file(cfg);
  }
  g_free(cfg);
  g_free(dir);
}

static void apply_target_sway(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/sway", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *spath = g_build_filename(dir, "rehamprism-colors", NULL);
  char *sway = g_strdup_printf(
      "# RehamPrism Dynamic Sway Borders\n"
      "client.focused          %s %s %s %s %s\n"
      "client.focused_inactive %s %s %s %s %s\n"
      "client.unfocused        %s %s %s %s %s\n"
      "client.urgent           %s %s %s %s %s\n",
      pal->accent1, pal->bg_bar, pal->fg_main, pal->accent2, pal->accent1,
      pal->bg_border, pal->bg_deep, pal->fg_muted2, pal->bg_elevated,
      pal->bg_border, pal->bg_border, pal->bg_deep, pal->fg_muted1,
      pal->bg_elevated, pal->bg_border, pal->ansi_red, pal->bg_card,
      pal->fg_main, pal->ansi_red, pal->ansi_red);
  g_file_set_contents(spath, sway, -1, NULL);
  g_free(sway);
  g_free(spath);

  char *cfg = g_build_filename(dir, "config", NULL);
  if (g_file_test(cfg, G_FILE_TEST_EXISTS))
    ensure_line_at_end(cfg, "rehamprism-colors",
                       "include ~/.config/sway/rehamprism-colors");
  g_free(cfg);
  g_free(dir);

  char *cmd[] = {"sh", "-c", "swaymsg reload >/dev/null 2>&1 || true", NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void apply_target_pywalfox(const Palette *pal) {
  char *wdir = g_build_filename(g_get_home_dir(), ".cache/wal", NULL);
  g_mkdir_with_parents(wdir, 0755);

  char *last_file = g_build_filename(g_get_home_dir(),
                                     ".config/rehamprism/last_wallpaper", NULL);
  char *wp = NULL;
  if (g_file_get_contents(last_file, &wp, NULL, NULL))
    g_strstrip(wp);
  g_free(last_file);

  char *jpath = g_build_filename(wdir, "colors.json", NULL);
  GString *js = g_string_new("{\n  \"wallpaper\": \"");
  append_json_escaped(js, wp ? wp : "");
  g_string_append_printf(
      js,
      "\",\n"
      "  \"alpha\": \"100\",\n"
      "  \"special\": {\n"
      "    \"background\": \"%s\",\n"
      "    \"foreground\": \"%s\",\n"
      "    \"cursor\": \"%s\"\n"
      "  },\n"
      "  \"colors\": {\n"
      "    \"color0\": \"%s\",\n    \"color1\": \"%s\",\n"
      "    \"color2\": \"%s\",\n    \"color3\": \"%s\",\n"
      "    \"color4\": \"%s\",\n    \"color5\": \"%s\",\n"
      "    \"color6\": \"%s\",\n    \"color7\": \"%s\",\n"
      "    \"color8\": \"%s\",\n    \"color9\": \"%s\",\n"
      "    \"color10\": \"%s\",\n   \"color11\": \"%s\",\n"
      "    \"color12\": \"%s\",\n   \"color13\": \"%s\",\n"
      "    \"color14\": \"%s\",\n   \"color15\": \"%s\"\n"
      "  }\n}\n",
      pal->bg_deep, pal->fg_main, pal->accent1, pal->bg_card, pal->ansi_red,
      pal->ansi_green, pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta,
      pal->ansi_cyan, pal->fg_muted2, pal->bg_elevated, pal->ansi_red,
      pal->ansi_green, pal->ansi_yellow, pal->ansi_blue, pal->ansi_magenta,
      pal->ansi_cyan, pal->fg_main);
  g_file_set_contents(jpath, js->str, -1, NULL);
  g_string_free(js, TRUE);
  g_free(jpath);
  g_free(wp);
  g_free(wdir);

  char *cmd[] = {"sh", "-c", "pywalfox update >/dev/null 2>&1 || true", NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void apply_target_neovim(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/nvim/colors", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *lpath = g_build_filename(dir, "rehamprism.lua", NULL);
  char *lua = g_strdup_printf(
      "-- RehamPrism Dynamic Neovim Colorscheme\n"
      "vim.cmd('hi clear')\n"
      "if vim.fn.exists('syntax_on') == 1 then vim.cmd('syntax reset') end\n"
      "vim.g.colors_name = 'rehamprism'\n"
      "local hl = function(g, opts) vim.api.nvim_set_hl(0, g, opts) end\n"
      "hl('Normal',       { fg = '%s', bg = '%s' })\n"
      "hl('NormalFloat',  { fg = '%s', bg = '%s' })\n"
      "hl('FloatBorder',  { fg = '%s', bg = '%s' })\n"
      "hl('CursorLine',   { bg = '%s' })\n"
      "hl('Visual',       { bg = '%s' })\n"
      "hl('LineNr',       { fg = '%s' })\n"
      "hl('CursorLineNr', { fg = '%s', bold = true })\n"
      "hl('Comment',      { fg = '%s', italic = true })\n"
      "hl('StatusLine',   { fg = '%s', bg = '%s' })\n"
      "hl('StatusLineNC', { fg = '%s', bg = '%s' })\n"
      "hl('Pmenu',        { fg = '%s', bg = '%s' })\n"
      "hl('PmenuSel',     { fg = '%s', bg = '%s', bold = true })\n"
      "hl('Search',       { fg = '%s', bg = '%s' })\n"
      "hl('Statement',    { fg = '%s' })\n"
      "hl('Keyword',      { fg = '%s' })\n"
      "hl('Function',     { fg = '%s' })\n"
      "hl('Identifier',   { fg = '%s' })\n"
      "hl('String',       { fg = '%s' })\n"
      "hl('Number',       { fg = '%s' })\n"
      "hl('Type',         { fg = '%s' })\n"
      "hl('Constant',     { fg = '%s' })\n"
      "hl('Error',        { fg = '%s' })\n"
      "hl('WarningMsg',   { fg = '%s' })\n",
      pal->fg_main, pal->bg_deep, pal->fg_main, pal->bg_bar, pal->bg_border,
      pal->bg_bar, pal->bg_card, pal->bg_elevated, pal->fg_muted1, pal->accent1,
      pal->fg_muted1, pal->fg_main, pal->bg_card, pal->fg_muted1, pal->bg_bar,
      pal->fg_main, pal->bg_card, pal->bg_deep, pal->accent1, pal->bg_deep,
      pal->accent2, pal->accent1, pal->ansi_magenta, pal->ansi_blue,
      pal->fg_main, pal->ansi_green, pal->ansi_yellow, pal->ansi_cyan,
      pal->accent2, pal->ansi_red, pal->ansi_yellow);
  g_file_set_contents(lpath, lua, -1, NULL);
  g_free(lua);
  g_free(lpath);
  g_free(dir);

  char *cmd[] = {
      "sh", "-c",
      "for s in \"${XDG_RUNTIME_DIR:-/run/user/$(id -u)}\"/nvim.*.0; do "
      "[ -S \"$s\" ] && nvim --server \"$s\" --remote-send "
      "'<Cmd>colorscheme rehamprism<CR>' >/dev/null 2>&1 & "
      "done",
      NULL};
  g_spawn_async(NULL, cmd, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
}

static void apply_target_btop(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/btop/themes", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *tpath = g_build_filename(dir, "rehamprism.theme", NULL);
  char *theme = g_strdup_printf(
      "# RehamPrism Dynamic btop Theme\n"
      "theme[main_bg]=\"%s\"\n"
      "theme[main_fg]=\"%s\"\n"
      "theme[title]=\"%s\"\n"
      "theme[hi_fg]=\"%s\"\n"
      "theme[selected_bg]=\"%s\"\n"
      "theme[selected_fg]=\"%s\"\n"
      "theme[inactive_fg]=\"%s\"\n"
      "theme[graph_text]=\"%s\"\n"
      "theme[meter_bg]=\"%s\"\n"
      "theme[proc_misc]=\"%s\"\n"
      "theme[cpu_box]=\"%s\"\n"
      "theme[mem_box]=\"%s\"\n"
      "theme[net_box]=\"%s\"\n"
      "theme[proc_box]=\"%s\"\n"
      "theme[div_line]=\"%s\"\n"
      "theme[temp_start]=\"%s\"\ntheme[temp_mid]=\"%s\"\ntheme[temp_end]=\"%s\"\n"
      "theme[cpu_start]=\"%s\"\ntheme[cpu_mid]=\"%s\"\ntheme[cpu_end]=\"%s\"\n"
      "theme[free_start]=\"%s\"\ntheme[free_mid]=\"%s\"\ntheme[free_end]=\"%s\"\n"
      "theme[cached_start]=\"%s\"\ntheme[cached_mid]=\"%s\"\ntheme[cached_end]=\"%s\"\n"
      "theme[available_start]=\"%s\"\ntheme[available_mid]=\"%s\"\ntheme[available_end]=\"%s\"\n"
      "theme[used_start]=\"%s\"\ntheme[used_mid]=\"%s\"\ntheme[used_end]=\"%s\"\n"
      "theme[download_start]=\"%s\"\ntheme[download_mid]=\"%s\"\ntheme[download_end]=\"%s\"\n"
      "theme[upload_start]=\"%s\"\ntheme[upload_mid]=\"%s\"\ntheme[upload_end]=\"%s\"\n"
      "theme[process_start]=\"%s\"\ntheme[process_mid]=\"%s\"\ntheme[process_end]=\"%s\"\n",
      pal->bg_deep, pal->fg_main, pal->accent1, pal->accent1, pal->bg_elevated,
      pal->accent1, pal->fg_muted1, pal->fg_muted2, pal->bg_card, pal->accent2,
      pal->bg_border, pal->bg_border, pal->bg_border, pal->bg_border,
      pal->bg_border, pal->ansi_green, pal->ansi_yellow, pal->ansi_red,
      pal->accent1, pal->accent2, pal->ansi_red, pal->ansi_green, pal->accent2,
      pal->accent1, pal->ansi_cyan, pal->ansi_blue, pal->accent1,
      pal->ansi_yellow, pal->accent2, pal->ansi_red, pal->accent1,
      pal->ansi_yellow, pal->ansi_red, pal->ansi_cyan, pal->accent1,
      pal->accent2, pal->ansi_magenta, pal->accent2, pal->ansi_red,
      pal->ansi_green, pal->accent1, pal->ansi_red);
  g_file_set_contents(tpath, theme, -1, NULL);
  g_free(theme);

  char *cfg = g_build_filename(g_get_home_dir(), ".config/btop/btop.conf", NULL);
  char *txt = NULL;
  if (g_file_get_contents(cfg, &txt, NULL, NULL) && is_writable_or_new(cfg)) {
    GString *out = g_string_new("");
    char **lines = g_strsplit(txt, "\n", -1);
    gboolean replaced = FALSE;
    for (int i = 0; lines[i]; i++) {
      if (g_str_has_prefix(lines[i], "color_theme =")) {
        g_string_append_printf(out, "color_theme = \"%s\"\n", tpath);
        replaced = TRUE;
      } else {
        g_string_append(out, lines[i]);
        g_string_append_c(out, '\n');
      }
    }
    g_strfreev(lines);
    if (!replaced)
      g_string_append_printf(out, "color_theme = \"%s\"\n", tpath);
    g_file_set_contents(cfg, out->str, -1, NULL);
    g_string_free(out, TRUE);
  }
  g_free(txt);
  g_free(cfg);
  g_free(tpath);
  g_free(dir);

  signal_proc_like("btop", SIGUSR2);
}

static void apply_target_yazi(const Palette *pal) {
  char *fdir = g_build_filename(g_get_home_dir(),
                                ".config/yazi/flavors/rehamprism.yazi", NULL);
  g_mkdir_with_parents(fdir, 0755);
  char *fpath = g_build_filename(fdir, "flavor.toml", NULL);
  char *toml = g_strdup_printf(
      "# RehamPrism Dynamic Yazi Flavor\n"
      "[mgr]\n"
      "cwd = { fg = \"%s\" }\n"
      "hovered = { fg = \"%s\", bg = \"%s\", bold = true }\n"
      "preview_hovered = { underline = true }\n"
      "find_keyword = { fg = \"%s\", bold = true, italic = true }\n"
      "find_position = { fg = \"%s\", bg = \"reset\", italic = true }\n"
      "marker_copied = { fg = \"%s\", bg = \"%s\" }\n"
      "marker_cut = { fg = \"%s\", bg = \"%s\" }\n"
      "marker_selected = { fg = \"%s\", bg = \"%s\" }\n"
      "border_symbol = \"│\"\n"
      "border_style = { fg = \"%s\" }\n\n"
      "[tabs]\n"
      "active = { fg = \"%s\", bg = \"%s\", bold = true }\n"
      "inactive = { fg = \"%s\", bg = \"%s\" }\n\n"
      "[mode]\n"
      "normal_main = { fg = \"%s\", bg = \"%s\", bold = true }\n"
      "normal_alt = { fg = \"%s\", bg = \"%s\" }\n"
      "select_main = { fg = \"%s\", bg = \"%s\", bold = true }\n"
      "select_alt = { fg = \"%s\", bg = \"%s\" }\n"
      "unset_main = { fg = \"%s\", bg = \"%s\", bold = true }\n"
      "unset_alt = { fg = \"%s\", bg = \"%s\" }\n\n"
      "[status]\n"
      "overall = { fg = \"%s\", bg = \"%s\" }\n"
      "progress_label = { fg = \"%s\", bold = true }\n"
      "progress_normal = { fg = \"%s\", bg = \"%s\" }\n\n"
      "[input]\n"
      "border = { fg = \"%s\" }\n"
      "title = { fg = \"%s\" }\n"
      "value = { fg = \"%s\" }\n"
      "selected = { reversed = true }\n",
      pal->accent1, pal->bg_deep, pal->accent1, pal->ansi_yellow, pal->accent2,
      pal->ansi_green, pal->ansi_green, pal->ansi_red, pal->ansi_red,
      pal->accent1, pal->accent1, pal->bg_border, pal->bg_deep, pal->accent1,
      pal->fg_muted2, pal->bg_card, pal->bg_deep, pal->accent1, pal->accent1,
      pal->bg_card, pal->bg_deep, pal->accent2, pal->accent2, pal->bg_card,
      pal->bg_deep, pal->ansi_red, pal->ansi_red, pal->bg_card, pal->fg_main,
      pal->bg_bar, pal->fg_main, pal->accent1, pal->bg_elevated, pal->accent1,
      pal->fg_main, pal->fg_main);
  g_file_set_contents(fpath, toml, -1, NULL);
  g_free(toml);
  g_free(fpath);
  g_free(fdir);

  char *tpath =
      g_build_filename(g_get_home_dir(), ".config/yazi/theme.toml", NULL);
  char *txt = NULL;
  if (!g_file_get_contents(tpath, &txt, NULL, NULL)) {
    if (is_writable_or_new(tpath)) {
      g_file_set_contents(
          tpath, "[flavor]\ndark = \"rehamprism\"\nlight = \"rehamprism\"\n",
          -1, NULL);
    }
  } else {
    if (!strstr(txt, "[flavor]") && is_writable_or_new(tpath)) {
      char *upd = g_strdup_printf(
          "[flavor]\ndark = \"rehamprism\"\nlight = \"rehamprism\"\n\n%s",
          txt);
      g_file_set_contents(tpath, upd, -1, NULL);
      g_free(upd);
    }
    g_free(txt);
  }
  g_free(tpath);
}

static void apply_target_cava(const Palette *pal) {
  char *dir = g_build_filename(g_get_home_dir(), ".config/cava", NULL);
  g_mkdir_with_parents(dir, 0755);
  char *cpath = g_build_filename(dir, "config", NULL);
  if (is_writable_or_new(cpath)) {
    char *txt = NULL;
    gboolean exists = g_file_get_contents(cpath, &txt, NULL, NULL);
    GString *out = g_string_new("");
    gboolean has_color_sec = FALSE;
    gboolean wrote_blk = FALSE;

    char *blk = g_strdup_printf(
        "# >>> RehamPrism >>>\n"
        "gradient = 1\n"
        "gradient_count = 3\n"
        "gradient_color_1 = '%s'\n"
        "gradient_color_2 = '%s'\n"
        "gradient_color_3 = '%s'\n"
        "# <<< RehamPrism <<<\n",
        pal->accent1, pal->accent2, pal->accent3);

    if (exists) {
      char **lines = g_strsplit(txt, "\n", -1);
      gboolean in_color = FALSE;
      gboolean in_rp = FALSE;
      for (int i = 0; lines[i]; i++) {
        const char *ln = lines[i];
        if (!in_rp && g_str_has_prefix(ln, "# >>> RehamPrism >>>")) {
          in_rp = TRUE;
          continue;
        }
        if (in_rp) {
          if (g_str_has_prefix(ln, "# <<< RehamPrism <<<"))
            in_rp = FALSE;
          continue;
        }
        if (ln[0] == '[') {
          if (in_color && !wrote_blk) {
            g_string_append(out, blk);
            wrote_blk = TRUE;
          }
          in_color = (g_str_has_prefix(ln, "[color]"));
          if (in_color)
            has_color_sec = TRUE;
        } else if (in_color && (g_str_has_prefix(ln, "gradient") ||
                                g_str_has_prefix(ln, "; gradient"))) {
          continue;
        }
        g_string_append(out, ln);
        g_string_append_c(out, '\n');
      }
      g_strfreev(lines);
      g_free(txt);
    }
    if (!has_color_sec) {
      g_string_append(out, "\n[color]\n");
      g_string_append(out, blk);
    } else if (!wrote_blk) {
      g_string_append(out, blk);
    }
    g_file_set_contents(cpath, out->str, -1, NULL);
    g_free(blk);
    g_string_free(out, TRUE);
  }
  g_free(cpath);
  g_free(dir);

  signal_proc_like("cava", SIGUSR1);
}

static void pal_to_hex11(const Palette *pal, char out_h[11][8]) {
  memcpy(out_h[0], pal->bg_deep, 8);
  memcpy(out_h[1], pal->bg_bar, 8);
  memcpy(out_h[2], pal->bg_card, 8);
  memcpy(out_h[3], pal->bg_elevated, 8);
  memcpy(out_h[4], pal->bg_border, 8);
  memcpy(out_h[5], pal->fg_main, 8);
  memcpy(out_h[6], pal->fg_muted1, 8);
  memcpy(out_h[7], pal->fg_muted2, 8);
  memcpy(out_h[8], pal->accent1, 8);
  memcpy(out_h[9], pal->accent2, 8);
  memcpy(out_h[10], pal->accent3, 8);
}

static void read_target_palette(const char *tag, char out_old[11][8]) {
  read_saved_palette(NULL, out_old);
  if (!tag)
    return;
  char *fname = g_strdup_printf("state_%s", tag);
  char *path =
      g_build_filename(g_get_home_dir(), ".config/rehamprism", fname, NULL);
  g_free(fname);
  char *txt = NULL;
  if (g_file_get_contents(path, &txt, NULL, NULL)) {
    char *line = txt;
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
    g_free(txt);
  }
  g_free(path);
}

static void save_target_palette(const char *tag, char new_h[11][8]) {
  if (!tag)
    return;
  char *fname = g_strdup_printf("state_%s", tag);
  char *path =
      g_build_filename(g_get_home_dir(), ".config/rehamprism", fname, NULL);
  g_free(fname);
  GString *st = g_string_new("");
  for (int i = 0; i < 11; i++)
    g_string_append_printf(st, "%s\n", new_h[i]);
  g_file_set_contents(path, st->str, -1, NULL);
  g_string_free(st, TRUE);
  g_free(path);
}

static void sync_all_themes(const Palette *pal) {
  char old_h[11][8];
  char new_h[11][8];
  pal_to_hex11(pal, new_h);

  if (g_state.cfg.quickshell) {
    read_target_palette("quickshell", old_h);
    if (apply_target_quickshell(pal, old_h, new_h))
      save_target_palette("quickshell", new_h);
  }
  if (g_state.cfg.waybar) {
    read_target_palette("waybar", old_h);
    apply_target_waybar(pal, old_h, new_h);
    save_target_palette("waybar", new_h);
  }
  if (g_state.cfg.hyprpanel)
    apply_target_hyprpanel(pal);
  if (g_state.cfg.ags) {
    read_target_palette("ags", old_h);
    apply_target_scss_bar(
        ".config/ags", "style.scss", "@import './rehamprism-colors.scss';",
        "command -v ags >/dev/null 2>&1 && (ags -q; nohup ags >/dev/null 2>&1 &) || true",
        pal, old_h, new_h);
    save_target_palette("ags", new_h);
  }
  if (g_state.cfg.eww) {
    read_target_palette("eww", old_h);
    apply_target_scss_bar(
        ".config/eww", "eww.scss", "@import \"./rehamprism-colors.scss\";",
        "eww reload >/dev/null 2>&1 || true", pal, old_h, new_h);
    save_target_palette("eww", new_h);
  }
  if (g_state.cfg.polybar) {
    read_target_palette("polybar", old_h);
    apply_target_polybar(pal, old_h, new_h);
    save_target_palette("polybar", new_h);
  }
  if (g_state.cfg.swaync) {
    read_target_palette("swaync", old_h);
    apply_target_swaync(pal, old_h, new_h);
    save_target_palette("swaync", new_h);
  }
  if (g_state.cfg.kitty)
    apply_target_kitty(pal);
  if (g_state.cfg.foot)
    apply_target_foot(pal);
  if (g_state.cfg.ghostty)
    apply_target_ghostty(pal);
  if (g_state.cfg.alacritty)
    apply_target_alacritty(pal);
  if (g_state.cfg.wezterm)
    apply_target_wezterm(pal);
  if (g_state.cfg.starship) {
    read_target_palette("starship", old_h);
    if (apply_target_starship(old_h, new_h))
      save_target_palette("starship", new_h);
  }
  if (g_state.cfg.hyprland)
    apply_target_hyprland(pal);
  if (g_state.cfg.niri)
    apply_target_niri(pal);
  if (g_state.cfg.sway)
    apply_target_sway(pal);
  if (g_state.cfg.rofi)
    apply_target_rofi(pal);
  if (g_state.cfg.wofi)
    apply_target_wofi(pal);
  if (g_state.cfg.fuzzel)
    apply_target_fuzzel(pal);
  if (g_state.cfg.hyprlock)
    apply_target_hyprlock(pal);
  if (g_state.cfg.notif)
    apply_target_notif(pal);
  if (g_state.cfg.gtk34)
    apply_target_gtk34(pal);
  if (g_state.cfg.pywalfox)
    apply_target_pywalfox(pal);
  if (g_state.cfg.neovim)
    apply_target_neovim(pal);
  if (g_state.cfg.btop)
    apply_target_btop(pal);
  if (g_state.cfg.yazi)
    apply_target_yazi(pal);
  if (g_state.cfg.cava)
    apply_target_cava(pal);
  if (g_state.cfg.vesktop)
    apply_target_vesktop(pal);
  if (g_state.cfg.discord_clients)
    apply_target_discord_clients(pal);

  export_universal_palette(pal);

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
      char *hash = g_compute_checksum_for_string(G_CHECKSUM_MD5, wp, -1);
      char *thumb = g_strdup_printf("%s/.cache/rehamprism/thumbs/v6-%s.jpg",
                                    g_get_home_dir(), hash);
      extract_palette(wp, thumb, vid, pal);
      g_free(thumb);
      g_free(hash);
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
  if (!path)
    return FALSE;
  const char *dot = strrchr(path, '.');
  return dot && strcasecmp(dot, ".gif") == 0;
}

static char *build_transition_args(const char **out_wait_sec) {
  const char *t = sanitize_transition(g_state.cfg.transition);
  if (strcmp(t, "grow") == 0) {
    if (out_wait_sec)
      *out_wait_sec = "0.65";
    return g_strdup(
        "--transition-type grow --transition-pos center "
        "--transition-step 16 --transition-duration 0.65 "
        "--transition-bezier 0.22,1,0.36,1 --transition-fps 60");
  }
  if (strcmp(t, "wipe") == 0) {
    if (out_wait_sec)
      *out_wait_sec = "0.60";
    return g_strdup(
        "--transition-type wipe --transition-angle 30 "
        "--transition-step 16 --transition-duration 0.60 "
        "--transition-bezier 0.22,1,0.36,1 --transition-fps 60");
  }
  if (strcmp(t, "outer") == 0) {
    if (out_wait_sec)
      *out_wait_sec = "0.65";
    return g_strdup(
        "--transition-type outer --transition-pos center "
        "--transition-step 16 --transition-duration 0.65 "
        "--transition-bezier 0.22,1,0.36,1 --transition-fps 60");
  }
  if (strcmp(t, "fade") == 0) {
    if (out_wait_sec)
      *out_wait_sec = "0.55";
    return g_strdup(
        "--transition-type fade --transition-step 14 "
        "--transition-duration 0.55 --transition-bezier 0.22,1,0.36,1 "
        "--transition-fps 60");
  }
  if (strcmp(t, "random") == 0) {
    if (out_wait_sec)
      *out_wait_sec = "0.65";
    return g_strdup(
        "--transition-type random --transition-step 18 "
        "--transition-duration 0.65 --transition-bezier 0.22,1,0.36,1 "
        "--transition-fps 60");
  }
  if (out_wait_sec)
    *out_wait_sec = "0.68";
  return g_strdup(
      "--transition-type wave --transition-angle 30 --transition-wave 24,12 "
      "--transition-step 18 --transition-duration 0.68 "
      "--transition-bezier 0.22,1,0.36,1 --transition-fps 60");
}

static void apply_wallpaper_media(const char *path, const char *thumb_path,
                                  gboolean is_video, gboolean sync_colors) {
  char *last_file = g_build_filename(g_get_home_dir(),
                                     ".config/rehamprism/last_wallpaper", NULL);
  g_file_set_contents(last_file, path, -1, NULL);
  g_free(last_file);

  gboolean had_mpv =
      proc_is_running("mpvpaper") || proc_is_running("mpvpaper-holder");
  gboolean had_other =
      proc_is_running("hyprpaper") || proc_is_running("swaybg");
  if (had_mpv) {
    kill_proc_like("mpvpaper");
    kill_proc_like("mpvpaper-holder");
  }
  if (had_other) {
    kill_proc_like("hyprpaper");
    kill_proc_like("swaybg");
  }
  if (had_mpv || had_other)
    usleep(45000);

  gboolean has_daemon = tool_available("awww") || tool_available("swww");
  gboolean use_mpv_for_gif =
      !is_video && path_is_gif(path) && !has_daemon &&
      tool_available("mpvpaper");

  const char *wait_sec = "0.68";
  char *targs = build_transition_args(&wait_sec);
  char *q = g_shell_quote(path);
  char *qt = thumb_path ? g_shell_quote(thumb_path) : g_strdup("''");
  char *cmd = NULL;

  const char *mpv_opts =
      "no-audio loop panscan=1.0 hwdec=auto scale=bilinear cscale=bilinear "
      "dscale=bilinear interpolation=no";
  const char *awww_start = proc_is_running("awww-daemon")
                               ? ""
                               : "(nohup awww-daemon >/dev/null 2>&1 &); ";
  const char *swww_start = proc_is_running("swww-daemon")
                               ? ""
                               : "(nohup swww-daemon >/dev/null 2>&1 &); ";

  if (is_video) {
    if (has_daemon) {
      cmd = g_strdup_printf(
          "vf=\"/tmp/rehamprism-vidframe.jpg\"; "
          "ffmpeg -y -loglevel error -noaccurate_seek -ss 0 -i %s -frames:v 1 "
          "-q:v 4 \"$vf\" >/dev/null 2>&1 || vf=%s; "
          "if [ -n \"$vf\" ] && [ -s \"$vf\" ]; then "
          "if command -v awww >/dev/null 2>&1; then "
          "%si=0; while [ $i -lt 25 ]; do awww query >/dev/null 2>&1 && break; "
          "sleep 0.05; i=$((i+1)); done; "
          "awww img \"$vf\" %s >/dev/null 2>&1 && sleep %s; "
          "elif command -v swww >/dev/null 2>&1; then "
          "%si=0; while [ $i -lt 25 ]; do swww query >/dev/null 2>&1 && break; "
          "sleep 0.05; i=$((i+1)); done; "
          "swww img \"$vf\" %s >/dev/null 2>&1 && sleep %s; "
          "fi; "
          "fi; "
          "nohup mpvpaper -o \"%s\" \"*\" %s >/tmp/rehamprism-wp.log 2>&1 &",
          q, qt, awww_start, targs, wait_sec, swww_start, targs, wait_sec,
          mpv_opts, q);
    } else {
      cmd = g_strdup_printf(
          "nohup mpvpaper -o \"%s\" \"*\" %s >/tmp/rehamprism-wp.log 2>&1 &",
          mpv_opts, q);
    }
  } else if (use_mpv_for_gif) {
    kill_proc_like("awww-daemon");
    kill_proc_like("swww-daemon");
    usleep(70000);
    cmd = g_strdup_printf(
        "nohup mpvpaper -o \"%s\" \"*\" %s >/tmp/rehamprism-wp.log 2>&1 &",
        mpv_opts, q);
  } else {
    cmd = g_strdup_printf(
        "if command -v awww >/dev/null 2>&1; then "
        "%si=0; while [ $i -lt 30 ]; do awww query >/dev/null 2>&1 && break; "
        "sleep 0.05; i=$((i+1)); done; "
        "awww img %s %s || nohup mpvpaper -o \"%s\" \"*\" %s "
        ">/tmp/rehamprism-wp.log 2>&1 & "
        "elif command -v swww >/dev/null 2>&1; then "
        "%si=0; while [ $i -lt 30 ]; do swww query >/dev/null 2>&1 && break; "
        "sleep 0.05; i=$((i+1)); done; "
        "swww img %s %s || nohup mpvpaper -o \"%s\" \"*\" %s "
        ">/tmp/rehamprism-wp.log 2>&1 & "
        "elif command -v hyprpaper >/dev/null 2>&1; then "
        "(nohup hyprpaper >/dev/null 2>&1 &); sleep 0.4; "
        "hyprctl hyprpaper unload all >/dev/null 2>&1; "
        "hyprctl hyprpaper preload %s >/dev/null 2>&1; "
        "hyprctl hyprpaper wallpaper \",%s\" >/dev/null 2>&1; "
        "elif command -v swaybg >/dev/null 2>&1; then "
        "(nohup swaybg -i %s -m fill >/dev/null 2>&1 &); "
        "else "
        "nohup mpvpaper -o \"%s\" \"*\" %s >/tmp/rehamprism-wp.log 2>&1 & "
        "fi",
        awww_start, q, targs, mpv_opts, q, swww_start, q, targs, mpv_opts, q,
        q, q, q, mpv_opts, q);
  }
  g_free(targs);
  g_free(qt);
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

static WallItem *selected_item(void);

static gboolean on_thumb_ready_idle(gpointer data) {
  IdleThumbUpdate *u = (IdleThumbUpdate *)data;
  if (!g_atomic_int_get(&g_state.quitting) && u->pic &&
      GTK_IS_PICTURE(u->pic)) {
    if (u->load_path && file_non_empty(u->load_path)) {
      gtk_picture_set_filename(GTK_PICTURE(u->pic), u->load_path);
      gtk_widget_queue_draw(u->pic);
      WallItem *cur = selected_item();
      if (cur && cur->pic == u->pic && !cur->has_pal) {
        extract_palette(cur->path, cur->thumb, cur->is_video, &cur->cached_pal);
        cur->has_pal = TRUE;
        g_state.preview_pal = cur->cached_pal;
        g_state.has_preview_pal = TRUE;
        if (g_state.swatch_area)
          gtk_widget_queue_draw(g_state.swatch_area);
        if (g_state.accent_hex_lbl) {
          char *hx = g_strdup_printf("%s  %s", cur->cached_pal.accent1,
                                     cur->cached_pal.accent2);
          gtk_label_set_text(GTK_LABEL(g_state.accent_hex_lbl), hx);
          g_free(hx);
        }
      }
    }
  }
  if (u->pic)
    g_object_unref(u->pic);
  g_free(u->load_path);
  g_free(u);
  return G_SOURCE_REMOVE;
}

static GdkPixbuf *make_cover_thumb(const char *path) {
  int iw = 0, ih = 0;
  GdkPixbuf *src = NULL;
  if (gdk_pixbuf_get_file_info(path, &iw, &ih) != NULL && iw > 0 && ih > 0) {
    double s = MAX((double)THUMB_W / iw, (double)THUMB_H / ih);
    int lw = MAX(THUMB_W, (int)llround(iw * s));
    int lh = MAX(THUMB_H, (int)llround(ih * s));
    if (lw > THUMB_W * 4)
      lw = THUMB_W * 4;
    if (lh > THUMB_H * 4)
      lh = THUMB_H * 4;
    src = gdk_pixbuf_new_from_file_at_scale(path, lw, lh, TRUE, NULL);
  } else {
    src = gdk_pixbuf_new_from_file_at_scale(path, THUMB_W * 2, THUMB_H * 2,
                                            TRUE, NULL);
  }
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
  GdkPixbuf *scaled =
      (nw == sw && nh == sh)
          ? g_object_ref(src)
          : gdk_pixbuf_scale_simple(src, nw, nh, GDK_INTERP_BILINEAR);
  g_object_unref(src);
  if (!scaled)
    return NULL;
  int ox = MAX(0, (nw - THUMB_W) / 2);
  int oy = MAX(0, (nh - THUMB_H) / 2);
  int cw = MIN(THUMB_W, nw - ox);
  int ch = MIN(THUMB_H, nh - oy);
  GdkPixbuf *sub = gdk_pixbuf_new_subpixbuf(scaled, ox, oy, cw, ch);
  GdkPixbuf *out = sub ? gdk_pixbuf_copy(sub) : NULL;
  if (sub)
    g_object_unref(sub);
  g_object_unref(scaled);
  return out;
}

static void thumb_task_func(gpointer data, gpointer user_data) {
  (void)user_data;
  WallItem *it = (WallItem *)data;
  if (!it)
    return;
  
  wall_item_ref(it);
  
  if (g_atomic_int_get(&g_state.quitting) || file_non_empty(it->thumb)) {
    wall_item_unref(it);
    return;
  }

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
  
  wall_item_unref(it);
}

static void scan_dir(const char *dir_path, int depth, GHashTable *seen) {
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
      scan_dir(full, depth + 1, seen);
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

    if (g_hash_table_contains(seen, full)) {
      g_free(full);
      continue;
    }

    WallItem *it = g_new0(WallItem, 1);
    it->path = full;
    it->name = g_strdup(name);
    it->ext = g_strdup(ext);
    it->is_video = vid;
    it->is_gif = (strcasecmp(ext, "GIF") == 0);
    it->ref_count = 1;

    char *hash = g_compute_checksum_for_string(G_CHECKSUM_MD5, full, -1);
    it->thumb = g_strdup_printf("%s/.cache/rehamprism/thumbs/v6-%s.jpg",
                                g_get_home_dir(), hash);
    g_free(hash);

    g_hash_table_add(seen, it->path);
    g_ptr_array_add(g_state.items, it);
  }
  g_dir_close(d);
}

static gint cmp_wall_items(gconstpointer a, gconstpointer b) {
  const WallItem *wa = *(const WallItem *const *)a;
  const WallItem *wb = *(const WallItem *const *)b;
  return strcasecmp(wa->name, wb->name);
}

static void load_favorites(void);
static void prune_thumb_cache(void);

static void wall_item_ref(WallItem *it) {
  if (it)
    g_atomic_int_inc(&it->ref_count);
}

static void wall_item_unref(WallItem *it) {
  if (!it)
    return;
  if (g_atomic_int_dec_and_test(&it->ref_count))
    free_wall_item(it);
}

static void free_wall_item(WallItem *it) {
  if (!it)
    return;
  g_free(it->path);
  g_free(it->name);
  g_free(it->thumb);
  g_free(it->ext);
  g_free(it->dims);
  // Do NOT unref GTK widgets (child, card, pic, fav_badge) - they are owned by
  // parent containers (GtkFlowBox) and will be automatically destroyed when
  // the flowbox/window is destroyed. Calling g_object_unref() on them causes
  // double-free errors during window destruction.
  g_free(it);
}

static void free_all_wallpapers(void) {
  if (g_state.items) {
    for (guint i = 0; i < g_state.items->len; i++) {
      WallItem *it = g_ptr_array_index(g_state.items, i);
      wall_item_unref(it);
    }
    g_ptr_array_free(g_state.items, TRUE);
    g_state.items = NULL;
  }
  if (g_state.favs) {
    g_hash_table_destroy(g_state.favs);
    g_state.favs = NULL;
  }
  g_free(g_state.current_wallpaper);
  g_state.current_wallpaper = NULL;
}

static void load_all_wallpapers(const char *override_dir) {
  free_all_wallpapers();
  g_state.items = g_ptr_array_new();

  char *thumbs_dir =
      g_build_filename(g_get_home_dir(), ".cache/rehamprism/thumbs", NULL);
  g_mkdir_with_parents(thumbs_dir, 0755);
  g_free(thumbs_dir);

  load_favorites();
  GHashTable *seen = g_hash_table_new(g_str_hash, g_str_equal);

  if (override_dir && g_file_test(override_dir, G_FILE_TEST_IS_DIR)) {
    scan_dir(override_dir, 0, seen);
  } else {
    char *dirs_file =
        g_build_filename(g_get_home_dir(), ".config/rehamprism/dirs.txt", NULL);
    char *txt = NULL;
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
          scan_dir(expanded, 0, seen);
        g_free(expanded);
      }
      g_strfreev(lines);
      g_free(txt);
    }
    g_free(dirs_file);

    if (g_state.items->len == 0) {
      char *def_dir = g_build_filename(g_get_home_dir(), "Pictures/walls", NULL);
      if (g_file_test(def_dir, G_FILE_TEST_IS_DIR))
        scan_dir(def_dir, 0, seen);
      g_free(def_dir);
    }
  }
  g_hash_table_destroy(seen);

  for (guint i = 0; i < g_state.items->len; i++) {
    WallItem *it = g_ptr_array_index(g_state.items, i);
    it->is_fav = g_hash_table_contains(g_state.favs, it->path);
  }
  g_ptr_array_sort(g_state.items, cmp_wall_items);
  if (!override_dir)
    prune_thumb_cache();
}

// Read the last applied wallpaper so we can mark it with a check

static void load_favorites(void) {
  if (!g_state.favs)
    g_state.favs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  char *path = g_build_filename(g_get_home_dir(), ".config/rehamprism/favorites.txt", NULL);
  char *txt = NULL;
  if (g_file_get_contents(path, &txt, NULL, NULL)) {
    char **lines = g_strsplit(txt, "\n", -1);
    for (int i = 0; lines[i]; i++) {
      g_strstrip(lines[i]);
      if (lines[i][0] != '\0')
        g_hash_table_add(g_state.favs, g_strdup(lines[i]));
    }
    g_strfreev(lines);
    g_free(txt);
  }
  g_free(path);
}

static void save_favorites(void) {
  if (!g_state.favs)
    return;
  GString *out = g_string_new("");
  GHashTableIter it;
  gpointer key;
  g_hash_table_iter_init(&it, g_state.favs);
  while (g_hash_table_iter_next(&it, &key, NULL)) {
    g_string_append_printf(out, "%s\n", (const char *)key);
  }
  char *path = g_build_filename(g_get_home_dir(), ".config/rehamprism/favorites.txt", NULL);
  g_file_set_contents(path, out->str, -1, NULL);
  g_string_free(out, TRUE);
  g_free(path);
}

static void prune_thumb_cache(void) {
  char *tdir = g_build_filename(g_get_home_dir(), ".cache/rehamprism/thumbs", NULL);
  GDir *d = g_dir_open(tdir, 0, NULL);
  if (!d) { g_free(tdir); return; }
  GHashTable *valid = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
  for (guint i = 0; i < g_state.items->len; i++) {
    WallItem *it = g_ptr_array_index(g_state.items, i);
    g_hash_table_add(valid, g_path_get_basename(it->thumb));
  }
  const char *name;
  while ((name = g_dir_read_name(d)) != NULL) {
    if (!g_hash_table_contains(valid, name)) {
      char *full = g_build_filename(tdir, name, NULL);
      unlink(full);
      g_free(full);
    }
  }
  g_hash_table_destroy(valid);
  g_dir_close(d);
  g_free(tdir);
}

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
  if (g_state.filter_mode == 1 && !it->is_fav)
    return FALSE;
  if (g_state.filter_mode == 2 && !it->is_video && !it->is_gif)
    return FALSE;
  if (g_state.filter_mode == 3 && (it->is_video || it->is_gif))
    return FALSE;
  if (g_state.current_filter[0] == '\0')
    return TRUE;
  return it->name && strcasestr(it->name, g_state.current_filter) != NULL;
}

static void update_count_label(void) {
  int total = g_state.items ? (int)g_state.items->len : 0;
  int shown = 0;
  if (g_state.items) {
    for (guint i = 0; i < g_state.items->len; i++) {
      WallItem *it = g_ptr_array_index(g_state.items, i);
      if (item_matches_filter(it))
        shown++;
    }
  }

  if (g_state.empty_lbl) {
    if (total > 0 && shown == 0) {
      if (g_state.current_filter[0] != '\0') {
        char *msg =
            g_strdup_printf("no wallpapers match “%s”", g_state.current_filter);
        gtk_label_set_text(GTK_LABEL(g_state.empty_lbl), msg);
        g_free(msg);
      } else if (g_state.filter_mode == 1) {
        gtk_label_set_text(GTK_LABEL(g_state.empty_lbl),
                           "no pinned wallpapers yet (ctrl+d to pin)");
      } else if (g_state.filter_mode == 2) {
        gtk_label_set_text(GTK_LABEL(g_state.empty_lbl),
                           "no video or gif wallpapers found");
      } else {
        gtk_label_set_text(GTK_LABEL(g_state.empty_lbl),
                           "no image wallpapers found");
      }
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

static void update_pos_label(void) {
  if (!g_state.pos_lbl)
    return;
  WallItem *sel = selected_item();
  int shown = 0;
  int sel_pos = 0;
  if (g_state.items) {
    for (guint i = 0; i < g_state.items->len; i++) {
      WallItem *it = g_ptr_array_index(g_state.items, i);
      if (!item_matches_filter(it))
        continue;
      shown++;
      if (it == sel)
        sel_pos = shown;
    }
  }
  char *txt = g_strdup_printf("%d / %d", sel_pos, shown);
  gtk_label_set_text(GTK_LABEL(g_state.pos_lbl), txt);
  g_free(txt);
}

typedef struct {
  WallItem *item;
  char *dims;
} VideoMetaIdle;

static void update_top_info(WallItem *sel);

static gboolean on_video_meta_idle(gpointer data) {
  VideoMetaIdle *m = (VideoMetaIdle *)data;
  if (!g_atomic_int_get(&g_state.quitting) && m->item) {
    if (m->dims && m->dims[0] != '\0') {
      g_free(m->item->dims);
      m->item->dims = g_strdup(m->dims);
      if (selected_item() == m->item)
        update_top_info(m->item);
    }
    wall_item_unref(m->item);
  }
  g_free(m->dims);
  g_free(m);
  return G_SOURCE_REMOVE;
}

static gpointer video_meta_worker(gpointer data) {
  WallItem *it = (WallItem *)data;
  if (!it)
    return NULL;
  
  wall_item_ref(it);
  
  if (g_atomic_int_get(&g_state.quitting)) {
    wall_item_unref(it);
    return NULL;
  }
  
  char *q = g_shell_quote(it->path);
  char *cmd = g_strdup_printf(
      "ffprobe -v error -select_streams v:0 -show_entries stream=width,height "
      "-of csv=p=0:s=x %s 2>/dev/null",
      q);
  g_free(q);
  char buf[64] = {0};
  FILE *fp = popen(cmd, "r");
  g_free(cmd);
  if (fp) {
    if (fgets(buf, sizeof(buf), fp))
      g_strstrip(buf);
    pclose(fp);
  }
  VideoMetaIdle *m = g_new0(VideoMetaIdle, 1);
  m->item = it;
  m->dims = (buf[0] && strchr(buf, 'x'))
                ? g_strdup(buf)
                : g_strdup(it->is_video ? "video" : "—");
  g_idle_add(on_video_meta_idle, m);
  
  return NULL;
}

static void ensure_item_metadata(WallItem *it) {
  if (!it || it->meta_loaded)
    return;
  it->meta_loaded = TRUE;

  int w = 0, h = 0;
  if (!it->is_video &&
      gdk_pixbuf_get_file_info(it->path, &w, &h) != NULL && w > 0 && h > 0) {
    it->dims = g_strdup_printf("%dx%d", w, h);
  } else {
    it->dims = g_strdup(it->is_video ? "…" : "—");
    if (!it->meta_probing) {
      it->meta_probing = TRUE;
      GThread *t = g_thread_new("meta-probe", video_meta_worker, it);
      if (t)
        g_thread_unref(t);
    }
  }
}

static void update_top_info(WallItem *sel) {
  if (!g_state.top_info_lbl)
    return;
  if (!sel) {
    gtk_label_set_text(GTK_LABEL(g_state.top_info_lbl), "");
    return;
  }
  ensure_item_metadata(sel);
  char *ext_l = g_ascii_strdown(sel->ext ? sel->ext : "file", -1);
  char *txt = g_strdup_printf("%s · %s · %s",
                              sel->name ? sel->name : "—",
                              sel->dims ? sel->dims : "—", ext_l);
  gtk_label_set_text(GTK_LABEL(g_state.top_info_lbl), txt);
  g_free(txt);
  g_free(ext_l);
}

// ---------- Smooth VSync scroll (GdkFrameClock) ----------
static guint g_scroll_tick = 0;
static double g_scroll_target = 0.0;
static gint64 g_scroll_last_us = 0;

static GtkAdjustment *grid_vadjustment(void) {
  if (!g_state.scroll)
    return NULL;
  return gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(g_state.scroll));
}

static gboolean scroll_tick_cb(GtkWidget *widget, GdkFrameClock *clock,
                               gpointer data) {
  (void)widget;
  (void)data;
  GtkAdjustment *adj = grid_vadjustment();
  if (!adj || g_atomic_int_get(&g_state.quitting)) {
    g_scroll_tick = 0;
    return G_SOURCE_REMOVE;
  }
  gint64 now = gdk_frame_clock_get_frame_time(clock);
  double dt =
      (g_scroll_last_us > 0) ? (now - g_scroll_last_us) / 1000000.0 : 0.016;
  if (dt < 0.001)
    dt = 0.001;
  if (dt > 0.05)
    dt = 0.05;
  g_scroll_last_us = now;

  double cur = gtk_adjustment_get_value(adj);
  double diff = g_scroll_target - cur;
  if (fabs(diff) < 0.5) {
    gtk_adjustment_set_value(adj, g_scroll_target);
    g_scroll_tick = 0;
    return G_SOURCE_REMOVE;
  }
  double factor = 1.0 - exp(-15.0 * dt);
  gtk_adjustment_set_value(adj, cur + diff * factor);
  return G_SOURCE_CONTINUE;
}

static void animate_scroll_to(double target) {
  GtkAdjustment *adj = grid_vadjustment();
  if (!adj || !g_state.scroll)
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
  if (!g_scroll_tick) {
    g_scroll_last_us = 0;
    g_scroll_tick =
        gtk_widget_add_tick_callback(g_state.scroll, scroll_tick_cb, NULL, NULL);
  }
}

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
  if (top < cur + margin)
    animate_scroll_to(top - margin);
  else if (bottom > cur + page - margin)
    animate_scroll_to(bottom - page + margin);
}

static gboolean scroll_to_selected_idle(gpointer data) {
  (void)data;
  ensure_item_visible(selected_item());
  return G_SOURCE_REMOVE;
}

static void on_swatch_pressed(GtkGestureClick *gesture, int n_press, double x,
                              double y, gpointer user_data) {
  (void)gesture;
  (void)y;
  (void)user_data;
  if (n_press != 1 || !g_state.has_preview_pal)
    return;
  const char *cols[6] = {
      g_state.preview_pal.bg_deep, g_state.preview_pal.bg_card,
      g_state.preview_pal.fg_main, g_state.preview_pal.accent1,
      g_state.preview_pal.accent2, g_state.preview_pal.accent3};
  int idx = CLAMP((int)(x / 21.0), 0, 5);
  const char *hex = cols[idx];
  GdkDisplay *disp = gdk_display_get_default();
  if (disp) {
    GdkClipboard *cb = gdk_display_get_clipboard(disp);
    if (cb)
      gdk_clipboard_set_text(cb, hex);
  }
  if (tool_available("wl-copy")) {
    char *argv[] = {"wl-copy", "--", (char *)hex, NULL};
    g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL,
                  NULL);
  }
  char *msg = g_strdup_printf("copied %s", hex);
  set_status_msg(msg);
  g_free(msg);
}

static void draw_preview_swatches(GtkDrawingArea *area, cairo_t *cr, int width,
                                  int height, gpointer user_data) {
  (void)area;
  (void)width;
  (void)user_data;
  if (!g_state.has_preview_pal)
    return;
  const char *cols[6] = {
      g_state.preview_pal.bg_deep, g_state.preview_pal.bg_card,
      g_state.preview_pal.fg_main, g_state.preview_pal.accent1,
      g_state.preview_pal.accent2, g_state.preview_pal.accent3};
  double sz = MIN(16.0, (double)height - 2.0);
  double gap = 5.0;
  double y = ((double)height - sz) * 0.5;
  for (int i = 0; i < 6; i++) {
    double r, g, b;
    hex_to_rgb(cols[i], &r, &g, &b);
    double x = i * (sz + gap);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_rectangle(cr, x, y, sz, sz);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 0.16);
    cairo_set_line_width(cr, 1.0);
    cairo_rectangle(cr, x + 0.5, y + 0.5, sz - 1.0, sz - 1.0);
    cairo_stroke(cr);
  }
}

static void draw_pin_shape(cairo_t *cr, int width, int height, gboolean filled) {
  double s = MIN(width, height) / 20.0;
  double ox = (width - 20.0 * s) * 0.5;
  double oy = (height - 20.0 * s) * 0.5;
  cairo_translate(cr, ox, oy);
  cairo_scale(cr, s, s);
  cairo_translate(cr, 9.3, 10.7);
  cairo_rotate(cr, M_PI / 4.0);

  cairo_set_line_width(cr, 1.85);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

  cairo_move_to(cr, -3.6, -5.8);
  cairo_line_to(cr, 3.6, -5.8);
  cairo_line_to(cr, 2.3, -3.9);
  cairo_line_to(cr, 2.3, -0.5);
  cairo_line_to(cr, 4.5, 1.8);
  cairo_line_to(cr, -4.5, 1.8);
  cairo_line_to(cr, -2.3, -0.5);
  cairo_line_to(cr, -2.3, -3.9);
  cairo_close_path(cr);

  if (filled) {
    cairo_fill_preserve(cr);
  }
  cairo_stroke(cr);

  cairo_move_to(cr, 0.0, 1.8);
  cairo_line_to(cr, 0.0, 7.2);
  cairo_stroke(cr);
}

static void draw_pin_btn_icon(GtkDrawingArea *area, cairo_t *cr, int width,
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
  draw_pin_shape(cr, width, height, g_state.cur_is_fav);
}

static void draw_badge_pin(GtkDrawingArea *area, cairo_t *cr, int width,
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
  draw_pin_shape(cr, width, height, TRUE);
}

static void update_fav_btn_ui(WallItem *sel) {
  if (!g_state.top_pin_btn)
    return;
  g_state.cur_is_fav = (sel != NULL && sel->is_fav);
  gtk_widget_set_sensitive(g_state.top_pin_btn, sel != NULL);
  if (g_state.cur_is_fav)
    gtk_widget_add_css_class(g_state.top_pin_btn, "fav-active");
  else
    gtk_widget_remove_css_class(g_state.top_pin_btn, "fav-active");
  if (g_state.pin_icon_area)
    gtk_widget_queue_draw(g_state.pin_icon_area);
}

static void focus_selected_tile(void);

static void toggle_selected_favorite(void) {
  WallItem *it = selected_item();
  if (!it)
    return;
  it->is_fav = !it->is_fav;
  if (it->is_fav)
    g_hash_table_add(g_state.favs, g_strdup(it->path));
  else
    g_hash_table_remove(g_state.favs, it->path);
  save_favorites();
  if (it->fav_badge)
    gtk_widget_set_visible(it->fav_badge, it->is_fav);
  update_fav_btn_ui(it);
  if (g_state.filter_mode == 1) {
    gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(g_state.flow));
    update_count_label();
    select_first_visible();
    update_pos_label();
  }
  set_status_msg(it->is_fav ? "pinned" : "unpinned");
}

static void on_fav_btn_clicked(GtkButton *btn, gpointer user_data) {
  (void)btn;
  (void)user_data;
  toggle_selected_favorite();
}

static void on_filter_tab_clicked(GtkButton *btn, gpointer user_data) {
  (void)btn;
  int mode = GPOINTER_TO_INT(user_data);
  if (g_state.filter_mode != mode) {
    g_state.filter_mode = mode;
    for (int i = 0; i < 4; i++) {
      if (!g_state.filter_btns[i])
        continue;
      if (i == mode)
        gtk_widget_add_css_class(g_state.filter_btns[i], "ftr-tab-active");
      else
        gtk_widget_remove_css_class(g_state.filter_btns[i], "ftr-tab-active");
    }
    gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(g_state.flow));
    update_count_label();
    animate_scroll_to(0.0);
    select_first_visible();
    update_pos_label();
  }
  focus_selected_tile();
}

static void on_flow_selection_changed(GtkFlowBox *box, gpointer user_data) {
  (void)box;
  (void)user_data;
  WallItem *sel = selected_item();
  if (g_state.prev_selected && g_state.prev_selected != sel &&
      g_state.prev_selected->card) {
    gtk_widget_remove_css_class(g_state.prev_selected->card, "card-selected");
  }
  if (sel && sel->card) {
    gtk_widget_add_css_class(sel->card, "card-selected");
  }
  g_state.prev_selected = sel;

  if (g_state.ftr_apply_btn)
    gtk_widget_set_sensitive(g_state.ftr_apply_btn, sel != NULL);
  update_fav_btn_ui(sel);
  update_top_info(sel);
  update_pos_label();

  if (sel) {
    if (g_state.status_lbl && g_state.current_filter[0] == '\0')
      gtk_label_set_text(GTK_LABEL(g_state.status_lbl), "");
    if (!sel->has_pal && (file_non_empty(sel->thumb) || !sel->is_video)) {
      extract_palette(sel->path, sel->thumb, sel->is_video, &sel->cached_pal);
      sel->has_pal = TRUE;
    }
    if (sel->has_pal) {
      g_state.preview_pal = sel->cached_pal;
      g_state.has_preview_pal = TRUE;
      if (g_state.swatch_area)
        gtk_widget_queue_draw(g_state.swatch_area);
      if (g_state.accent_hex_lbl) {
        char *hx = g_strdup_printf("%s  %s", sel->cached_pal.accent1,
                                   sel->cached_pal.accent2);
        gtk_label_set_text(GTK_LABEL(g_state.accent_hex_lbl), hx);
        g_free(hx);
      }
    }
  } else {
    g_state.has_preview_pal = FALSE;
    if (g_state.swatch_area)
      gtk_widget_queue_draw(g_state.swatch_area);
    if (g_state.accent_hex_lbl)
      gtk_label_set_text(GTK_LABEL(g_state.accent_hex_lbl), "");
  }
  ensure_item_visible(sel);
}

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
  update_pos_label();
  if (!first_visible_item())
    set_status_msg(g_state.current_filter[0] ? "no matches" : "");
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

static gboolean wallpaper_backend_available(const WallItem *it) {
  if (!it)
    return FALSE;
  if (it->is_video)
    return tool_available("mpvpaper");
  if (it->is_gif && !tool_available("awww") && !tool_available("swww"))
    return tool_available("mpvpaper");
  return tool_available("awww") || tool_available("swww") ||
         tool_available("hyprpaper") || tool_available("swaybg") ||
         tool_available("mpvpaper");
}

static void apply_item_and_quit(WallItem *it) {
  if (!it)
    return;
  if (!wallpaper_backend_available(it)) {
    set_status_msg(it->is_video
                       ? "video wallpapers need mpvpaper (not installed)"
                       : it->is_gif
                             ? "gif wallpapers need mpvpaper or awww or swww"
                             : "no wallpaper backend found");
    return;
  }
  g_atomic_int_set(&g_state.quitting, 1);
  if (g_state.win)
    gtk_widget_set_visible(g_state.win, FALSE);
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
    set_status_msg("select a wallpaper first");
    return;
  }
  apply_item_and_quit(it);
}

static void show_default_status(void) {
  set_status_msg("");
}

static void switch_page(const char *page) {
  gtk_stack_set_visible_child_name(GTK_STACK(g_state.stack), page);
  gboolean is_set = (strcmp(page, "settings") == 0);
  if (g_state.swatch_area)
    gtk_widget_set_visible(g_state.swatch_area, !is_set);
  if (g_state.accent_hex_lbl)
    gtk_widget_set_visible(g_state.accent_hex_lbl, !is_set);
  if (g_state.ftr_filters_box)
    gtk_widget_set_visible(g_state.ftr_filters_box, !is_set);
  if (g_state.ftr_actions_box)
    gtk_widget_set_visible(g_state.ftr_actions_box, !is_set);
  if (g_state.hint_lbl)
    gtk_widget_set_visible(g_state.hint_lbl, is_set);
  if (is_set)
    set_status_msg("changes apply immediately");
  else
    show_default_status();
  if (!is_set)
    focus_selected_tile();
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
  set_status_msg("applied current palette to enabled targets");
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
  OPT_GHOSTTY,
  OPT_ALACRITTY,
  OPT_WEZTERM,
  OPT_STARSHIP,
  OPT_HYPRLAND,
  OPT_NIRI,
  OPT_SWAY,
  OPT_ROFI,
  OPT_WOFI,
  OPT_FUZZEL,
  OPT_HYPRLOCK,
  OPT_NOTIF,
  OPT_GTK34,
  OPT_PYWALFOX,
  OPT_NEOVIM,
  OPT_BTOP,
  OPT_YAZI,
  OPT_CAVA,
  OPT_VESKTOP,
  OPT_DISCORD_CLIENTS,
  OPT_HOOK,
  OPT_LIGHT_MODE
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
  case OPT_GHOSTTY:
    g_state.cfg.ghostty = active;
    break;
  case OPT_ALACRITTY:
    g_state.cfg.alacritty = active;
    break;
  case OPT_WEZTERM:
    g_state.cfg.wezterm = active;
    break;
  case OPT_STARSHIP:
    g_state.cfg.starship = active;
    break;
  case OPT_HYPRLAND:
    g_state.cfg.hyprland = active;
    break;
  case OPT_NIRI:
    g_state.cfg.niri = active;
    break;
  case OPT_SWAY:
    g_state.cfg.sway = active;
    break;
  case OPT_ROFI:
    g_state.cfg.rofi = active;
    break;
  case OPT_WOFI:
    g_state.cfg.wofi = active;
    break;
  case OPT_FUZZEL:
    g_state.cfg.fuzzel = active;
    break;
  case OPT_HYPRLOCK:
    g_state.cfg.hyprlock = active;
    break;
  case OPT_NOTIF:
    g_state.cfg.notif = active;
    break;
  case OPT_GTK34:
    g_state.cfg.gtk34 = active;
    break;
  case OPT_PYWALFOX:
    g_state.cfg.pywalfox = active;
    break;
  case OPT_NEOVIM:
    g_state.cfg.neovim = active;
    break;
  case OPT_BTOP:
    g_state.cfg.btop = active;
    break;
  case OPT_YAZI:
    g_state.cfg.yazi = active;
    break;
  case OPT_CAVA:
    g_state.cfg.cava = active;
    break;
  case OPT_HOOK:
    g_state.cfg.hook = active;
    break;
  case OPT_LIGHT_MODE:
    g_state.cfg.light_mode = active;
    break;
  case OPT_VESKTOP:
    g_state.cfg.vesktop = active;
    break;
  case OPT_DISCORD_CLIENTS:
    g_state.cfg.discord_clients = active;
    break;
  }
  save_settings();

  if (id == OPT_LIGHT_MODE) {
    if (g_state.items) {
      for (guint i = 0; i < g_state.items->len; i++) {
        WallItem *wi = g_ptr_array_index(g_state.items, i);
        wi->has_pal = FALSE;
      }
    }
    on_apply_now_clicked(NULL, NULL);
    WallItem *sel = selected_item();
    if (sel && (file_non_empty(sel->thumb) || !sel->is_video)) {
      extract_palette(sel->path, sel->thumb, sel->is_video, &sel->cached_pal);
      sel->has_pal = TRUE;
      g_state.preview_pal = sel->cached_pal;
      g_state.has_preview_pal = TRUE;
      if (g_state.swatch_area)
        gtk_widget_queue_draw(g_state.swatch_area);
      if (g_state.accent_hex_lbl) {
        char *hx = g_strdup_printf("%s  %s", sel->cached_pal.accent1,
                                   sel->cached_pal.accent2);
        gtk_label_set_text(GTK_LABEL(g_state.accent_hex_lbl), hx);
        g_free(hx);
      }
    }
    set_status_msg(active ? "adaptive light mode enabled"
                          : "adaptive light mode disabled");
    return;
  }

  if (active) {
    Palette pal;
    char old_h[11][8];
    char new_h[11][8];
    get_active_palette(&pal);
    pal_to_hex11(&pal, new_h);

    switch (id) {
    case OPT_QUICKSHELL: {
      read_target_palette("quickshell", old_h);
      gboolean qs_ok = apply_target_quickshell(&pal, old_h, new_h);
      if (qs_ok)
        save_target_palette("quickshell", new_h);
      set_status_msg(qs_ok ? "quickshell enabled & synced"
                           : "quickshell palette not found");
      break;
    }
    case OPT_WAYBAR:
      read_target_palette("waybar", old_h);
      apply_target_waybar(&pal, old_h, new_h);
      save_target_palette("waybar", new_h);
      set_status_msg("waybar colors synced");
      break;
    case OPT_HYPRPANEL:
      apply_target_hyprpanel(&pal);
      set_status_msg("hyprpanel theme synced");
      break;
    case OPT_AGS:
      read_target_palette("ags", old_h);
      apply_target_scss_bar(
          ".config/ags", "style.scss", "@import './rehamprism-colors.scss';",
          "command -v ags >/dev/null 2>&1 && (ags -q; nohup ags >/dev/null 2>&1 &) || true",
          &pal, old_h, new_h);
      save_target_palette("ags", new_h);
      set_status_msg("ags colors synced");
      break;
    case OPT_EWW:
      read_target_palette("eww", old_h);
      apply_target_scss_bar(
          ".config/eww", "eww.scss", "@import \"./rehamprism-colors.scss\";",
          "eww reload >/dev/null 2>&1 || true", &pal, old_h, new_h);
      save_target_palette("eww", new_h);
      set_status_msg("eww colors synced");
      break;
    case OPT_POLYBAR:
      read_target_palette("polybar", old_h);
      apply_target_polybar(&pal, old_h, new_h);
      save_target_palette("polybar", new_h);
      set_status_msg("polybar colors synced");
      break;
    case OPT_SWAYNC:
      read_target_palette("swaync", old_h);
      apply_target_swaync(&pal, old_h, new_h);
      save_target_palette("swaync", new_h);
      set_status_msg("swaync colors synced");
      break;
    case OPT_KITTY:
      apply_target_kitty(&pal);
      set_status_msg("kitty colors applied");
      break;
    case OPT_FOOT:
      apply_target_foot(&pal);
      set_status_msg("foot colors applied");
      break;
    case OPT_GHOSTTY:
      apply_target_ghostty(&pal);
      set_status_msg("ghostty colors applied");
      break;
    case OPT_ALACRITTY:
      apply_target_alacritty(&pal);
      set_status_msg("alacritty colors applied");
      break;
    case OPT_WEZTERM:
      apply_target_wezterm(&pal);
      set_status_msg("wezterm theme generated");
      break;
    case OPT_STARSHIP: {
      read_target_palette("starship", old_h);
      gboolean star_ok = apply_target_starship(old_h, new_h);
      if (star_ok)
        save_target_palette("starship", new_h);
      set_status_msg(star_ok ? "starship palette updated"
                             : "starship palette not found");
      break;
    }
    case OPT_HYPRLAND:
      apply_target_hyprland(&pal);
      set_status_msg("hyprland borders synced");
      break;
    case OPT_NIRI:
      apply_target_niri(&pal);
      set_status_msg("niri borders synced");
      break;
    case OPT_SWAY:
      apply_target_sway(&pal);
      set_status_msg("sway borders synced");
      break;
    case OPT_ROFI:
      apply_target_rofi(&pal);
      set_status_msg("rofi theme synced");
      break;
    case OPT_WOFI:
      apply_target_wofi(&pal);
      set_status_msg("wofi theme synced");
      break;
    case OPT_FUZZEL:
      apply_target_fuzzel(&pal);
      set_status_msg("fuzzel theme synced");
      break;
    case OPT_HYPRLOCK:
      apply_target_hyprlock(&pal);
      set_status_msg("hyprlock colors synced");
      break;
    case OPT_NOTIF:
      apply_target_notif(&pal);
      set_status_msg("mako / dunst notifications synced");
      break;
    case OPT_GTK34:
      apply_target_gtk34(&pal);
      set_status_msg("gtk3 / gtk4 theme updated");
      break;
    case OPT_PYWALFOX:
      apply_target_pywalfox(&pal);
      set_status_msg("pywalfox colors updated");
      break;
    case OPT_NEOVIM:
      apply_target_neovim(&pal);
      set_status_msg("neovim colorscheme generated");
      break;
    case OPT_BTOP:
      apply_target_btop(&pal);
      set_status_msg("btop theme updated");
      break;
    case OPT_YAZI:
      apply_target_yazi(&pal);
      set_status_msg("yazi flavor updated");
      break;
    case OPT_CAVA:
      apply_target_cava(&pal);
      set_status_msg("cava gradient updated");
      break;
    case OPT_HOOK:
      export_universal_palette(&pal);
      set_status_msg("user hook & universal export enabled");
      break;
    case OPT_VESKTOP:
      apply_target_vesktop(&pal);
      set_status_msg("vesktop theme updated");
      break;
    case OPT_DISCORD_CLIENTS:
      apply_target_discord_clients(&pal);
      set_status_msg("discord client themes updated");
      break;
    }
  } else {
    set_status_msg("target disabled");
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
    set_status_msg("select a wallpaper first");
}

static gboolean focus_search_idle(gpointer data) {
  (void)data;
  if (g_state.search) {
    gtk_widget_grab_focus(g_state.search);
    gtk_editable_select_region(GTK_EDITABLE(g_state.search), 0, -1);
  }
  return G_SOURCE_REMOVE;
}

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
    if (g_state.search) {
      const char *text = gtk_editable_get_text(GTK_EDITABLE(g_state.search));
      if (text && text[0] != '\0') {
        gtk_editable_set_text(GTK_EDITABLE(g_state.search), "");
        focus_selected_tile();
        return TRUE;
      }
    }
    g_atomic_int_set(&g_state.quitting, 1);
    if (g_state.win)
      gtk_widget_set_visible(g_state.win, FALSE);
    g_application_quit(G_APPLICATION(g_state.app));
    return TRUE;
  }
  if (cur_page && strcmp(cur_page, "settings") == 0)
    return FALSE;

  GtkWidget *focus =
      g_state.win ? gtk_window_get_focus(GTK_WINDOW(g_state.win)) : NULL;
  gboolean search_focused = search_has_focus();

  if ((state & GDK_CONTROL_MASK) &&
      (keyval == GDK_KEY_d || keyval == GDK_KEY_D)) {
    toggle_selected_favorite();
    return TRUE;
  }
  if ((state & GDK_CONTROL_MASK) && keyval == GDK_KEY_comma) {
    switch_page("settings");
    return TRUE;
  }
  if ((state & GDK_CONTROL_MASK) &&
      (keyval == GDK_KEY_f || keyval == GDK_KEY_F)) {
    if (!search_focused)
      g_idle_add(focus_search_idle, NULL);
    else if (g_state.search)
      gtk_editable_select_region(GTK_EDITABLE(g_state.search), 0, -1);
    return TRUE;
  }
  if (keyval == GDK_KEY_slash && !search_focused) {
    g_idle_add(focus_search_idle, NULL);
    return TRUE;
  }

  if (search_focused) {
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

  gboolean in_grid =
      (!focus || focus == g_state.flow ||
       (g_state.flow && gtk_widget_is_ancestor(focus, g_state.flow)));
  if (!in_grid)
    return FALSE;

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

  if (!(state & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK))) {
    gunichar ch = gdk_keyval_to_unicode(keyval);
    if (ch >= 0x20 && ch != 0x7f) {
      char buf[8];
      int n = g_unichar_to_utf8(ch, buf);
      buf[n] = '\0';
      const char *old = gtk_editable_get_text(GTK_EDITABLE(g_state.search));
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

static void on_transition_clicked(GtkButton *btn, gpointer user_data) {
  (void)user_data;
  const char *cur = sanitize_transition(g_state.cfg.transition);
  int next = 0;
  for (int i = 0; TRANSITION_MODES[i]; i++) {
    if (strcmp(cur, TRANSITION_MODES[i]) == 0) {
      next = TRANSITION_MODES[i + 1] ? i + 1 : 0;
      break;
    }
  }
  snprintf(g_state.cfg.transition, sizeof(g_state.cfg.transition), "%s",
           TRANSITION_MODES[next]);
  save_settings();
  gtk_button_set_label(btn, g_state.cfg.transition);
  char *msg =
      g_strdup_printf("desktop transition: %s", g_state.cfg.transition);
  set_status_msg(msg);
  g_free(msg);
}

static void add_transition_row(GtkWidget *box) {
  GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(row, "set-row");

  GtkWidget *tbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
  gtk_widget_set_hexpand(tbox, TRUE);

  GtkWidget *tlbl = gtk_label_new("desktop transition");
  gtk_widget_add_css_class(tlbl, "set-title");
  gtk_widget_set_halign(tlbl, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(tbox), tlbl);

  GtkWidget *slbl = gtk_label_new(
      "animation style when applying wallpaper (click to change)");
  gtk_widget_add_css_class(slbl, "set-sub");
  gtk_widget_set_halign(slbl, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(tbox), slbl);

  GtkWidget *btn =
      gtk_button_new_with_label(sanitize_transition(g_state.cfg.transition));
  gtk_widget_add_css_class(btn, "hdr-btn");
  gtk_widget_set_valign(btn, GTK_ALIGN_CENTER);
  g_signal_connect(btn, "clicked", G_CALLBACK(on_transition_clicked), NULL);

  gtk_box_append(GTK_BOX(row), tbox);
  gtk_box_append(GTK_BOX(row), btn);
  gtk_box_append(GTK_BOX(box), row);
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
      " border: 1px solid alpha(@rp_muted, 0.24);"
      " border-radius: 0; padding: 16px 18px;"
      " opacity: 1.0; transition: opacity 150ms ease; }\n"
      ".prism-shell.prism-entering { opacity: 0.0; }\n"

      // Top Bar: Pin (far left) · Search (middle) · Info + Count (right)
      ".grid-topbar { margin-bottom: 14px;"
      " border-bottom: 1px solid alpha(@rp_muted, 0.22); padding-bottom: 6px; }\n"
      "button.top-pin-btn { background: transparent; background-image: none;"
      " color: @rp_muted2; border: none; border-radius: 0;"
      " padding: 0 6px; min-width: 28px; min-height: 28px;"
      " box-shadow: none; text-shadow: none; -gtk-icon-shadow: none;"
      " transition: color 120ms ease, background-color 120ms ease; }\n"
      "button.top-pin-btn:hover { color: @rp_fg;"
      " background-color: alpha(@rp_card, 0.45); }\n"
      "button.top-pin-btn.fav-active { color: @rp_accent; }\n"

      "entry.prism-search { background: transparent; color: @rp_fg;"
      " border: none; border-radius: 0; padding: 0 4px; min-height: 28px;"
      " font-size: 12.5px; box-shadow: none; outline: none; }\n"
      "entry.prism-search > text { background: transparent; color: @rp_fg; }\n"
      "entry.prism-search placeholder { color: @rp_muted; }\n"
      ".search-placeholder { color: @rp_muted; font-size: 12px; }\n"

      ".top-info { color: @rp_muted2; font-family: monospace;"
      " font-size: 11px; }\n"
      ".pos-lbl { color: @rp_fg; font-family: monospace; font-size: 11px;"
      " font-weight: 600; }\n"

      // Wallpaper Cards Only (Picture-2 Style)
      "flowbox.wall-grid { background: transparent; }\n"
      "flowbox.wall-grid > flowboxchild { background: transparent;"
      " padding: 2px; border: none; outline: none; border-radius: 0; }\n"
      "flowbox.wall-grid > flowboxchild:focus { outline: none; }\n"
      ".wall-card { background: transparent; opacity: 0.85;"
      " transition: opacity 140ms ease; }\n"
      "flowbox.wall-grid > flowboxchild:hover .wall-card { opacity: 0.97; }\n"
      ".wall-card.card-selected { opacity: 1.0; }\n"

      ".card-frame { background-color: @rp_deep;"
      " border: 1px solid alpha(@rp_muted, 0.28);"
      " border-radius: 0; padding: 6px 6px 10px 6px; margin-bottom: 7px;"
      " transition: border-color 140ms ease; }\n"
      "flowbox.wall-grid > flowboxchild:hover .card-frame {"
      " border-color: alpha(@rp_accent, 0.58); }\n"
      ".wall-card.card-applied .card-frame {"
      " border-color: alpha(@rp_accent2, 0.55); }\n"
      ".wall-card.card-selected .card-frame {"
      " border-color: @rp_accent; }\n"

      ".wall-title-tag { background-color: @rp_deep; color: @rp_muted2;"
      " padding: 0 7px; margin: 0 12px; font-family: monospace;"
      " font-size: 11px; font-weight: 500;"
      " transition: color 140ms ease; }\n"
      "flowbox.wall-grid > flowboxchild:hover .wall-title-tag {"
      " color: @rp_fg; }\n"
      ".wall-card.card-selected .wall-title-tag {"
      " color: @rp_fg; font-weight: 600; }\n"

      ".applied-badge { background-color: @rp_accent; color: @rp_deep;"
      " border-radius: 0; min-width: 14px; min-height: 14px;"
      " padding: 0 4px; font-size: 9px; font-weight: 900; }\n"
      ".fav-badge { background-color: alpha(@rp_deep, 0.82); color: @rp_accent;"
      " padding: 2px; }\n"
      ".empty-lbl { color: @rp_muted; font-size: 12.5px; }\n"

      // Bottom Bar: Palette (left) · Minimal Filters & Actions (right)
      ".prism-footer { padding: 10px 2px 0 2px; }\n"
      ".accent-hex { color: @rp_muted2; font-family: monospace;"
      " font-size: 10.5px; }\n"
      ".status-lbl { color: @rp_accent; font-size: 11px; }\n"
      ".hint-lbl { color: @rp_muted; font-size: 10.5px; }\n"

      "button.ftr-tab { background: transparent; background-image: none;"
      " color: @rp_muted; border: none; border-radius: 0;"
      " padding: 2px 7px; min-height: 22px; min-width: 0;"
      " font-size: 11.5px; font-weight: 500; box-shadow: none; text-shadow: none;"
      " transition: color 120ms ease; }\n"
      "button.ftr-tab:hover { color: @rp_fg; }\n"
      "button.ftr-tab.ftr-tab-active { color: @rp_accent; font-weight: 700; }\n"
      ".ftr-sep { color: alpha(@rp_muted, 0.45); font-size: 11px;"
      " margin: 0 4px; }\n"
      "button.ftr-apply { background-color: @rp_accent; background-image: none;"
      " color: @rp_deep; border: none; border-radius: 0;"
      " padding: 0 12px; min-height: 24px; min-width: 0;"
      " font-size: 11.5px; font-weight: 700; box-shadow: none; text-shadow: none;"
      " transition: opacity 120ms ease; }\n"
      "button.ftr-apply:hover { opacity: 0.88; }\n"
      "button.ftr-apply:disabled { background-color: @rp_card;"
      " color: @rp_muted; opacity: 1.0; }\n"

      // Settings Page
      ".set-hdr { margin-bottom: 12px; }\n"
      "button.hdr-btn { background-color: @rp_bar; background-image: none;"
      " color: @rp_fg; border: 1px solid alpha(@rp_muted, 0.22);"
      " border-radius: 0; padding: 0 12px; min-height: 30px;"
      " font-size: 12px; font-weight: 600; box-shadow: none;"
      " text-shadow: none; -gtk-icon-shadow: none; }\n"
      "button.hdr-btn:hover { background-color: @rp_card;"
      " border-color: alpha(@rp_accent, 0.60); }\n"
      "button.apply-btn { background-color: @rp_accent; background-image: none;"
      " color: @rp_deep; border: none; border-radius: 0; padding: 0 14px;"
      " min-height: 30px; font-size: 12px; font-weight: 700;"
      " box-shadow: none; text-shadow: none; }\n"
      "button.apply-btn:hover { opacity: 0.88; }\n"
      ".hdr-title { color: @rp_fg; font-size: 13.5px; font-weight: 700; }\n"

      ".set-hint { color: @rp_muted; font-size: 11.5px; margin: 2px 8px 4px 8px; }\n"
      ".sec-title { color: @rp_accent; font-size: 11px; font-weight: 700;"
      " letter-spacing: 1px; margin: 14px 8px 4px 8px; }\n"
      ".set-row { background-color: @rp_bar;"
      " border: 1px solid alpha(@rp_muted, 0.14); border-radius: 0;"
      " padding: 9px 14px; margin: 2px 4px;"
      " transition: border-color 140ms ease, background-color 140ms ease; }\n"
      ".set-row:hover { background-color: @rp_card;"
      " border-color: alpha(@rp_accent, 0.35); }\n"
      ".set-title { color: @rp_fg; font-size: 12px; font-weight: 600; }\n"
      ".set-sub { color: @rp_muted; font-size: 10.5px; }\n"

      "switch { background-color: alpha(@rp_muted, 0.28);"
      " background-image: none; border-radius: 0; border: none;"
      " min-width: 40px; min-height: 22px; box-shadow: none;"
      " transition: background-color 140ms ease; }\n"
      "switch:checked { background-color: @rp_accent; background-image: none; }\n"
      "switch > slider { background-color: @rp_fg; background-image: none;"
      " border: none; box-shadow: none; border-radius: 0;"
      " min-width: 16px; min-height: 16px; margin: 3px; }\n"
      "switch:checked > slider { background-color: @rp_deep; }\n"

      // Tooltips & Scrollbar
      "tooltip, tooltip.background, window.tooltip {"
      " background-color: @rp_elev; color: @rp_fg;"
      " border: 1px solid alpha(@rp_muted, 0.25); border-radius: 0; }\n"
      "tooltip > box, window.tooltip > box { background-color: transparent; }\n"
      "scrollbar, scrollbar.vertical { background: transparent;"
      " border: none; box-shadow: none; }\n"
      "scrollbar > range > trough { background: transparent; border: none;"
      " min-width: 6px; }\n"
      "scrollbar > range > trough > slider {"
      " background-color: alpha(@rp_muted, 0.30); background-image: none;"
      " border: none; border-radius: 0; min-width: 5px; min-height: 30px;"
      " margin: 2px 1px; }\n"
      "scrollbar > range > trough > slider:hover {"
      " background-color: alpha(@rp_muted, 0.56); }\n");

  if (!g_css_provider) {
    g_css_provider = gtk_css_provider_new();
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(), GTK_STYLE_PROVIDER(g_css_provider),
        GTK_STYLE_PROVIDER_PRIORITY_USER + 100);
  }
#if GTK_CHECK_VERSION(4, 12, 0)
  gtk_css_provider_load_from_string(g_css_provider, css->str);
#else
  gtk_css_provider_load_from_data(g_css_provider, css->str, -1);
#endif
  g_string_free(css, TRUE);
}

static void compute_window_dims(int *out_w, int *out_h) {
  int w = 1100;
  int h = 650;
  GdkDisplay *display = gdk_display_get_default();
  if (display) {
    GListModel *monitors = gdk_display_get_monitors(display);
    if (monitors && g_list_model_get_n_items(monitors) > 0) {
      GdkMonitor *mon = g_list_model_get_item(monitors, 0);
      if (mon) {
        GdkRectangle geo;
        gdk_monitor_get_geometry(mon, &geo);
        int mhz = gdk_monitor_get_refresh_rate(mon);
        if (mhz > 0)
          g_state.monitor_fps = CLAMP((mhz + 500) / 1000, 60, 240);
        g_object_unref(mon);
        if (geo.width - 80 < w)
          w = geo.width - 80;
        if (geo.height - 80 < h)
          h = geo.height - 80;
      }
    }
  }
  if (w < 680)
    w = 680;
  if (h < 440)
    h = 440;
  *out_w = w;
  *out_h = h;
}

static int compute_grid_cols(int side) {
  int usable = side - 46;
  int cols = (usable + GRID_GAP) / (CARD_W + 2 * CHILD_PAD + GRID_GAP);
  if (cols < 1)
    cols = 1;
  if (cols > GRID_COLS)
    cols = GRID_COLS;
  return cols;
}

static gboolean finish_enter_anim(gpointer data) {
  GtkWidget *box = GTK_WIDGET(data);
  if (!g_atomic_int_get(&g_state.quitting) && GTK_IS_WIDGET(box))
    gtk_widget_remove_css_class(box, "prism-entering");
  g_object_unref(box);
  return G_SOURCE_REMOVE;
}

static void on_activate(GtkApplication *app, gpointer user_data) {
  (void)user_data;
  if (g_state.win) {
    gtk_window_present(GTK_WINDOW(g_state.win));
    return;
  }
  g_state.app = app;
  load_settings();
  load_dynamic_css();

  GtkWidget *win = gtk_application_window_new(app);
  g_state.win = win;
  gtk_window_set_title(GTK_WINDOW(win), "rehamprism");
  int win_w = 1100, win_h = 650;
  compute_window_dims(&win_w, &win_h);
  g_state.grid_cols = compute_grid_cols(win_w);
  gtk_window_set_default_size(GTK_WINDOW(win), win_w, win_h);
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
  gtk_widget_add_css_class(root_box, "prism-entering");
  gtk_window_set_child(GTK_WINDOW(win), root_box);

  // ---------- Pages ----------
  GtkWidget *stack = gtk_stack_new();
  g_state.stack = stack;
  gtk_stack_set_transition_type(GTK_STACK(stack),
                                GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
  gtk_stack_set_transition_duration(GTK_STACK(stack), 190);
  gtk_widget_set_vexpand(stack, TRUE);
  gtk_box_append(GTK_BOX(root_box), stack);

  // Full-Width Wallpapers Page (No Left Sidebar)
  GtkWidget *wall_page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

  // Top Bar: [Pin far-left] · [Search middle] · [Info + Count right]
  GtkWidget *topbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(topbar, "grid-topbar");

  GtkWidget *pin_btn = gtk_button_new();
  g_state.top_pin_btn = pin_btn;
  gtk_widget_add_css_class(pin_btn, "top-pin-btn");
  gtk_widget_set_focus_on_click(pin_btn, FALSE);
  gtk_widget_set_tooltip_text(pin_btn, "pin wallpaper (ctrl+d)");
  gtk_widget_set_sensitive(pin_btn, FALSE);
  GtkWidget *pin_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  GtkWidget *pin_icon = gtk_drawing_area_new();
  g_state.pin_icon_area = pin_icon;
  gtk_widget_set_size_request(pin_icon, 14, 14);
  gtk_widget_set_valign(pin_icon, GTK_ALIGN_CENTER);
  gtk_widget_set_can_target(pin_icon, FALSE);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(pin_icon),
                                 draw_pin_btn_icon, NULL, NULL);
  gtk_box_append(GTK_BOX(pin_box), pin_icon);
  GtkWidget *pin_lbl = gtk_label_new("pin");
  gtk_box_append(GTK_BOX(pin_box), pin_lbl);
  gtk_button_set_child(GTK_BUTTON(pin_btn), pin_box);
  g_signal_connect(pin_btn, "clicked", G_CALLBACK(on_fav_btn_clicked), NULL);
  gtk_box_append(GTK_BOX(topbar), pin_btn);

  GtkWidget *search = gtk_search_entry_new();
  g_state.search = search;
  gtk_widget_add_css_class(search, "prism-search");
  gtk_widget_set_hexpand(search, TRUE);

  GtkWidget *search_box = gtk_overlay_new();
  gtk_widget_set_hexpand(search_box, TRUE);
  gtk_overlay_set_child(GTK_OVERLAY(search_box), search);
#if GTK_CHECK_VERSION(4, 10, 0)
  gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(search),
                                        "search wallpapers... (/ or type)");
#else
  GtkWidget *placeholder = gtk_label_new("search wallpapers... (/ or type)");
  gtk_widget_add_css_class(placeholder, "search-placeholder");
  gtk_widget_set_halign(placeholder, GTK_ALIGN_START);
  gtk_widget_set_valign(placeholder, GTK_ALIGN_CENTER);
  gtk_widget_set_margin_start(placeholder, 30);
  gtk_widget_set_can_target(placeholder, FALSE);
  gtk_overlay_add_overlay(GTK_OVERLAY(search_box), placeholder);
  g_state.search_placeholder = placeholder;
#endif
  g_signal_connect(search, "changed", G_CALLBACK(on_search_changed), NULL);
  gtk_box_append(GTK_BOX(topbar), search_box);

  GtkWidget *top_info = gtk_label_new("");
  g_state.top_info_lbl = top_info;
  gtk_widget_add_css_class(top_info, "top-info");
  gtk_label_set_ellipsize(GTK_LABEL(top_info), PANGO_ELLIPSIZE_MIDDLE);
  gtk_label_set_max_width_chars(GTK_LABEL(top_info), 40);
  gtk_box_append(GTK_BOX(topbar), top_info);

  GtkWidget *pos_lbl = gtk_label_new("0 / 0");
  g_state.pos_lbl = pos_lbl;
  gtk_widget_add_css_class(pos_lbl, "pos-lbl");
  gtk_box_append(GTK_BOX(topbar), pos_lbl);

  gtk_box_append(GTK_BOX(wall_page), topbar);

  // Clean Grid
  GtkWidget *scroll = gtk_scrolled_window_new();
  g_state.scroll = scroll;
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_widget_set_hexpand(scroll, TRUE);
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
  gtk_widget_set_vexpand(flow, FALSE);
  gtk_widget_set_valign(flow, GTK_ALIGN_START);
  g_signal_connect(flow, "selected-children-changed",
                   G_CALLBACK(on_flow_selection_changed), NULL);
  g_signal_connect(flow, "child-activated", G_CALLBACK(on_tile_activated),
                   NULL);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), flow);

  GtkWidget *scroll_overlay = gtk_overlay_new();
  gtk_widget_set_hexpand(scroll_overlay, TRUE);
  gtk_widget_set_vexpand(scroll_overlay, TRUE);
  gtk_overlay_set_child(GTK_OVERLAY(scroll_overlay), scroll);

  GtkWidget *no_results = gtk_label_new("no wallpapers match your search");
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
        "no wallpapers found.\nadd folders to ~/.config/rehamprism/dirs.txt");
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

      GtkWidget *frame = gtk_overlay_new();
      gtk_widget_add_css_class(frame, "card-frame");
      gtk_widget_set_overflow(frame, GTK_OVERFLOW_HIDDEN);
      gtk_widget_set_size_request(frame, CARD_W, CARD_H);
      gtk_widget_set_hexpand(frame, TRUE);
      gtk_widget_set_vexpand(frame, FALSE);
      gtk_widget_set_can_target(frame, FALSE);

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
      gtk_overlay_set_child(GTK_OVERLAY(frame), pic);

      GtkWidget *applied = gtk_label_new("✓");
      gtk_widget_add_css_class(applied, "applied-badge");
      gtk_widget_set_can_target(applied, FALSE);
      gtk_label_set_xalign(GTK_LABEL(applied), 0.5f);
      gtk_widget_set_halign(applied, GTK_ALIGN_START);
      gtk_widget_set_valign(applied, GTK_ALIGN_START);
      gtk_widget_set_margin_top(applied, 5);
      gtk_widget_set_margin_start(applied, 5);
      gtk_widget_set_visible(applied, is_current);
      gtk_overlay_add_overlay(GTK_OVERLAY(frame), applied);

      GtkWidget *fav_wrap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
      it->fav_badge = fav_wrap;
      gtk_widget_add_css_class(fav_wrap, "fav-badge");
      gtk_widget_set_can_target(fav_wrap, FALSE);
      gtk_widget_set_halign(fav_wrap, GTK_ALIGN_END);
      gtk_widget_set_valign(fav_wrap, GTK_ALIGN_START);
      gtk_widget_set_margin_top(fav_wrap, 5);
      gtk_widget_set_margin_end(fav_wrap, 5);

      GtkWidget *fav_pin = gtk_drawing_area_new();
      gtk_widget_set_size_request(fav_pin, 10, 10);
      gtk_widget_set_can_target(fav_pin, FALSE);
      gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(fav_pin),
                                     draw_badge_pin, NULL, NULL);
      gtk_box_append(GTK_BOX(fav_wrap), fav_pin);
      gtk_widget_set_visible(fav_wrap, it->is_fav);
      gtk_overlay_add_overlay(GTK_OVERLAY(frame), fav_wrap);

      gtk_overlay_set_child(GTK_OVERLAY(card), frame);

      GtkWidget *name_lbl = gtk_label_new(it->name);
      gtk_widget_add_css_class(name_lbl, "wall-title-tag");
      gtk_label_set_ellipsize(GTK_LABEL(name_lbl), PANGO_ELLIPSIZE_END);
      gtk_label_set_single_line_mode(GTK_LABEL(name_lbl), TRUE);
      gtk_label_set_max_width_chars(GTK_LABEL(name_lbl), 18);
      gtk_widget_set_can_target(name_lbl, FALSE);
      gtk_widget_set_halign(name_lbl, GTK_ALIGN_CENTER);
      gtk_widget_set_valign(name_lbl, GTK_ALIGN_END);
      gtk_overlay_add_overlay(GTK_OVERLAY(card), name_lbl);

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

  // ---------- Settings Page ----------
  GtkWidget *set_page = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

  GtkWidget *set_hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
  gtk_widget_add_css_class(set_hdr, "set-hdr");
  GtkWidget *back_btn = gtk_button_new_with_label("← back");
  gtk_widget_add_css_class(back_btn, "hdr-btn");
  g_signal_connect(back_btn, "clicked", G_CALLBACK(on_back_clicked), NULL);
  gtk_box_append(GTK_BOX(set_hdr), back_btn);

  GtkWidget *stitle = gtk_label_new("theme sync settings");
  gtk_widget_add_css_class(stitle, "hdr-title");
  gtk_widget_set_hexpand(stitle, TRUE);
  gtk_widget_set_halign(stitle, GTK_ALIGN_CENTER);
  gtk_box_append(GTK_BOX(set_hdr), stitle);

  GtkWidget *apply_now_btn = gtk_button_new_with_label("apply now");
  gtk_widget_add_css_class(apply_now_btn, "apply-btn");
  g_signal_connect(apply_now_btn, "clicked", G_CALLBACK(on_apply_now_clicked),
                   NULL);
  gtk_box_append(GTK_BOX(set_hdr), apply_now_btn);
  gtk_box_append(GTK_BOX(set_page), set_hdr);

  GtkWidget *set_scroll = gtk_scrolled_window_new();
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(set_scroll),
                                 GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_widget_set_vexpand(set_scroll, TRUE);

  GtkWidget *set_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
  gtk_widget_set_margin_start(set_box, 10);
  gtk_widget_set_margin_end(set_box, 10);
  gtk_widget_set_margin_top(set_box, 2);
  gtk_widget_set_margin_bottom(set_box, 8);

  GtkWidget *set_hint =
      gtk_label_new("choose which apps receive the current wallpaper palette.");
  gtk_widget_add_css_class(set_hint, "set-hint");
  gtk_widget_set_halign(set_hint, GTK_ALIGN_START);
  gtk_box_append(GTK_BOX(set_box), set_hint);

  add_section_label(set_box, "status bars");
  add_toggle_row(set_box, "quickshell", "~/.config/quickshell/shell.qml",
                 g_state.cfg.quickshell, OPT_QUICKSHELL);
  add_toggle_row(set_box, "waybar",
                 "~/.config/waybar/style.css (full bar color override)",
                 g_state.cfg.waybar, OPT_WAYBAR);
  add_toggle_row(set_box, "hyprpanel",
                 "~/.config/hyprpanel/rehamprism-theme.json",
                 g_state.cfg.hyprpanel, OPT_HYPRPANEL);
  add_toggle_row(set_box, "ags / astal", "~/.config/ags/rehamprism-colors.scss",
                 g_state.cfg.ags, OPT_AGS);
  add_toggle_row(set_box, "eww", "~/.config/eww/rehamprism-colors.scss",
                 g_state.cfg.eww, OPT_EWW);
  add_toggle_row(set_box, "polybar", "~/.config/polybar/rehamprism-colors.ini",
                 g_state.cfg.polybar, OPT_POLYBAR);
  add_toggle_row(set_box, "swaync", "~/.config/swaync/rehamprism-colors.css",
                 g_state.cfg.swaync, OPT_SWAYNC);

  add_section_label(set_box, "terminals & prompt");
  add_toggle_row(set_box, "kitty", "~/.config/kitty/colors.conf (live reload)",
                 g_state.cfg.kitty, OPT_KITTY);
  add_toggle_row(set_box, "foot",
                 "~/.config/foot/foot.ini (new foot windows)",
                 g_state.cfg.foot, OPT_FOOT);
  add_toggle_row(set_box, "ghostty",
                 "~/.config/ghostty/rehamprism-colors (live reload)",
                 g_state.cfg.ghostty, OPT_GHOSTTY);
  add_toggle_row(set_box, "alacritty",
                 "~/.config/alacritty/rehamprism-colors.toml",
                 g_state.cfg.alacritty, OPT_ALACRITTY);
  add_toggle_row(set_box, "wezterm",
                 "~/.config/wezterm/colors/rehamprism.toml",
                 g_state.cfg.wezterm, OPT_WEZTERM);
  add_toggle_row(set_box, "starship", "~/.config/starship.toml",
                 g_state.cfg.starship, OPT_STARSHIP);

  add_section_label(set_box, "window managers & lockscreen");
  add_toggle_row(set_box, "hyprland borders",
                 "~/.config/hypr/rehamprism-colors.conf", g_state.cfg.hyprland,
                 OPT_HYPRLAND);
  add_toggle_row(set_box, "niri borders",
                 "~/.config/niri/rehamprism-colors.kdl", g_state.cfg.niri,
                 OPT_NIRI);
  add_toggle_row(set_box, "sway borders", "~/.config/sway/rehamprism-colors",
                 g_state.cfg.sway, OPT_SWAY);
  add_toggle_row(set_box, "hyprlock", "~/.config/hypr/rehamprism-hyprlock.conf",
                 g_state.cfg.hyprlock, OPT_HYPRLOCK);

  add_section_label(set_box, "launchers & notifications");
  add_toggle_row(set_box, "rofi", "~/.config/rofi/rehamprism-colors.rasi",
                 g_state.cfg.rofi, OPT_ROFI);
  add_toggle_row(set_box, "wofi", "~/.config/wofi/rehamprism-colors.css",
                 g_state.cfg.wofi, OPT_WOFI);
  add_toggle_row(set_box, "fuzzel", "~/.config/fuzzel/rehamprism-colors.ini",
                 g_state.cfg.fuzzel, OPT_FUZZEL);
  add_toggle_row(set_box, "mako / dunst", "auto-sync notification popups",
                 g_state.cfg.notif, OPT_NOTIF);

  add_section_label(set_box, "apps, editors & tui");
  add_toggle_row(set_box, "gtk3 / gtk4",
                 "~/.config/gtk-3.0 & gtk-4.0 (rehamprism-colors.css)",
                 g_state.cfg.gtk34, OPT_GTK34);
  add_toggle_row(set_box, "firefox (pywalfox)",
                 "~/.cache/wal/colors.json + pywalfox update",
                 g_state.cfg.pywalfox, OPT_PYWALFOX);
  add_toggle_row(set_box, "neovim",
                 "~/.config/nvim/colors/rehamprism.lua",
                 g_state.cfg.neovim, OPT_NEOVIM);
  add_toggle_row(set_box, "btop", "~/.config/btop/themes/rehamprism.theme",
                 g_state.cfg.btop, OPT_BTOP);
  add_toggle_row(set_box, "yazi",
                 "~/.config/yazi/flavors/rehamprism.yazi/flavor.toml",
                 g_state.cfg.yazi, OPT_YAZI);
  add_toggle_row(set_box, "cava", "~/.config/cava/config (gradient colors)",
                 g_state.cfg.cava, OPT_CAVA);

  add_section_label(set_box, "discord themes");
  add_toggle_row(set_box, "vesktop (system24)",
                 "~/.config/vesktop/themes/system24.theme.css",
                 g_state.cfg.vesktop, OPT_VESKTOP);
  add_toggle_row(set_box, "vencord / betterdiscord / equicord",
                 "auto-sync rehamprism-system24.theme.css",
                 g_state.cfg.discord_clients, OPT_DISCORD_CLIENTS);

  add_section_label(set_box, "appearance & automation");
  add_transition_row(set_box);
  add_toggle_row(set_box, "adaptive light mode",
                 "generate bright themes for very light wallpapers",
                 g_state.cfg.light_mode, OPT_LIGHT_MODE);
  add_toggle_row(set_box, "user hook script",
                 "run ~/.config/rehamprism/hook.sh (always exports ~/.cache/rehamprism/colors.*)",
                 g_state.cfg.hook, OPT_HOOK);
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(set_scroll), set_box);
  gtk_box_append(GTK_BOX(set_page), set_scroll);
  gtk_stack_add_named(GTK_STACK(stack), set_page, "settings");

  // ---------- Bottom Bar: Palette (left) · Minimal Filters & Actions (right) ----------
  GtkWidget *footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
  gtk_widget_add_css_class(footer, "prism-footer");
  gtk_box_append(GTK_BOX(root_box), footer);

  GtkWidget *swatches = gtk_drawing_area_new();
  g_state.swatch_area = swatches;
  gtk_widget_set_size_request(swatches, 126, 20);
  gtk_widget_set_valign(swatches, GTK_ALIGN_CENTER);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(swatches),
                                 draw_preview_swatches, NULL, NULL);
  gtk_widget_set_tooltip_text(swatches, "click a color to copy hex");
  gtk_widget_set_cursor_from_name(swatches, "pointer");
  GtkGesture *sw_click = gtk_gesture_click_new();
  g_signal_connect(sw_click, "pressed", G_CALLBACK(on_swatch_pressed), NULL);
  gtk_widget_add_controller(swatches, GTK_EVENT_CONTROLLER(sw_click));
  gtk_box_append(GTK_BOX(footer), swatches);

  GtkWidget *hex_lbl = gtk_label_new("");
  g_state.accent_hex_lbl = hex_lbl;
  gtk_widget_add_css_class(hex_lbl, "accent-hex");
  gtk_box_append(GTK_BOX(footer), hex_lbl);

  GtkWidget *status_lbl = gtk_label_new("");
  g_state.status_lbl = status_lbl;
  gtk_widget_add_css_class(status_lbl, "status-lbl");
  gtk_widget_set_halign(status_lbl, GTK_ALIGN_START);
  gtk_widget_set_hexpand(status_lbl, TRUE);
  gtk_label_set_ellipsize(GTK_LABEL(status_lbl), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign(GTK_LABEL(status_lbl), 0.0f);
  gtk_box_append(GTK_BOX(footer), status_lbl);

  GtkWidget *hint_lbl = gtk_label_new("toggle target · esc back");
  g_state.hint_lbl = hint_lbl;
  gtk_widget_add_css_class(hint_lbl, "hint-lbl");
  gtk_widget_set_visible(hint_lbl, FALSE);
  gtk_box_append(GTK_BOX(footer), hint_lbl);

  GtkWidget *fbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
  g_state.ftr_filters_box = fbox;
  const char *ftitles[4] = {"all", "pinned", "videos", "images"};
  for (int i = 0; i < 4; i++) {
    GtkWidget *tb = gtk_button_new_with_label(ftitles[i]);
    g_state.filter_btns[i] = tb;
    gtk_widget_add_css_class(tb, "ftr-tab");
    if (i == 0)
      gtk_widget_add_css_class(tb, "ftr-tab-active");
    gtk_widget_set_focus_on_click(tb, FALSE);
    g_signal_connect(tb, "clicked", G_CALLBACK(on_filter_tab_clicked),
                     GINT_TO_POINTER(i));
    gtk_box_append(GTK_BOX(fbox), tb);
  }
  gtk_box_append(GTK_BOX(footer), fbox);

  GtkWidget *abox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  g_state.ftr_actions_box = abox;

  GtkWidget *fsep = gtk_label_new("·");
  gtk_widget_add_css_class(fsep, "ftr-sep");
  gtk_box_append(GTK_BOX(abox), fsep);

  GtkWidget *gear_btn = gtk_button_new_with_label("settings");
  g_state.ftr_gear_btn = gear_btn;
  gtk_widget_add_css_class(gear_btn, "ftr-tab");
  gtk_widget_set_focus_on_click(gear_btn, FALSE);
  gtk_widget_set_tooltip_text(gear_btn, "theme sync settings (ctrl+,)");
  g_signal_connect(gear_btn, "clicked", G_CALLBACK(on_gear_clicked), NULL);
  gtk_box_append(GTK_BOX(abox), gear_btn);

  GtkWidget *applysel_btn = gtk_button_new_with_label("apply");
  g_state.ftr_apply_btn = applysel_btn;
  gtk_widget_add_css_class(applysel_btn, "ftr-apply");
  gtk_widget_set_focus_on_click(applysel_btn, FALSE);
  gtk_widget_set_tooltip_text(applysel_btn, "apply selected wallpaper (enter)");
  gtk_widget_set_sensitive(applysel_btn, selected_item() != NULL);
  g_signal_connect(applysel_btn, "clicked",
                   G_CALLBACK(on_apply_selected_clicked), NULL);
  gtk_box_append(GTK_BOX(abox), applysel_btn);

  gtk_box_append(GTK_BOX(footer), abox);

  gtk_stack_set_visible_child_name(GTK_STACK(stack), "wallpapers");
  show_default_status();
  update_pos_label();
  update_top_info(selected_item());

  gtk_window_present(GTK_WINDOW(win));
  g_timeout_add(16, finish_enter_anim, g_object_ref(root_box));
  g_idle_add(scroll_to_selected_idle, NULL);
  focus_selected_tile();
}

int main(int argc, char **argv) {
  // Keep the X11 WM class equal to the desktop app ID.
  g_set_prgname("dev.reham.prism");
  if (argc >= 2 &&
      (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
    g_print("RehamPrism %s\n"
            "Usage: rehamprism [OPTION] [DIRECTORY]\n"
            "  --restore   re-apply the last wallpaper and exit\n"
            "  --random    apply a random wallpaper + sync colors and exit\n"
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

  if (argc >= 2 && strcmp(argv[1], "--random") == 0) {
    const char *dir_arg = (argc >= 3 && argv[2][0] != '-') ? argv[2] : NULL;
    load_all_wallpapers(dir_arg);
    if (g_state.items && g_state.items->len > 0) {
      guint pick = (guint)g_random_int_range(0, (gint)g_state.items->len);
      WallItem *it = g_ptr_array_index(g_state.items, pick);
      if (g_state.items->len > 1 && g_state.current_wallpaper &&
          strcmp(it->path, g_state.current_wallpaper) == 0) {
        it = g_ptr_array_index(g_state.items, (pick + 1) % g_state.items->len);
      }
      apply_wallpaper_media(it->path, it->thumb, it->is_video, TRUE);
    }
    return 0;
  }

  if (argc >= 2 && strcmp(argv[1], "--restore") == 0) {
    char *last_file = g_build_filename(
        g_get_home_dir(), ".config/rehamprism/last_wallpaper", NULL);
    char *wp = NULL;
    if (g_file_get_contents(last_file, &wp, NULL, NULL)) {
      g_strstrip(wp);
      if (wp[0] != '\0' && g_file_test(wp, G_FILE_TEST_EXISTS)) {
        char ext[16] = {0};
        gboolean vid = has_ext(wp, VID_EXTS, ext, sizeof(ext));
        apply_wallpaper_media(wp, NULL, vid, TRUE);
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
  free_all_wallpapers();
  g_object_unref(app);
  return st;
}
