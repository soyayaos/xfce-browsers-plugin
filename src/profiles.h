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

/* Profile list (~/.config/xfce4-browser-profiles/profiles.ini) and the
 * profile data folders (~/.local/share/xfce4-browser-profiles/<uuid>). */

#ifndef BP_PROFILES_H
#define BP_PROFILES_H

#include <glib.h>

G_BEGIN_DECLS

#define PROFILES_APP_ID "xfce4-browser-profiles"

typedef struct
{
  gchar *id;      /* random UUID, also the data folder name */
  gchar *name;    /* shown in the menu */
  gchar *browser; /* BrowserKind id */
  gboolean active; /* shown in the menu */
} Profile;

Profile *
profile_new (const gchar *name,
             const gchar *browser);

void
profile_free (Profile *profile);

gchar *
profiles_get_config_file (void);

gchar *
profiles_get_data_root (void);

gchar *
profile_get_dir (const Profile *profile);

/* Returns an array of Profile * in menu order, or NULL with error set when
 * the file exists but cannot be read. A missing file is an empty list. */
GPtrArray *
profiles_load (GError **error);

gboolean
profiles_save (GPtrArray *profiles,
               GError **error);

Profile *
profiles_find (GPtrArray *profiles,
               const gchar *id);

/* Case-insensitive check, ignoring the profile being edited. */
gboolean
profiles_name_taken (GPtrArray *profiles,
                     const gchar *name,
                     const Profile *except);

gboolean
profile_ensure_dir (const Profile *profile,
                    GError **error);

/* Deletes the data folder recursively, without following symlinks or
 * crossing into other file systems. */
gboolean
profile_delete_dir (const Profile *profile,
                    GError **error);

G_END_DECLS

#endif /* BP_PROFILES_H */
