/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Copyright (C) 2026 Soya Yaos <hi@soyayaos.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "settings.h"

#include "browsers.h"
#include "profiles.h"

#include <string.h>

enum
{
  COL_PROFILE, /* Profile *, owned by Settings.profiles */
  COL_ACTIVE,
  COL_ICON,
  COL_NAME,
  COL_BROWSER,
  COL_TOOLTIP,
  N_COLUMNS
};

enum
{
  RESPONSE_KEEP_FILES = 1,
  RESPONSE_DELETE_FILES = 2,
};

typedef struct
{
  GtkWidget *dialog;
  GtkWidget *view;
  GtkListStore *store;
  GtkWidget *edit_button;
  GtkWidget *remove_button;
  GtkWidget *up_button;
  GtkWidget *down_button;
  GtkWidget *folder_button;
  GPtrArray *profiles;
  GPtrArray *browsers;
} Settings;

typedef struct
{
  Settings *settings;
  const Profile *editing;
  GtkWidget *combo;
  GtkWidget *entry;
  GtkWidget *hint;
  GtkWidget *ok_button;
} Editor;

void
bp_show_error (GtkWindow *parent,
               GdkScreen *screen,
               const gchar *primary,
               const gchar *secondary)
{
  GtkWidget *dialog;

  dialog = gtk_message_dialog_new (parent,
                                   parent != NULL ? GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT : 0,
                                   GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", primary);
  if (secondary != NULL)
    gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (dialog), "%s", secondary);
  gtk_window_set_title (GTK_WINDOW (dialog), "Browser Profiles");
  gtk_window_set_icon_name (GTK_WINDOW (dialog), BP_ICON_NAME);

  if (parent != NULL)
    {
      gtk_dialog_run (GTK_DIALOG (dialog));
      gtk_widget_destroy (dialog);
      return;
    }

  if (screen != NULL)
    gtk_window_set_screen (GTK_WINDOW (dialog), screen);
  g_signal_connect (dialog, "response", G_CALLBACK (gtk_widget_destroy), NULL);
  gtk_widget_show (dialog);
}

/* /home/user/x -> ~/x, keeps dialogs short */
static gchar *
display_path (const gchar *path)
{
  const gchar *home = g_get_home_dir ();
  gsize len = strlen (home);

  if (len > 1 && strncmp (path, home, len) == 0 && path[len] == G_DIR_SEPARATOR)
    return g_strconcat ("~", path + len, NULL);

  return g_strdup (path);
}

static void
settings_error (Settings *s,
                const gchar *primary,
                GError *error)
{
  bp_show_error (GTK_WINDOW (s->dialog), NULL, primary, error != NULL ? error->message : NULL);
}

static gboolean
settings_save (Settings *s)
{
  GError *error = NULL;

  if (profiles_save (s->profiles, &error))
    return TRUE;

  settings_error (s, "Cannot save the profile list", error);
  g_error_free (error);
  return FALSE;
}

static Profile *
settings_get_selected (Settings *s,
                       gint *index)
{
  GtkTreeSelection *selection = gtk_tree_view_get_selection (GTK_TREE_VIEW (s->view));
  GtkTreeModel *model;
  GtkTreeIter iter;
  Profile *profile = NULL;
  guint found;

  if (gtk_tree_selection_get_selected (selection, &model, &iter))
    gtk_tree_model_get (model, &iter, COL_PROFILE, &profile, -1);

  if (index != NULL)
    *index = profile != NULL && g_ptr_array_find (s->profiles, profile, &found) ? (gint) found : -1;

  return profile;
}

static void
settings_update_buttons (Settings *s)
{
  gint index;
  Profile *profile = settings_get_selected (s, &index);

  gtk_widget_set_sensitive (s->edit_button, profile != NULL);
  gtk_widget_set_sensitive (s->remove_button, profile != NULL);
  gtk_widget_set_sensitive (s->folder_button, profile != NULL);
  gtk_widget_set_sensitive (s->up_button, profile != NULL && index > 0);
  gtk_widget_set_sensitive (s->down_button, profile != NULL && index + 1 < (gint) s->profiles->len);
}

static gchar *
settings_browser_label (Settings *s,
                        const gchar *browser_id)
{
  if (browsers_find (s->browsers, browser_id) != NULL)
    return g_strdup (browsers_get_name (browser_id));

  return g_strdup_printf ("%s (not installed)", browsers_get_name (browser_id));
}

static void
settings_refill (Settings *s,
                 const Profile *select)
{
  GtkTreeSelection *selection = gtk_tree_view_get_selection (GTK_TREE_VIEW (s->view));
  GtkTreeIter iter;

  gtk_list_store_clear (s->store);

  for (guint i = 0; i < s->profiles->len; i++)
    {
      Profile *profile = g_ptr_array_index (s->profiles, i);
      GIcon *icon = browsers_get_icon (s->browsers, profile->browser);
      gchar *browser = settings_browser_label (s, profile->browser);
      gchar *dir = profile_get_dir (profile);
      gchar *shown_dir = display_path (dir);
      gchar *tooltip = g_markup_printf_escaped ("Data folder: %s", shown_dir);

      gtk_list_store_insert_with_values (s->store, &iter, -1,
                                         COL_PROFILE, profile,
                                         COL_ACTIVE, profile->active,
                                         COL_ICON, icon,
                                         COL_NAME, profile->name,
                                         COL_BROWSER, browser,
                                         COL_TOOLTIP, tooltip,
                                         -1);
      if (profile == select)
        {
          GtkTreePath *path = gtk_tree_model_get_path (GTK_TREE_MODEL (s->store), &iter);

          gtk_tree_selection_select_iter (selection, &iter);
          gtk_tree_view_scroll_to_cell (GTK_TREE_VIEW (s->view), path, NULL, FALSE, 0, 0);
          gtk_tree_path_free (path);
        }

      g_object_unref (icon);
      g_free (browser);
      g_free (dir);
      g_free (shown_dir);
      g_free (tooltip);
    }

  settings_update_buttons (s);
}

static void
editor_validate (Editor *e)
{
  gchar *name = g_strstrip (g_strdup (gtk_entry_get_text (GTK_ENTRY (e->entry))));
  const gchar *hint = "";
  gboolean ok = gtk_combo_box_get_active (GTK_COMBO_BOX (e->combo)) >= 0 && *name != '\0';

  if (*name != '\0' && profiles_name_taken (e->settings->profiles, name, e->editing))
    {
      hint = "A profile with this name already exists.";
      ok = FALSE;
    }

  gtk_label_set_text (GTK_LABEL (e->hint), hint);
  gtk_widget_set_sensitive (e->ok_button, ok);
  g_free (name);
}

/* Asks for browser and name. When editing, only browsers of the same family
 * are offered: Firefox and Chromium profile folders are not interchangeable. */
static gboolean
settings_run_editor (Settings *s,
                     const Profile *editing,
                     gchar **name_out,
                     gchar **browser_out)
{
  const BrowserKind *current = editing != NULL ? browser_kind_lookup (editing->browser) : NULL;
  GtkListStore *model = gtk_list_store_new (3, G_TYPE_STRING, G_TYPE_ICON, G_TYPE_STRING);
  Editor e = { .settings = s, .editing = editing };
  GtkWidget *dialog, *grid, *label;
  GtkCellRenderer *renderer;
  GtkTreeIter iter;
  gint active = -1, rows = 0;
  gboolean ok = FALSE;

  for (guint i = 0; i < s->browsers->len; i++)
    {
      const Browser *browser = g_ptr_array_index (s->browsers, i);

      if (current != NULL && browser->kind->family != current->family)
        continue;

      gtk_list_store_insert_with_values (model, &iter, -1, 0, browser->kind->id, 1, browser->icon,
                                         2, browser->kind->name, -1);
      if (editing != NULL && strcmp (browser->kind->id, editing->browser) == 0)
        active = rows;
      rows++;
    }

  if (editing != NULL && active < 0)
    {
      /* the browser of this profile was uninstalled: keep it selectable */
      GIcon *icon = browsers_get_icon (s->browsers, editing->browser);
      gchar *label_text = settings_browser_label (s, editing->browser);

      gtk_list_store_insert_with_values (model, &iter, -1, 0, editing->browser, 1, icon, 2, label_text, -1);
      active = rows++;
      g_object_unref (icon);
      g_free (label_text);
    }
  else if (editing == NULL && rows > 0)
    {
      active = 0;
    }

  dialog = gtk_dialog_new_with_buttons (editing != NULL ? "Edit Profile" : "New Profile",
                                        GTK_WINDOW (s->dialog),
                                        GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                        "_Cancel", GTK_RESPONSE_CANCEL,
                                        editing != NULL ? "_Save" : "_Create", GTK_RESPONSE_OK,
                                        NULL);
  gtk_window_set_default_size (GTK_WINDOW (dialog), 420, -1);
  gtk_window_set_icon_name (GTK_WINDOW (dialog), BP_ICON_NAME);
  gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
  e.ok_button = gtk_dialog_get_widget_for_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);

  grid = gtk_grid_new ();
  gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
  gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
  gtk_container_set_border_width (GTK_CONTAINER (grid), 12);
  gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (dialog))), grid, TRUE, TRUE, 0);

  e.combo = gtk_combo_box_new_with_model (GTK_TREE_MODEL (model));
  g_object_unref (model);
  renderer = gtk_cell_renderer_pixbuf_new ();
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (e.combo), renderer, FALSE);
  gtk_cell_layout_add_attribute (GTK_CELL_LAYOUT (e.combo), renderer, "gicon", 1);
  renderer = gtk_cell_renderer_text_new ();
  gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (e.combo), renderer, TRUE);
  gtk_cell_layout_add_attribute (GTK_CELL_LAYOUT (e.combo), renderer, "text", 2);
  gtk_combo_box_set_active (GTK_COMBO_BOX (e.combo), active);
  gtk_widget_set_hexpand (e.combo, TRUE);

  label = gtk_label_new_with_mnemonic ("_Browser:");
  gtk_label_set_xalign (GTK_LABEL (label), 0.0);
  gtk_label_set_mnemonic_widget (GTK_LABEL (label), e.combo);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 0, 1, 1);
  gtk_grid_attach (GTK_GRID (grid), e.combo, 1, 0, 1, 1);

  e.entry = gtk_entry_new ();
  gtk_entry_set_max_length (GTK_ENTRY (e.entry), 128);
  gtk_entry_set_activates_default (GTK_ENTRY (e.entry), TRUE);
  gtk_entry_set_placeholder_text (GTK_ENTRY (e.entry), "Name shown in the menu");
  if (editing != NULL)
    gtk_entry_set_text (GTK_ENTRY (e.entry), editing->name);

  label = gtk_label_new_with_mnemonic ("_Name:");
  gtk_label_set_xalign (GTK_LABEL (label), 0.0);
  gtk_label_set_mnemonic_widget (GTK_LABEL (label), e.entry);
  gtk_grid_attach (GTK_GRID (grid), label, 0, 1, 1, 1);
  gtk_grid_attach (GTK_GRID (grid), e.entry, 1, 1, 1, 1);

  e.hint = gtk_label_new (NULL);
  gtk_label_set_xalign (GTK_LABEL (e.hint), 0.0);
  gtk_style_context_add_class (gtk_widget_get_style_context (e.hint), "dim-label");
  gtk_grid_attach (GTK_GRID (grid), e.hint, 1, 2, 1, 1);

  if (editing != NULL && current != NULL)
    {
      label = gtk_label_new ("Firefox-based and Chromium-based browsers keep profiles in "
                             "different formats, so only compatible browsers are listed.");
      gtk_label_set_xalign (GTK_LABEL (label), 0.0);
      gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
      gtk_label_set_max_width_chars (GTK_LABEL (label), 50);
      gtk_style_context_add_class (gtk_widget_get_style_context (label), "dim-label");
      gtk_grid_attach (GTK_GRID (grid), label, 0, 3, 2, 1);
    }

  g_signal_connect_swapped (e.entry, "changed", G_CALLBACK (editor_validate), &e);
  g_signal_connect_swapped (e.combo, "changed", G_CALLBACK (editor_validate), &e);
  editor_validate (&e);

  gtk_widget_show_all (grid);
  gtk_widget_grab_focus (e.entry);

  if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK
      && gtk_combo_box_get_active_iter (GTK_COMBO_BOX (e.combo), &iter))
    {
      gtk_tree_model_get (gtk_combo_box_get_model (GTK_COMBO_BOX (e.combo)), &iter, 0, browser_out, -1);
      *name_out = g_strstrip (g_strdup (gtk_entry_get_text (GTK_ENTRY (e.entry))));
      ok = TRUE;
    }

  gtk_widget_destroy (dialog);
  return ok;
}

static void
settings_add_clicked (Settings *s)
{
  gchar *name = NULL, *browser = NULL;
  GError *error = NULL;
  Profile *profile;

  if (s->browsers->len == 0)
    {
      bp_show_error (GTK_WINDOW (s->dialog), NULL, "No supported browser found",
                     "Install Firefox, Chrome, Chromium or another Firefox- or "
                     "Chromium-based browser, then open Settings again.");
      return;
    }

  if (!settings_run_editor (s, NULL, &name, &browser))
    return;

  profile = profile_new (name, browser);
  g_free (name);
  g_free (browser);

  if (!profile_ensure_dir (profile, &error))
    {
      settings_error (s, "Cannot create the profile folder", error);
      g_error_free (error);
      profile_free (profile);
      return;
    }

  g_ptr_array_add (s->profiles, profile);
  if (!settings_save (s))
    {
      /* the folder is still empty, nothing is lost by removing it */
      profile_delete_dir (profile, NULL);
      g_ptr_array_remove (s->profiles, profile);
      profile = NULL;
    }

  settings_refill (s, profile);
}

static void
settings_edit_clicked (Settings *s)
{
  Profile *profile = settings_get_selected (s, NULL);
  gchar *name = NULL, *browser = NULL;

  if (profile == NULL || !settings_run_editor (s, profile, &name, &browser))
    return;

  g_free (profile->name);
  g_free (profile->browser);
  profile->name = name;
  profile->browser = browser;

  settings_save (s);
  settings_refill (s, profile);
}

static void
settings_remove_clicked (Settings *s)
{
  gint index;
  Profile *profile = settings_get_selected (s, &index);
  GtkWidget *dialog, *button;
  GError *error = NULL;
  gchar *dir, *shown_dir;
  gint response;

  if (profile == NULL)
    return;

  dir = profile_get_dir (profile);
  shown_dir = display_path (dir);
  dialog = gtk_message_dialog_new (GTK_WINDOW (s->dialog),
                                   GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
                                   GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                                   "Remove profile \"%s\"?", profile->name);
  gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (dialog),
                                            "Its data folder holds bookmarks, history, cookies and "
                                            "saved passwords:\n%s\n\n"
                                            "Deleted files cannot be restored.",
                                            shown_dir);
  g_free (shown_dir);
  gtk_window_set_icon_name (GTK_WINDOW (dialog), BP_ICON_NAME);
  gtk_dialog_add_buttons (GTK_DIALOG (dialog),
                          "_Cancel", GTK_RESPONSE_CANCEL,
                          "_Keep Files", RESPONSE_KEEP_FILES,
                          "_Delete Files", RESPONSE_DELETE_FILES,
                          NULL);
  button = gtk_dialog_get_widget_for_response (GTK_DIALOG (dialog), RESPONSE_DELETE_FILES);
  gtk_style_context_add_class (gtk_widget_get_style_context (button), "destructive-action");
  gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_CANCEL);

  response = gtk_dialog_run (GTK_DIALOG (dialog));
  gtk_widget_destroy (dialog);

  if (response == RESPONSE_DELETE_FILES)
    {
      if (browser_profile_in_use (dir))
        {
          bp_show_error (GTK_WINDOW (s->dialog), NULL, "The profile is in use",
                         "Close the browser windows of this profile, then try again.");
          response = GTK_RESPONSE_CANCEL;
        }
      else if (!profile_delete_dir (profile, &error))
        {
          settings_error (s, "Cannot delete the profile folder", error);
          g_error_free (error);
          response = GTK_RESPONSE_CANCEL;
        }
    }

  g_free (dir);

  if (response != RESPONSE_KEEP_FILES && response != RESPONSE_DELETE_FILES)
    return;

  g_ptr_array_remove (s->profiles, profile);
  settings_save (s);

  index = MIN (index, (gint) s->profiles->len - 1);
  settings_refill (s, index >= 0 ? g_ptr_array_index (s->profiles, index) : NULL);
}

static void
settings_move (Settings *s,
               gint delta)
{
  gint index;
  Profile *profile = settings_get_selected (s, &index);
  gint target = index + delta;

  if (profile == NULL || target < 0 || target >= (gint) s->profiles->len)
    return;

  s->profiles->pdata[index] = s->profiles->pdata[target];
  s->profiles->pdata[target] = profile;

  settings_save (s);
  settings_refill (s, profile);
}

static void
settings_up_clicked (Settings *s)
{
  settings_move (s, -1);
}

static void
settings_down_clicked (Settings *s)
{
  settings_move (s, +1);
}

static void
settings_folder_clicked (Settings *s)
{
  Profile *profile = settings_get_selected (s, NULL);
  GError *error = NULL;
  gchar *dir, *uri;

  if (profile == NULL)
    return;

  if (!profile_ensure_dir (profile, &error))
    {
      settings_error (s, "Cannot create the profile folder", error);
      g_error_free (error);
      return;
    }

  dir = profile_get_dir (profile);
  uri = g_filename_to_uri (dir, NULL, NULL);
  if (uri == NULL || !gtk_show_uri_on_window (GTK_WINDOW (s->dialog), uri, GDK_CURRENT_TIME, &error))
    {
      settings_error (s, "Cannot open the profile folder", error);
      g_clear_error (&error);
    }

  g_free (uri);
  g_free (dir);
}

static void
settings_active_toggled (GtkCellRendererToggle *renderer,
                         gchar *path_string,
                         Settings *s)
{
  GtkTreeIter iter;
  Profile *profile = NULL;

  if (!gtk_tree_model_get_iter_from_string (GTK_TREE_MODEL (s->store), &iter, path_string))
    return;

  gtk_tree_model_get (GTK_TREE_MODEL (s->store), &iter, COL_PROFILE, &profile, -1);
  profile->active = !profile->active;
  gtk_list_store_set (s->store, &iter, COL_ACTIVE, profile->active, -1);
  settings_save (s);
}

static void
settings_row_activated (GtkTreeView *view,
                        GtkTreePath *path,
                        GtkTreeViewColumn *column,
                        Settings *s)
{
  settings_edit_clicked (s);
}

static void
settings_free (gpointer data)
{
  Settings *s = data;

  if (s->profiles != NULL)
    g_ptr_array_unref (s->profiles);
  g_ptr_array_unref (s->browsers);
  g_free (s);
}

static GtkWidget *
settings_button_new (Settings *s,
                     GtkWidget *box,
                     const gchar *label,
                     const gchar *icon_name,
                     GCallback callback)
{
  GtkWidget *button = gtk_button_new_with_mnemonic (label);

  gtk_button_set_image (GTK_BUTTON (button), gtk_image_new_from_icon_name (icon_name, GTK_ICON_SIZE_BUTTON));
  gtk_button_set_always_show_image (GTK_BUTTON (button), TRUE);
  gtk_widget_set_halign (gtk_bin_get_child (GTK_BIN (button)), GTK_ALIGN_START);
  g_signal_connect_swapped (button, "clicked", callback, s);
  gtk_box_pack_start (GTK_BOX (box), button, FALSE, FALSE, 0);

  return button;
}

static gchar *
settings_detected_text (Settings *s)
{
  GString *text = g_string_new (NULL);

  if (s->browsers->len == 0)
    {
      g_string_append (text, "No supported browser found. Firefox, Firefox ESR, LibreWolf, "
                             "Waterfox, Floorp, Zen, Google Chrome, Chromium, Brave, "
                             "Microsoft Edge, Vivaldi, Opera and Yandex Browser are supported.");
      return g_string_free (text, FALSE);
    }

  g_string_append (text, "Detected browsers: ");
  for (guint i = 0; i < s->browsers->len; i++)
    {
      const Browser *browser = g_ptr_array_index (s->browsers, i);

      if (i > 0)
        g_string_append (text, ", ");
      g_string_append (text, browser->kind->name);
    }

  return g_string_free (text, FALSE);
}

static GtkWidget *
settings_note_new (const gchar *text)
{
  GtkWidget *label = gtk_label_new (text);

  gtk_label_set_xalign (GTK_LABEL (label), 0.0);
  gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
  gtk_label_set_selectable (GTK_LABEL (label), TRUE);
  gtk_widget_set_can_focus (label, FALSE);
  gtk_style_context_add_class (gtk_widget_get_style_context (label), "dim-label");

  return label;
}

GtkWidget *
settings_dialog_new (GdkScreen *screen)
{
  Settings *s = g_new0 (Settings, 1);
  GtkWidget *content, *vbox, *hbox, *scrolled, *buttons;
  GtkTreeViewColumn *column;
  GtkCellRenderer *renderer;
  GError *error = NULL;
  gchar *path, *root, *text;

  s->profiles = profiles_load (&error);
  s->browsers = browsers_detect ();

  s->dialog = gtk_dialog_new_with_buttons ("Browser Profiles – Settings", NULL, 0,
                                           "_Close", GTK_RESPONSE_CLOSE, NULL);
  if (screen != NULL)
    gtk_window_set_screen (GTK_WINDOW (s->dialog), screen);
  gtk_window_set_icon_name (GTK_WINDOW (s->dialog), BP_ICON_NAME);
  gtk_window_set_default_size (GTK_WINDOW (s->dialog), 640, 400);
  g_signal_connect (s->dialog, "response", G_CALLBACK (gtk_widget_destroy), NULL);
  g_object_set_data_full (G_OBJECT (s->dialog), "bp-settings", s, settings_free);

  content = gtk_dialog_get_content_area (GTK_DIALOG (s->dialog));
  vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
  gtk_container_set_border_width (GTK_CONTAINER (vbox), 12);
  gtk_box_pack_start (GTK_BOX (content), vbox, TRUE, TRUE, 0);

  if (s->profiles == NULL)
    {
      /* do not offer editing: saving would overwrite the damaged file */
      text = g_strdup_printf ("Cannot read the profile list.\n\n%s\n\n"
                              "Fix or remove the file, then open Settings again.",
                              error->message);
      gtk_box_pack_start (GTK_BOX (vbox), settings_note_new (text), FALSE, FALSE, 0);
      g_free (text);
      g_error_free (error);
      gtk_widget_show_all (vbox);
      return s->dialog;
    }

  hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_box_pack_start (GTK_BOX (vbox), hbox, TRUE, TRUE, 0);

  s->store = gtk_list_store_new (N_COLUMNS, G_TYPE_POINTER, G_TYPE_BOOLEAN, G_TYPE_ICON,
                                 G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
  s->view = gtk_tree_view_new_with_model (GTK_TREE_MODEL (s->store));
  g_object_unref (s->store);
  gtk_tree_view_set_tooltip_column (GTK_TREE_VIEW (s->view), COL_TOOLTIP);
  g_signal_connect (s->view, "row-activated", G_CALLBACK (settings_row_activated), s);
  g_signal_connect_swapped (gtk_tree_view_get_selection (GTK_TREE_VIEW (s->view)), "changed",
                            G_CALLBACK (settings_update_buttons), s);

  renderer = gtk_cell_renderer_toggle_new ();
  g_signal_connect (renderer, "toggled", G_CALLBACK (settings_active_toggled), s);
  column = gtk_tree_view_column_new_with_attributes ("Active", renderer, "active", COL_ACTIVE, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (s->view), column);

  column = gtk_tree_view_column_new ();
  gtk_tree_view_column_set_title (column, "Name");
  gtk_tree_view_column_set_expand (column, TRUE);
  renderer = gtk_cell_renderer_pixbuf_new ();
  gtk_tree_view_column_pack_start (column, renderer, FALSE);
  gtk_tree_view_column_add_attribute (column, renderer, "gicon", COL_ICON);
  renderer = gtk_cell_renderer_text_new ();
  g_object_set (renderer, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
  gtk_tree_view_column_pack_start (column, renderer, TRUE);
  gtk_tree_view_column_add_attribute (column, renderer, "text", COL_NAME);
  gtk_tree_view_append_column (GTK_TREE_VIEW (s->view), column);

  renderer = gtk_cell_renderer_text_new ();
  column = gtk_tree_view_column_new_with_attributes ("Browser", renderer, "text", COL_BROWSER, NULL);
  gtk_tree_view_append_column (GTK_TREE_VIEW (s->view), column);

  scrolled = gtk_scrolled_window_new (NULL, NULL);
  gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (scrolled), GTK_SHADOW_IN);
  gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
  gtk_container_add (GTK_CONTAINER (scrolled), s->view);
  gtk_box_pack_start (GTK_BOX (hbox), scrolled, TRUE, TRUE, 0);

  buttons = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_box_pack_start (GTK_BOX (hbox), buttons, FALSE, FALSE, 0);
  settings_button_new (s, buttons, "_Add…", "list-add", G_CALLBACK (settings_add_clicked));
  s->edit_button = settings_button_new (s, buttons, "_Edit…", "document-edit", G_CALLBACK (settings_edit_clicked));
  s->remove_button = settings_button_new (s, buttons, "_Remove…", "list-remove", G_CALLBACK (settings_remove_clicked));
  s->up_button = settings_button_new (s, buttons, "Move _Up", "go-up", G_CALLBACK (settings_up_clicked));
  s->down_button = settings_button_new (s, buttons, "Move _Down", "go-down", G_CALLBACK (settings_down_clicked));
  s->folder_button = settings_button_new (s, buttons, "Open _Folder", "folder-open", G_CALLBACK (settings_folder_clicked));

  text = settings_detected_text (s);
  gtk_box_pack_start (GTK_BOX (vbox), settings_note_new (text), FALSE, FALSE, 0);
  g_free (text);

  path = profiles_get_data_root ();
  root = display_path (path);
  g_free (path);
  text = g_strdup_printf ("Profile data is kept in %s/<random id>. "
                          "Only active profiles are shown in the panel menu.",
                          root);
  gtk_box_pack_start (GTK_BOX (vbox), settings_note_new (text), FALSE, FALSE, 0);
  g_free (text);
  g_free (root);

  settings_refill (s, s->profiles->len > 0 ? g_ptr_array_index (s->profiles, 0) : NULL);
  gtk_widget_show_all (vbox);

  return s->dialog;
}
