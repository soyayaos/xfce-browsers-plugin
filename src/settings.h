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

/* Settings dialog: create, edit, hide, reorder and remove profiles. */

#ifndef BP_SETTINGS_H
#define BP_SETTINGS_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

#define BP_ICON_NAME "xfce4-browser-profiles"

GtkWidget *
settings_dialog_new (GdkScreen *screen);

/* Error message; modal when parent is set, otherwise a free-standing window. */
void
bp_show_error (GtkWindow *parent,
               GdkScreen *screen,
               const gchar *primary,
               const gchar *secondary);

G_END_DECLS

#endif /* BP_SETTINGS_H */
