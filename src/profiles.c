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

#define _XOPEN_SOURCE 700 /* nftw */

#include "profiles.h"

#include <errno.h>
#include <ftw.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#define CONFIG_FILE_NAME "profiles.ini"

Profile *
profile_new (const gchar *name,
             const gchar *browser)
{
  Profile *profile = g_new0 (Profile, 1);

  profile->id = g_uuid_string_random ();
  profile->name = g_strdup (name);
  profile->browser = g_strdup (browser);
  profile->active = TRUE;

  return profile;
}

void
profile_free (Profile *profile)
{
  if (profile == NULL)
    return;

  g_free (profile->id);
  g_free (profile->name);
  g_free (profile->browser);
  g_free (profile);
}

gchar *
profiles_get_config_file (void)
{
  return g_build_filename (g_get_user_config_dir (), PROFILES_APP_ID, CONFIG_FILE_NAME, NULL);
}

gchar *
profiles_get_data_root (void)
{
  return g_build_filename (g_get_user_data_dir (), PROFILES_APP_ID, NULL);
}

gchar *
profile_get_dir (const Profile *profile)
{
  gchar *root = profiles_get_data_root ();
  gchar *dir = g_build_filename (root, profile->id, NULL);

  g_free (root);
  return dir;
}

GPtrArray *
profiles_load (GError **error)
{
  GPtrArray *profiles = g_ptr_array_new_with_free_func ((GDestroyNotify) profile_free);
  gchar *file = profiles_get_config_file ();
  GKeyFile *keyfile = g_key_file_new ();
  GError *local_error = NULL;
  gchar **groups;

  if (!g_key_file_load_from_file (keyfile, file, G_KEY_FILE_KEEP_COMMENTS, &local_error))
    {
      if (g_error_matches (local_error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
        {
          g_error_free (local_error);
        }
      else
        {
          g_propagate_prefixed_error (error, local_error, "%s: ", file);
          g_clear_pointer (&profiles, g_ptr_array_unref);
        }

      g_key_file_free (keyfile);
      g_free (file);
      return profiles;
    }

  /* groups come back in file order, which is the menu order */
  groups = g_key_file_get_groups (keyfile, NULL);
  for (gsize i = 0; groups[i] != NULL; i++)
    {
      Profile *profile;

      if (!g_uuid_string_is_valid (groups[i]) || profiles_find (profiles, groups[i]) != NULL)
        continue;

      profile = g_new0 (Profile, 1);
      profile->id = g_strdup (groups[i]);
      profile->name = g_key_file_get_string (keyfile, groups[i], "Name", NULL);
      profile->browser = g_key_file_get_string (keyfile, groups[i], "Browser", NULL);
      profile->active = TRUE;
      if (g_key_file_has_key (keyfile, groups[i], "Active", NULL))
        profile->active = g_key_file_get_boolean (keyfile, groups[i], "Active", NULL);

      if (profile->name == NULL || *g_strstrip (profile->name) == '\0')
        {
          g_free (profile->name);
          profile->name = g_strdup ("Unnamed");
        }
      if (profile->browser == NULL)
        profile->browser = g_strdup ("");

      g_ptr_array_add (profiles, profile);
    }

  g_strfreev (groups);
  g_key_file_free (keyfile);
  g_free (file);

  return profiles;
}

gboolean
profiles_save (GPtrArray *profiles,
               GError **error)
{
  GKeyFile *keyfile = g_key_file_new ();
  gchar *file = profiles_get_config_file ();
  gchar *dir = g_path_get_dirname (file);
  gchar *data_root = profiles_get_data_root ();
  gchar *comment;
  gboolean ok = FALSE;

  for (guint i = 0; i < profiles->len; i++)
    {
      const Profile *profile = g_ptr_array_index (profiles, i);

      g_key_file_set_string (keyfile, profile->id, "Name", profile->name);
      g_key_file_set_string (keyfile, profile->id, "Browser", profile->browser);
      g_key_file_set_boolean (keyfile, profile->id, "Active", profile->active);
    }

  if (profiles->len > 0)
    {
      comment = g_strdup_printf (" Browser Profiles panel plugin. Section name = data folder in %s", data_root);
      g_key_file_set_comment (keyfile, NULL, NULL, comment, NULL);
      g_free (comment);
    }

  if (g_mkdir_with_parents (dir, 0700) != 0)
    {
      int saved_errno = errno;
      g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (saved_errno),
                   "Cannot create folder %s: %s", dir, g_strerror (saved_errno));
    }
  else
    {
      ok = g_key_file_save_to_file (keyfile, file, error);
    }

  g_free (data_root);
  g_free (dir);
  g_free (file);
  g_key_file_free (keyfile);

  return ok;
}

Profile *
profiles_find (GPtrArray *profiles,
               const gchar *id)
{
  if (profiles == NULL || id == NULL)
    return NULL;

  for (guint i = 0; i < profiles->len; i++)
    {
      Profile *profile = g_ptr_array_index (profiles, i);
      if (g_ascii_strcasecmp (profile->id, id) == 0)
        return profile;
    }

  return NULL;
}

gboolean
profiles_name_taken (GPtrArray *profiles,
                     const gchar *name,
                     const Profile *except)
{
  gchar *wanted = g_utf8_casefold (name, -1);
  gboolean taken = FALSE;

  for (guint i = 0; i < profiles->len && !taken; i++)
    {
      const Profile *profile = g_ptr_array_index (profiles, i);
      gchar *other;

      if (profile == except)
        continue;

      other = g_utf8_casefold (profile->name, -1);
      taken = g_utf8_collate (wanted, other) == 0;
      g_free (other);
    }

  g_free (wanted);
  return taken;
}

gboolean
profile_ensure_dir (const Profile *profile,
                    GError **error)
{
  gchar *root = profiles_get_data_root ();
  gchar *dir = g_build_filename (root, profile->id, NULL);
  const gchar *failed = NULL;
  int saved_errno = 0;

  /* browser profiles hold cookies and saved passwords: owner only */
  if (g_mkdir_with_parents (root, 0700) != 0)
    failed = root;
  else if (g_mkdir (dir, 0700) != 0 && errno != EEXIST)
    failed = dir;

  if (failed != NULL)
    {
      saved_errno = errno;
      g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (saved_errno),
                   "Cannot create folder %s: %s", failed, g_strerror (saved_errno));
    }

  g_free (dir);
  g_free (root);

  return failed == NULL;
}

static int delete_errno;
static gchar *delete_failed_path;

static int
delete_entry (const char *path,
              const struct stat *sb,
              int typeflag,
              struct FTW *ftwbuf)
{
  if (remove (path) != 0)
    {
      delete_errno = errno;
      delete_failed_path = g_strdup (path);
      return 1;
    }

  return 0;
}

gboolean
profile_delete_dir (const Profile *profile,
                    GError **error)
{
  gchar *dir;
  gboolean ok = TRUE;

  /* never build a path from something that is not a plain UUID */
  if (!g_uuid_string_is_valid (profile->id))
    {
      g_set_error (error, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                   "Refusing to delete the folder of profile with invalid id \"%s\"", profile->id);
      return FALSE;
    }

  dir = profile_get_dir (profile);
  if (g_file_test (dir, G_FILE_TEST_IS_DIR) && !g_file_test (dir, G_FILE_TEST_IS_SYMLINK))
    {
      delete_errno = 0;
      delete_failed_path = NULL;

      if (nftw (dir, delete_entry, 32, FTW_DEPTH | FTW_PHYS | FTW_MOUNT) != 0)
        {
          int saved_errno = delete_errno != 0 ? delete_errno : errno;

          g_set_error (error, G_FILE_ERROR, g_file_error_from_errno (saved_errno),
                       "Cannot delete %s: %s",
                       delete_failed_path != NULL ? delete_failed_path : dir,
                       g_strerror (saved_errno));
          ok = FALSE;
        }

      g_clear_pointer (&delete_failed_path, g_free);
    }

  g_free (dir);
  return ok;
}
