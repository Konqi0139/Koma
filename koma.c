/*
 * Koma (駒) — Gestor de íconos de escritorio transparente en C para X11
 * Autor: S.Konqi0139
 * Licencia: GPL-3.0
 */

#include <gtk/gtk.h>
#include <gio/gdesktopappinfo.h>
#include <dirent.h>
#include <string.h>
#include <signal.h>
#include <sys/stat.h>
#include <math.h>
#include <glib/gstdio.h>
#include <gdk/gdkkeysyms.h>

#define ICON_SIZE 48
#define CELL_W 112
#define CELL_H 104
#define MARGIN 24
#define KOMA_VERSION "1.0.0"

static char *opt_title = NULL;
static char *opt_class = NULL;
static char *opt_dir = NULL;
static gboolean opt_version = FALSE;

typedef struct {
    char *filename;
    char *name;
    char *path;
    GdkPixbuf *pixbuf;
    int x, y;
    int drag_start_x, drag_start_y;
    gboolean selected;
} DesktopItem;

static GtkWidget *main_win = NULL;
static GList *items = NULL;
static gboolean is_dragging_items = FALSE;
static gboolean is_selecting_box = FALSE;
static double drag_origin_x = 0, drag_origin_y = 0;
static double sel_x1 = 0, sel_y1 = 0, sel_x2 = 0, sel_y2 = 0;
static gboolean was_dragged = FALSE;
static char *desk_dir = NULL;
static char *pos_file = NULL;

/* Guardar posiciones personalizadas en ~/.config/koma/positions.conf */
static void save_positions(void) {
  if (!pos_file) return;
  FILE *f = fopen(pos_file, "w");
  if (!f) return;
  for (GList *l = items; l != NULL; l = l->next) {
    DesktopItem *it = (DesktopItem *)l->data;
    fprintf(f, "%s=%d,%d\n", it->filename, it->x, it->y);
  }
  fclose(f);
}

/* Buscar posición guardada para un archivo */
static gboolean load_item_position(const char *filename, int *out_x, int *out_y) {
  if (!pos_file) return FALSE;
  FILE *f = fopen(pos_file, "r");
  if (!f) return FALSE;

  char line[1024];
  size_t len = strlen(filename);
  while (fgets(line, sizeof(line), f)) {
    if (strncmp(line, filename, len) == 0 && line[len] == '=') {
      if (sscanf(line + len + 1, "%d,%d", out_x, out_y) == 2) {
        fclose(f);
        return TRUE;
      }
    }
  }
  fclose(f);
  return FALSE;
}

/* Renombrar clave de posición en positions.conf manteniendo coordenadas */
static void rename_saved_position(const char *old_name, const char *new_name) {
  if (!pos_file || !old_name || !new_name) return;
  FILE *f = fopen(pos_file, "r");
  if (!f) return;

  GString *out = g_string_new("");
  char line[1024];
  size_t len = strlen(old_name);

  while (fgets(line, sizeof(line), f)) {
    if (strncmp(line, old_name, len) == 0 && line[len] == '=') {
      int px = 0, py = 0;
      if (sscanf(line + len + 1, "%d,%d", &px, &py) == 2) {
        g_string_append_printf(out, "%s=%d,%d\n", new_name, px, py);
        continue;
      }
    }
    g_string_append(out, line);
  }
  fclose(f);

  FILE *fw = fopen(pos_file, "w");
  if (fw) {
    fputs(out->str, fw);
    fclose(fw);
  }
  g_string_free(out, TRUE);
}

static void free_items(void) {
  for (GList *l = items; l != NULL; l = l->next) {
    DesktopItem *it = (DesktopItem *)l->data;
    g_free(it->filename);
    g_free(it->name);
    g_free(it->path);
    if (it->pixbuf) g_object_unref(it->pixbuf);
    g_free(it);
  }
  g_list_free(items);
  items = NULL;
}

/* Generar o buscar miniatura para imágenes y videos */
static GdkPixbuf *load_thumbnail(const char *path) {
  char *lower = g_ascii_strdown(path, -1);
  GdkPixbuf *thumb = NULL;

  /* 1. Imágenes soportadas nativamente por GdkPixbuf */
  if (g_str_has_suffix(lower, ".png") || g_str_has_suffix(lower, ".jpg") ||
    g_str_has_suffix(lower, ".jpeg") || g_str_has_suffix(lower, ".webp") ||
    g_str_has_suffix(lower, ".gif") || g_str_has_suffix(lower, ".bmp") ||
    g_str_has_suffix(lower, ".svg")) {
    thumb = gdk_pixbuf_new_from_file_at_scale(path, ICON_SIZE + 12, ICON_SIZE, TRUE, NULL);
  }
    /* 2. Videos (usando caché de Linux o ffmpegthumbnailer) */
    else if (g_str_has_suffix(lower, ".mp4") || g_str_has_suffix(lower, ".mkv") ||
             g_str_has_suffix(lower, ".webm") || g_str_has_suffix(lower, ".avi") ||
             g_str_has_suffix(lower, ".mov")) {
        char *uri = g_filename_to_uri(path, NULL, NULL);
        if (uri) {
            char *md5 = g_compute_checksum_for_string(G_CHECKSUM_MD5, uri, -1);
            char *cache_path = g_strdup_printf("%s/thumbnails/normal/%s.png", g_get_user_cache_dir(), md5);

            if (g_file_test(cache_path, G_FILE_TEST_EXISTS)) {
                thumb = gdk_pixbuf_new_from_file_at_scale(cache_path, ICON_SIZE + 12, ICON_SIZE, TRUE, NULL);
            } else {
                char *tmp_thumb = g_strdup_printf("/tmp/koma_thumb_%s.png", md5);
                char *argv[] = {"ffmpegthumbnailer", "-i", (char *)path, "-o", tmp_thumb, "-s", "128", NULL};
                if (g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, NULL, NULL, NULL, NULL)) {
                    thumb = gdk_pixbuf_new_from_file_at_scale(tmp_thumb, ICON_SIZE + 12, ICON_SIZE, TRUE, NULL);
                    g_unlink(tmp_thumb);
                }
                g_free(tmp_thumb);
            }
            g_free(cache_path);
            g_free(md5);
            g_free(uri);
        }
    }

    g_free(lower);
    return thumb;
}

/* Obtener geometría total abarcando todos los GdkMonitor activos */
static void get_virtual_monitors_geometry(GdkRectangle *out_geo) {
    GdkDisplay *disp = gdk_display_get_default();
    int n_mon = gdk_display_get_n_monitors(disp);
    if (n_mon <= 0) {
        out_geo->x = 0; out_geo->y = 0; out_geo->width = 1920; out_geo->height = 1080;
        return;
    }

    int min_x = G_MAXINT, min_y = G_MAXINT, max_x = G_MININT, max_y = G_MININT;
    for (int i = 0; i < n_mon; i++) {
        GdkMonitor *m = gdk_display_get_monitor(disp, i);
        GdkRectangle g;
        gdk_monitor_get_geometry(m, &g);
        if (g.x < min_x) min_x = g.x;
        if (g.y < min_y) min_y = g.y;
        if (g.x + g.width > max_x) max_x = g.x + g.width;
        if (g.y + g.height > max_y) max_y = g.y + g.height;
    }
    out_geo->x = min_x;
    out_geo->y = min_y;
    out_geo->width = max_x - min_x;
    out_geo->height = max_y - min_y;
}

/* Escanear ~/Escritorio o ~/Desktop */
static void reload_desktop(gboolean reset_grid) {
  free_items();
  if (!desk_dir) return;

  DIR *d = opendir(desk_dir);
  if (!d) return;

  GdkDisplay *disp = gdk_display_get_default();
  GdkMonitor *mon = gdk_display_get_primary_monitor(disp);
  GdkRectangle workarea;
  gdk_monitor_get_workarea(mon, &workarea);
  int screen_h = workarea.height;
  GtkIconTheme *theme = gtk_icon_theme_get_default();

  struct dirent *dir;
  int grid_x = workarea.x + MARGIN;
  int grid_y = workarea.y + MARGIN;

    while ((dir = readdir(d)) != NULL) {
        if (dir->d_name[0] == '.') continue;

        DesktopItem *it = g_new0(DesktopItem, 1);
        it->filename = g_strdup(dir->d_name);
        it->path = g_build_filename(desk_dir, dir->d_name, NULL);

        if (reset_grid || !load_item_position(it->filename, &it->x, &it->y)) {
            it->x = grid_x;
            it->y = grid_y;
            grid_y += CELL_H;
            if (grid_y + CELL_H > workarea.y + screen_h - MARGIN) {
                grid_y = workarea.y + MARGIN;
                grid_x += CELL_W;
            }
        }

        GFile *gf = g_file_new_for_path(it->path);
        GFileInfo *info = g_file_query_info(gf, "standard::icon,standard::display-name", 0, NULL, NULL);

        if (g_str_has_suffix(it->path, ".desktop")) {
            GDesktopAppInfo *app = g_desktop_app_info_new_from_filename(it->path);
            if (app) {
                it->name = g_strdup(g_app_info_get_name(G_APP_INFO(app)));
                GIcon *icon = g_app_info_get_icon(G_APP_INFO(app));
                if (icon) {
                    GtkIconInfo *ii = gtk_icon_theme_lookup_by_gicon(theme, icon, ICON_SIZE, 0);
                    if (ii) { it->pixbuf = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
                }
                g_object_unref(app);
            }
        }

        if (!it->name && info) it->name = g_strdup(g_file_info_get_display_name(info));
        if (!it->pixbuf) it->pixbuf = load_thumbnail(it->path);
        if (!it->pixbuf && info) {
            GIcon *icon = g_file_info_get_icon(info);
            GtkIconInfo *ii = gtk_icon_theme_lookup_by_gicon(theme, icon, ICON_SIZE, 0);
            if (ii) { it->pixbuf = gtk_icon_info_load_icon(ii, NULL); g_object_unref(ii); }
        }

        if (info) g_object_unref(info);
        g_object_unref(gf);

        items = g_list_append(items, it);
    }
    closedir(d);

    if (reset_grid) save_positions();
    if (main_win) gtk_widget_queue_draw(main_win);
}
/* Abrir archivo o lanzador .desktop */
static void launch_item(DesktopItem *it) {
    if (!it) return;
    if (g_str_has_suffix(it->path, ".desktop")) {
        GDesktopAppInfo *app = g_desktop_app_info_new_from_filename(it->path);
        if (app) {
            g_app_info_launch(G_APP_INFO(app), NULL, NULL, NULL);
            g_object_unref(app);
        }
    } else {
        char *uri = g_filename_to_uri(it->path, NULL, NULL);
        if (uri) {
            g_app_info_launch_default_for_uri(uri, NULL, NULL);
            g_free(uri);
        }
    }
}

/* Renderizado RGBA transparente con Cairo */
static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data) {
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    PangoLayout *layout = gtk_widget_create_pango_layout(widget, NULL);
    pango_layout_set_width(layout, (CELL_W - 12) * PANGO_SCALE);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(layout, 2 * PANGO_SCALE);
    pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);

    for (GList *l = items; l != NULL; l = l->next) {
        DesktopItem *it = (DesktopItem *)l->data;

        if (it->selected) {
            cairo_set_source_rgba(cr, 0.19, 0.90, 0.94, 0.28);
            cairo_rectangle(cr, it->x, it->y, CELL_W - 8, CELL_H - 8);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, 0.19, 0.90, 0.94, 0.70);
            cairo_set_line_width(cr, 1.2);
            cairo_stroke(cr);
        }

        if (it->pixbuf) {
            int pw = gdk_pixbuf_get_width(it->pixbuf);
            int ph = gdk_pixbuf_get_height(it->pixbuf);
            int ix = it->x + (CELL_W - 8 - pw) / 2;
            int iy = it->y + 8 + (ICON_SIZE - ph) / 2;
            gdk_cairo_set_source_pixbuf(cr, it->pixbuf, ix, iy);
            cairo_paint(cr);
        }

        if (it->name) {
            pango_layout_set_text(layout, it->name, -1);
            cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.90);
            cairo_move_to(cr, it->x + 3, it->y + ICON_SIZE + 15);
            pango_cairo_show_layout(cr, layout);

            cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
            cairo_move_to(cr, it->x + 2, it->y + ICON_SIZE + 14);
            pango_cairo_show_layout(cr, layout);
        }
    }

    /* Dibujar rectángulo de selección múltiple (rubberband) */
    if (is_selecting_box) {
        double rx = MIN(sel_x1, sel_x2);
        double ry = MIN(sel_y1, sel_y2);
        double rw = fabs(sel_x2 - sel_x1);
        double rh = fabs(sel_y2 - sel_y1);

        cairo_set_source_rgba(cr, 0.19, 0.90, 0.94, 0.20);
        cairo_rectangle(cr, rx, ry, rw, rh);
        cairo_fill_preserve(cr);

        cairo_set_source_rgba(cr, 0.19, 0.90, 0.94, 0.85);
        cairo_set_line_width(cr, 1.2);
        cairo_stroke(cr);
    }

    g_object_unref(layout);
    return FALSE;
}

/* Acciones del menú contextual */
static void on_menu_align(GtkMenuItem *m, gpointer data) { reload_desktop(TRUE); }
static void on_menu_refresh(GtkMenuItem *m, gpointer data) { reload_desktop(FALSE); }

static int count_selected(void) {
    int c = 0;
    for (GList *l = items; l != NULL; l = l->next)
        if (((DesktopItem *)l->data)->selected) c++;
    return c;
}

static DesktopItem *get_single_selected(void) {
    DesktopItem *found = NULL;
    int c = 0;
    for (GList *l = items; l != NULL; l = l->next) {
        DesktopItem *it = (DesktopItem *)l->data;
        if (it->selected) {
            found = it;
            c++;
            if (c > 1) return NULL;
        }
    }
    return (c == 1) ? found : NULL;
}

static void on_menu_rename(GtkMenuItem *m, gpointer data) {
    DesktopItem *it = get_single_selected();
    if (!it || !desk_dir) return;

    GtkWidget *dlg = gtk_dialog_new_with_buttons(
        "Renombrar",
        GTK_WINDOW(main_win),
        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
        "_Cancelar", GTK_RESPONSE_CANCEL,
        "_Aceptar", GTK_RESPONSE_OK,
        NULL
    );

    GtkWidget *content = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    GtkWidget *entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), it->filename);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);

    gtk_box_pack_start(GTK_BOX(content), entry, TRUE, TRUE, 8);
    gtk_widget_show_all(dlg);

    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        const char *new_name = gtk_entry_get_text(GTK_ENTRY(entry));
        if (new_name && *new_name && g_strcmp0(new_name, it->filename) != 0 &&
            strchr(new_name, '/') == NULL) {
            char *new_path = g_build_filename(desk_dir, new_name, NULL);
            GFile *src = g_file_new_for_path(it->path);
            GFile *dst = g_file_new_for_path(new_path);
            if (g_file_move(src, dst, G_FILE_COPY_NONE, NULL, NULL, NULL, NULL)) {
                rename_saved_position(it->filename, new_name);
                reload_desktop(FALSE);
            }
            g_object_unref(src);
            g_object_unref(dst);
            g_free(new_path);
        }
    }

    gtk_widget_destroy(dlg);
}

static void on_menu_open(GtkMenuItem *m, gpointer data) {
    for (GList *l = items; l != NULL; l = l->next) {
        DesktopItem *it = (DesktopItem *)l->data;
        if (it->selected) launch_item(it);
    }
}

static void on_menu_trash(GtkMenuItem *m, gpointer data) {
    for (GList *l = items; l != NULL; l = l->next) {
        DesktopItem *it = (DesktopItem *)l->data;
        if (it->selected) {
            GFile *gf = g_file_new_for_path(it->path);
            g_file_trash(gf, NULL, NULL);
            g_object_unref(gf);
        }
    }
}

static void on_menu_new_folder(GtkMenuItem *m, gpointer data) {
    char *base = g_build_filename(desk_dir, "Nueva_Carpeta", NULL);
    if (!g_file_test(base, G_FILE_TEST_EXISTS)) {
        g_mkdir(base, 0755);
    } else {
        for (int i = 1; i < 100; i++) {
            char *alt = g_strdup_printf("%s_%d", base, i);
            if (!g_file_test(alt, G_FILE_TEST_EXISTS)) {
                g_mkdir(alt, 0755);
                g_free(alt);
                break;
            }
            g_free(alt);
        }
    }
    g_free(base);
}

static void on_menu_terminal(GtkMenuItem *m, gpointer data) {
    const char *terms[] = {"x-terminal-emulator", "gnome-terminal", "xfce4-terminal", "konsole", "kitty", "alacritty", "xterm", NULL};
    for (int i = 0; terms[i]; i++) {
        char *bin = g_find_program_in_path(terms[i]);
        if (bin) {
            char *argv[] = {bin, NULL};
            g_spawn_async(desk_dir, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL);
            g_free(bin);
            break;
        }
    }
}

static void show_context_menu(GdkEventButton *ev) {
    GtkWidget *menu = gtk_menu_new();

    int sel_count = count_selected();
    if (sel_count > 0) {
        char *lbl_open = (sel_count > 1) ? g_strdup_printf("Abrir (%d elementos)", sel_count) : g_strdup("Abrir");
        char *lbl_trash = (sel_count > 1) ? g_strdup_printf("Mover a la papelera (%d)", sel_count) : g_strdup("Mover a la papelera");

        GtkWidget *mi_open = gtk_menu_item_new_with_label(lbl_open);
        g_signal_connect(mi_open, "activate", G_CALLBACK(on_menu_open), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_open);

        if (sel_count == 1) {
            GtkWidget *mi_rename = gtk_menu_item_new_with_label("Renombrar");
            g_signal_connect(mi_rename, "activate", G_CALLBACK(on_menu_rename), NULL);
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_rename);
        }

        GtkWidget *mi_trash = gtk_menu_item_new_with_label(lbl_trash);
        g_signal_connect(mi_trash, "activate", G_CALLBACK(on_menu_trash), NULL);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_trash);

        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

        g_free(lbl_open);
        g_free(lbl_trash);
    }

    GtkWidget *mi_folder = gtk_menu_item_new_with_label("Crear carpeta nueva");
    GtkWidget *mi_term = gtk_menu_item_new_with_label("Abrir terminal aquí");
    GtkWidget *mi_align = gtk_menu_item_new_with_label("Ordenar íconos en grilla");
    GtkWidget *mi_refresh = gtk_menu_item_new_with_label("Actualizar escritorio");

    g_signal_connect(mi_folder, "activate", G_CALLBACK(on_menu_new_folder), NULL);
    g_signal_connect(mi_term, "activate", G_CALLBACK(on_menu_terminal), NULL);
    g_signal_connect(mi_align, "activate", G_CALLBACK(on_menu_align), NULL);
    g_signal_connect(mi_refresh, "activate", G_CALLBACK(on_menu_refresh), NULL);

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_folder);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_term);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_align);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi_refresh);

    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), (GdkEvent *)ev);
}

static gboolean on_key_press(GtkWidget *widget, GdkEventKey *ev, gpointer data) {
    gboolean ctrl = (ev->state & GDK_CONTROL_MASK) != 0;

    if (ev->keyval == GDK_KEY_F2 || ev->keyval == GDK_KEY_KP_F2) {
        on_menu_rename(NULL, NULL);
        return TRUE;
    }
    if (ev->keyval == GDK_KEY_Delete || ev->keyval == GDK_KEY_KP_Delete) {
        on_menu_trash(NULL, NULL);
        return TRUE;
    }
    if (ctrl && (ev->keyval == GDK_KEY_a || ev->keyval == GDK_KEY_A)) {
        for (GList *l = items; l != NULL; l = l->next)
            ((DesktopItem *)l->data)->selected = TRUE;
        gtk_widget_queue_draw(widget);
        return TRUE;
    }
    return FALSE;
}

static gboolean on_button_press(GtkWidget *widget, GdkEventButton *ev, gpointer data) {
    gtk_widget_grab_focus(widget);
    gboolean ctrl = (ev->state & GDK_CONTROL_MASK) != 0;
    DesktopItem *clicked = NULL;

    for (GList *l = g_list_last(items); l != NULL; l = l->prev) {
        DesktopItem *it = (DesktopItem *)l->data;
        if (ev->x >= it->x && ev->x <= it->x + CELL_W - 8 &&
            ev->y >= it->y && ev->y <= it->y + CELL_H - 8) {
            clicked = it;
            break;
        }
    }

    is_dragging_items = FALSE;
    is_selecting_box = FALSE;
    was_dragged = FALSE;

    if (clicked) {
        if (ctrl) {
            clicked->selected = !clicked->selected;
        } else if (!clicked->selected) {
            for (GList *l = items; l != NULL; l = l->next)
                ((DesktopItem *)l->data)->selected = FALSE;
            clicked->selected = TRUE;
        }

        if (ev->button == 1) {
            if (ev->type == GDK_2BUTTON_PRESS) {
                on_menu_open(NULL, NULL);
            } else if (clicked->selected) {
                is_dragging_items = TRUE;
                drag_origin_x = ev->x;
                drag_origin_y = ev->y;
                for (GList *l = items; l != NULL; l = l->next) {
                    DesktopItem *it = (DesktopItem *)l->data;
                    it->drag_start_x = it->x;
                    it->drag_start_y = it->y;
                }
            }
        }
    } else {
        if (!ctrl) {
            for (GList *l = items; l != NULL; l = l->next)
                ((DesktopItem *)l->data)->selected = FALSE;
        }
        if (ev->button == 1) {
            is_selecting_box = TRUE;
            sel_x1 = sel_x2 = ev->x;
            sel_y1 = sel_y2 = ev->y;
        }
    }

    gtk_widget_queue_draw(widget);
    if (ev->button == 3) show_context_menu(ev);
    return TRUE;
}

static gboolean on_motion_notify(GtkWidget *widget, GdkEventMotion *ev, gpointer data) {
    if (is_dragging_items) {
        int dx = (int)(ev->x - drag_origin_x);
        int dy = (int)(ev->y - drag_origin_y);
        for (GList *l = items; l != NULL; l = l->next) {
            DesktopItem *it = (DesktopItem *)l->data;
            if (it->selected) {
                it->x = it->drag_start_x + dx;
                it->y = it->drag_start_y + dy;
            }
        }
        was_dragged = TRUE;
        gtk_widget_queue_draw(widget);
    } else if (is_selecting_box) {
        sel_x2 = ev->x;
        sel_y2 = ev->y;
        double rx1 = MIN(sel_x1, sel_x2), rx2 = MAX(sel_x1, sel_x2);
        double ry1 = MIN(sel_y1, sel_y2), ry2 = MAX(sel_y1, sel_y2);

        for (GList *l = items; l != NULL; l = l->next) {
            DesktopItem *it = (DesktopItem *)l->data;
            gboolean hit = !(it->x + CELL_W - 8 < rx1 || it->x > rx2 ||
                             it->y + CELL_H - 8 < ry1 || it->y > ry2);
            it->selected = hit;
        }
        gtk_widget_queue_draw(widget);
    }
    return TRUE;
}

static gboolean on_button_release(GtkWidget *widget, GdkEventButton *ev, gpointer data) {
    if (is_dragging_items && was_dragged) save_positions();
    is_dragging_items = FALSE;
    is_selecting_box = FALSE;
    gtk_widget_queue_draw(widget);
    return TRUE;
}

/* Monitor automático de cambios en ~/Escritorio */
static void on_dir_changed(GFileMonitor *mon, GFile *f, GFile *other, GFileMonitorEvent ev, gpointer data) {
    if (ev == G_FILE_MONITOR_EVENT_CREATED || ev == G_FILE_MONITOR_EVENT_DELETED || ev == G_FILE_MONITOR_EVENT_MOVED) {
        reload_desktop(FALSE);
    }
}

/* Señal SIGUSR1 para traer los íconos arriba de Haikei */
static gboolean bring_to_front(gpointer data) {
    if (main_win) gtk_window_present(GTK_WINDOW(main_win));
    return G_SOURCE_REMOVE;
}

static void handle_sigusr1(int sig) {
    g_idle_add(bring_to_front, NULL);
}

int main(int argc, char **argv) {
    GError *error = NULL;
    GOptionEntry entries[] = {
        { "version", 'v', 0, G_OPTION_ARG_NONE, &opt_version, "Muestra la versión del programa y sale", NULL },
        { "title", 0, 0, G_OPTION_ARG_STRING, &opt_title, "Título de la ventana X11", "TITULO" },
        { "class", 0, 0, G_OPTION_ARG_STRING, &opt_class, "Clase WM_CLASS de la ventana X11", "CLASE" },
        { "dir", 'd', 0, G_OPTION_ARG_FILENAME, &opt_dir, "Directorio a mostrar (por defecto: Escritorio)", "RUTA" },
        { NULL }
    };

    GOptionContext *context = g_option_context_new("- Gestor de íconos de escritorio transparente para X11");
    g_option_context_add_main_entries(context, entries, NULL);
    g_option_context_add_group(context, gtk_get_option_group(TRUE));

    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        g_printerr("Error: %s\n", error->message);
        g_error_free(error);
        g_option_context_free(context);
        return 1;
    }
    g_option_context_free(context);

    if (opt_version) {
        g_print("koma %s\n", KOMA_VERSION);
        return 0;
    }

    signal(SIGUSR1, handle_sigusr1);

    if (opt_dir) {
        desk_dir = g_canonicalize_filename(opt_dir, NULL);
        if (!g_file_test(desk_dir, G_FILE_TEST_IS_DIR)) {
            g_printerr("Error: El directorio '%s' no existe.\n", desk_dir);
            g_free(desk_dir);
            return 1;
        }
    } else {
        desk_dir = g_strdup(g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP));
        if (!desk_dir) desk_dir = g_build_filename(g_get_home_dir(), "Desktop", NULL);
    }

    char *cfg_dir = g_build_filename(g_get_user_config_dir(), "koma", NULL);
    g_mkdir_with_parents(cfg_dir, 0755);
    pos_file = g_build_filename(cfg_dir, "positions.conf", NULL);
    g_free(cfg_dir);

    main_win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(main_win), opt_title ? opt_title : "Koma");
    if (opt_class) {
        gdk_set_program_class(opt_class);
    }
    gtk_window_set_type_hint(GTK_WINDOW(main_win), GDK_WINDOW_TYPE_HINT_DESKTOP);
    gtk_window_set_decorated(GTK_WINDOW(main_win), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(main_win), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(main_win), TRUE);
    gtk_window_stick(GTK_WINDOW(main_win));
    gtk_widget_set_app_paintable(main_win, TRUE);
    gtk_widget_set_can_focus(main_win, TRUE);

    GdkScreen *screen = gtk_widget_get_screen(main_win);
    GdkVisual *visual = gdk_screen_get_rgba_visual(screen);
    if (visual) gtk_widget_set_visual(main_win, visual);

    GdkRectangle geo;
    get_virtual_monitors_geometry(&geo);
    gtk_window_set_default_size(GTK_WINDOW(main_win), geo.width, geo.height);
    gtk_window_move(GTK_WINDOW(main_win), geo.x, geo.y);

    reload_desktop(FALSE);

    /* Monitorear carpeta del escritorio */
    GFile *gf_desk = g_file_new_for_path(desk_dir);
    GFileMonitor *monitor = g_file_monitor_directory(gf_desk, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL);
    if (monitor) g_signal_connect(monitor, "changed", G_CALLBACK(on_dir_changed), NULL);
    g_object_unref(gf_desk);

    gtk_widget_add_events(main_win, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                           GDK_POINTER_MOTION_MASK | GDK_KEY_PRESS_MASK);
    g_signal_connect(main_win, "draw", G_CALLBACK(on_draw), NULL);
    g_signal_connect(main_win, "button-press-event", G_CALLBACK(on_button_press), NULL);
    g_signal_connect(main_win, "motion-notify-event", G_CALLBACK(on_motion_notify), NULL);
    g_signal_connect(main_win, "button-release-event", G_CALLBACK(on_button_release), NULL);
    g_signal_connect(main_win, "key-press-event", G_CALLBACK(on_key_press), NULL);
    g_signal_connect(main_win, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    gtk_widget_show_all(main_win);
    gtk_main();
    return 0;
}
