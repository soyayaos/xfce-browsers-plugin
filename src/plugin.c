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

/* Panel button: left click lists active profiles, right click shows
 * Settings / About. Ctrl+right click keeps the standard panel menu
 * (Move, Remove, Panel Preferences). */

#include "browsers.h"
#include "profiles.h"
#include "settings.h"

#include <libxfce4panel/libxfce4panel.h>

#ifndef PACKAGE_VERSION
#define PACKAGE_VERSION "0.0.0"
#endif

typedef struct
{
  XfcePanelPlugin *plugin;
  GtkWidget *button;
  GtkWidget *image;
  GtkWidget *menu;
  GtkWidget *context_menu;
  GtkWidget *settings;
} BpPlugin;

static void
bp_show_settings (BpPlugin *bp);

static GdkScreen *
bp_screen (BpPlugin *bp)
{
  return gtk_widget_get_screen (GTK_WIDGET (bp->plugin));
}

static GtkWidget *
bp_menu_item_new (GIcon *icon,
                  const gchar *icon_name,
                  const gchar *text)
{
  GtkWidget *item = gtk_menu_item_new ();
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *image, *label;

  if (icon != NULL)
    image = gtk_image_new_from_gicon (icon, GTK_ICON_SIZE_MENU);
  else
    image = gtk_image_new_from_icon_name (icon_name, GTK_ICON_SIZE_MENU);

  /* a plain label: profile names may contain underscores */
  label = gtk_label_new (text);
  gtk_label_set_xalign (GTK_LABEL (label), 0.0);

  gtk_box_pack_start (GTK_BOX (box), image, FALSE, FALSE, 0);
  gtk_box_pack_start (GTK_BOX (box), label, TRUE, TRUE, 0);
  gtk_container_add (GTK_CONTAINER (item), box);
  gtk_widget_show_all (item);

  return item;
}

static void
bp_launch_profile (GtkMenuItem *item,
                   BpPlugin *bp)
{
  const gchar *id = g_object_get_data (G_OBJECT (item), "bp-profile-id");
  GPtrArray *profiles, *browsers = NULL;
  const Browser *browser;
  GError *error = NULL;
  Profile *profile;
  gchar *dir, *secondary;

  /* read the list again: Settings may have changed it since the menu opened */
  profiles = profiles_load (&error);
  profile = profiles_find (profiles, id);
  if (profile == NULL)
    {
      bp_show_error (NULL, bp_screen (bp), "The profile no longer exists",
                     error != NULL ? error->message : NULL);
      goto out;
    }

  browsers = browsers_detect ();
  browser = browsers_find (browsers, profile->browser);
  if (browser == NULL)
    {
      secondary = g_strdup_printf ("Profile \"%s\" uses %s, which is no longer installed. "
                                   "Choose another browser for it in Settings.",
                                   profile->name, browsers_get_name (profile->browser));
      bp_show_error (NULL, bp_screen (bp), "Browser not found", secondary);
      g_free (secondary);
      goto out;
    }

  dir = profile_get_dir (profile);
  if (!profile_ensure_dir (profile, &error)
      || !browser_launch (browser, dir, &error))
    {
      secondary = g_strdup_printf ("%s: %s", profile->name, error->message);
      bp_show_error (NULL, bp_screen (bp), "Cannot start the browser", secondary);
      g_free (secondary);
    }
  g_free (dir);

out:
  g_clear_error (&error);
  if (browsers != NULL)
    g_ptr_array_unref (browsers);
  if (profiles != NULL)
    g_ptr_array_unref (profiles);
}

static GtkWidget *
bp_build_profiles_menu (BpPlugin *bp)
{
  GtkWidget *menu = gtk_menu_new ();
  GtkWidget *item;
  GPtrArray *profiles, *browsers;
  GError *error = NULL;
  guint shown = 0;

  profiles = profiles_load (&error);
  if (profiles == NULL)
    {
      item = bp_menu_item_new (NULL, "dialog-error", "Cannot read the profile list");
      gtk_widget_set_tooltip_text (item, error->message);
      gtk_widget_set_sensitive (item, FALSE);
      gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
      g_error_free (error);
      return menu;
    }

  browsers = browsers_detect ();
  for (guint i = 0; i < profiles->len; i++)
    {
      const Profile *profile = g_ptr_array_index (profiles, i);
      GIcon *icon;

      if (!profile->active)
        continue;

      icon = browsers_get_icon (browsers, profile->browser);
      item = bp_menu_item_new (icon, NULL, profile->name);
      g_object_unref (icon);

      if (browsers_find (browsers, profile->browser) == NULL)
        {
          gchar *tooltip = g_strdup_printf ("%s is not installed", browsers_get_name (profile->browser));
          gtk_widget_set_tooltip_text (item, tooltip);
          gtk_widget_set_sensitive (item, FALSE);
          g_free (tooltip);
        }

      g_object_set_data_full (G_OBJECT (item), "bp-profile-id", g_strdup (profile->id), g_free);
      g_signal_connect (item, "activate", G_CALLBACK (bp_launch_profile), bp);
      gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
      shown++;
    }

  if (shown == 0)
    {
      item = bp_menu_item_new (NULL, "list-add", "Add a profile in Settings…");
      g_signal_connect_swapped (item, "activate", G_CALLBACK (bp_show_settings), bp);
      gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);
    }

  g_ptr_array_unref (browsers);
  g_ptr_array_unref (profiles);
  return menu;
}

static void
bp_menu_deactivated (GtkMenuShell *menu,
                     BpPlugin *bp)
{
  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (bp->button), FALSE);
}

static void
bp_popup_profiles (BpPlugin *bp,
                   GdkEvent *event)
{
  /* the old menu is destroyed only now: "activate" of its item fires
   * after "deactivate", so it cannot be destroyed on close */
  if (bp->menu != NULL)
    gtk_widget_destroy (bp->menu);

  bp->menu = bp_build_profiles_menu (bp);
  gtk_menu_attach_to_widget (GTK_MENU (bp->menu), bp->button, NULL);
  g_signal_connect (bp->menu, "deactivate", G_CALLBACK (bp_menu_deactivated), bp);

  gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (bp->button), TRUE);
  xfce_panel_plugin_popup_menu (bp->plugin, GTK_MENU (bp->menu), bp->button, event);
}

static void
bp_settings_destroyed (GtkWidget *dialog,
                       BpPlugin *bp)
{
  bp->settings = NULL;
  xfce_panel_plugin_unblock_menu (bp->plugin);
}

static void
bp_show_settings (BpPlugin *bp)
{
  if (bp->settings != NULL)
    {
      gtk_window_present (GTK_WINDOW (bp->settings));
      return;
    }

  xfce_panel_plugin_block_menu (bp->plugin);
  bp->settings = settings_dialog_new (bp_screen (bp));
  g_signal_connect (bp->settings, "destroy", G_CALLBACK (bp_settings_destroyed), bp);
  gtk_widget_show (bp->settings);
}

static void
bp_show_about (BpPlugin *bp)
{
  const gchar *authors[] = { "Soya Yaos <hi@soyayaos.com>", NULL };

  gtk_show_about_dialog (NULL,
                         "program-name", "Browser Profiles",
                         "version", PACKAGE_VERSION,
                         "copyright", "Copyright © 2026 Soya Yaos",
                         "authors", authors,
                         "license-type", GTK_LICENSE_GPL_2_0,
                         "comments", "Xfce panel plugin that starts Firefox- and Chromium-based "
                                     "browsers with separate, isolated profiles.",
                         "logo-icon-name", BP_ICON_NAME,
                         "icon-name", BP_ICON_NAME,
                         "screen", bp_screen (bp),
                         NULL);
}

static GtkWidget *
bp_build_context_menu (BpPlugin *bp)
{
  GtkWidget *menu = gtk_menu_new ();
  GtkWidget *item;

  item = bp_menu_item_new (NULL, "preferences-system", "Settings");
  g_signal_connect_swapped (item, "activate", G_CALLBACK (bp_show_settings), bp);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  item = bp_menu_item_new (NULL, "help-about", "About");
  g_signal_connect_swapped (item, "activate", G_CALLBACK (bp_show_about), bp);
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), item);

  gtk_menu_attach_to_widget (GTK_MENU (menu), bp->button, NULL);
  return menu;
}

static gboolean
bp_button_pressed (GtkWidget *button,
                   GdkEventButton *event,
                   BpPlugin *bp)
{
  guint modifiers = event->state & gtk_accelerator_get_default_mod_mask ();

  /* Ctrl+click: let the panel show its own menu (Move, Remove, ...) */
  if (modifiers == GDK_CONTROL_MASK)
    return FALSE;

  if (event->type != GDK_BUTTON_PRESS)
    return event->button == 1 || event->button == 3;

  if (event->button == 1)
    {
      bp_popup_profiles (bp, (GdkEvent *) event);
      return TRUE;
    }

  if (event->button == 3)
    {
      if (bp->context_menu == NULL)
        bp->context_menu = bp_build_context_menu (bp);
      xfce_panel_plugin_popup_menu (bp->plugin, GTK_MENU (bp->context_menu), bp->button, (GdkEvent *) event);
      return TRUE;
    }

  return FALSE;
}

static gboolean
bp_size_changed (XfcePanelPlugin *plugin,
                 gint size,
                 BpPlugin *bp)
{
  size /= xfce_panel_plugin_get_nrows (plugin);
  gtk_widget_set_size_request (bp->button, size, size);
  gtk_image_set_pixel_size (GTK_IMAGE (bp->image), xfce_panel_plugin_get_icon_size (plugin));

  return TRUE;
}

/* xfce4-panel --plugin-event=browser-profiles:popup:bool:true
 * opens the profile menu, e.g. from a keyboard shortcut */
static gboolean
bp_remote_event (XfcePanelPlugin *plugin,
                 const gchar *name,
                 const GValue *value,
                 BpPlugin *bp)
{
  if (g_strcmp0 (name, "popup") != 0)
    return FALSE;

  if (gtk_widget_get_visible (GTK_WIDGET (plugin)))
    bp_popup_profiles (bp, NULL);

  return TRUE;
}

static void
bp_free (XfcePanelPlugin *plugin,
         BpPlugin *bp)
{
  if (bp->settings != NULL)
    {
      g_signal_handlers_disconnect_by_data (bp->settings, bp);
      gtk_widget_destroy (bp->settings);
    }
  if (bp->menu != NULL)
    gtk_widget_destroy (bp->menu);
  if (bp->context_menu != NULL)
    gtk_widget_destroy (bp->context_menu);

  g_free (bp);
}

static void
bp_construct (XfcePanelPlugin *plugin)
{
  BpPlugin *bp = g_new0 (BpPlugin, 1);
  GtkIconTheme *icon_theme;

  bp->plugin = plugin;

  xfce_panel_plugin_set_small (plugin, TRUE);

  bp->button = xfce_panel_create_toggle_button ();
  gtk_widget_set_tooltip_text (bp->button, "Browser profiles");
  gtk_container_add (GTK_CONTAINER (plugin), bp->button);

  /* handlers run in connection order: ours must come before the panel's
   * action-widget handler, otherwise every right click opens the panel menu */
  g_signal_connect (bp->button, "button-press-event", G_CALLBACK (bp_button_pressed), bp);
  xfce_panel_plugin_add_action_widget (plugin, bp->button);

  /* not a GThemedIcon with fallbacks: GTK tries every name in the current
   * theme before hicolor, so the theme's "web-browser" would beat our icon */
  icon_theme = gtk_icon_theme_get_for_screen (gtk_widget_get_screen (GTK_WIDGET (plugin)));
  bp->image = gtk_image_new_from_icon_name (gtk_icon_theme_has_icon (icon_theme, BP_ICON_NAME)
                                              ? BP_ICON_NAME
                                              : "web-browser",
                                            GTK_ICON_SIZE_BUTTON);
  gtk_container_add (GTK_CONTAINER (bp->button), bp->image);
  gtk_widget_show_all (bp->button);

  /* Properties / About also in the standard panel menu and in
   * Panel Preferences > Items */
  xfce_panel_plugin_menu_show_configure (plugin);
  xfce_panel_plugin_menu_show_about (plugin);
  g_signal_connect_swapped (plugin, "configure-plugin", G_CALLBACK (bp_show_settings), bp);
  g_signal_connect_swapped (plugin, "about", G_CALLBACK (bp_show_about), bp);

  g_signal_connect (plugin, "size-changed", G_CALLBACK (bp_size_changed), bp);
  g_signal_connect (plugin, "remote-event", G_CALLBACK (bp_remote_event), bp);
  g_signal_connect (plugin, "free-data", G_CALLBACK (bp_free), bp);

  bp_size_changed (plugin, xfce_panel_plugin_get_size (plugin), bp);
}

XFCE_PANEL_PLUGIN_REGISTER (bp_construct);
