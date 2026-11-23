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

/* Supported browsers: detection, launching with a custom profile folder. */

#ifndef BP_BROWSERS_H
#define BP_BROWSERS_H

#include <gio/gio.h>

G_BEGIN_DECLS

typedef enum
{
  BROWSER_FAMILY_FIREFOX,  /* --profile <dir> */
  BROWSER_FAMILY_CHROMIUM, /* --user-data-dir=<dir> */
} BrowserFamily;

/* A browser this plugin knows how to start with a separate profile. */
typedef struct
{
  const gchar *id;             /* stable id stored in profiles.ini */
  const gchar *name;           /* display name */
  const gchar *icon_name;      /* themed icon used when no desktop file icon */
  BrowserFamily family;
  const gchar *executables[4]; /* executable basenames, NULL-terminated */
} BrowserKind;

/* A browser found installed on this system. */
typedef struct
{
  const BrowserKind *kind;
  gchar *executable; /* absolute path */
  GIcon *icon;
} Browser;

const BrowserKind *
browser_kind_lookup (const gchar *id);

const BrowserKind *
browser_kind_for_executable (const gchar *executable);

/* Installed browsers (Browser *), in a fixed order: Firefox family first. */
GPtrArray *
browsers_detect (void);

const Browser *
browsers_find (GPtrArray *browsers,
               const gchar *id);

/* Icon for a browser id: the installed browser's icon, else a themed icon. */
GIcon *
browsers_get_icon (GPtrArray *browsers,
                   const gchar *id);

/* Display name for a browser id, or the id itself for an unknown browser. */
const gchar *
browsers_get_name (const gchar *id);

gchar **
browser_build_argv (const Browser *browser,
                    const gchar *profile_dir);

gboolean
browser_launch (const Browser *browser,
                const gchar *profile_dir,
                GError **error);

/* TRUE when a running browser holds the lock of this profile folder. */
gboolean
browser_profile_in_use (const gchar *profile_dir);

G_END_DECLS

#endif /* BP_BROWSERS_H */
