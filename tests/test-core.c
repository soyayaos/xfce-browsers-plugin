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

/* Unit tests for profile storage and browser detection/launching.
 * Runs in a temporary XDG environment with fake browsers. */

#include "browsers.h"
#include "profiles.h"

#include <glib/gstdio.h>
#include <signal.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static gchar *tmp_root;
static gchar *bin_dir;

static gchar *
tmp_path (const gchar *relative)
{
  return g_build_filename (tmp_root, relative, NULL);
}

static void
write_file (const gchar *path,
            const gchar *contents,
            int mode)
{
  gchar *dir = g_path_get_dirname (path);

  g_assert_cmpint (g_mkdir_with_parents (dir, 0755), ==, 0);
  g_assert_true (g_file_set_contents (path, contents, -1, NULL));
  g_assert_cmpint (g_chmod (path, mode), ==, 0);
  g_free (dir);
}

/* fake browser: records its arguments into <tmp>/<name>.args */
static void
add_fake_browser (const gchar *exe_name,
                  const gchar *desktop_id,
                  const gchar *icon,
                  gboolean handles_http)
{
  gchar *exe = g_build_filename (bin_dir, exe_name, NULL);
  gchar *args_file = tmp_path (exe_name);
  gchar *script = g_strdup_printf ("#!/bin/sh\nprintf '%%s\\n' \"$@\" > '%s.args.tmp' && mv '%s.args.tmp' '%s.args'\n",
                                   args_file, args_file, args_file);
  gchar *desktop_path = g_strdup_printf ("%s/data/applications/%s.desktop", tmp_root, desktop_id);
  gchar *desktop = g_strdup_printf ("[Desktop Entry]\nType=Application\nName=%s\nExec=%s %%U\nIcon=%s\n%s",
                                    desktop_id, exe, icon,
                                    handles_http ? "MimeType=text/html;x-scheme-handler/http;x-scheme-handler/https;\n" : "");

  write_file (exe, script, 0755);
  write_file (desktop_path, desktop, 0644);

  g_free (exe);
  g_free (args_file);
  g_free (script);
  g_free (desktop_path);
  g_free (desktop);
}

static void
reset_config (void)
{
  gchar *file = profiles_get_config_file ();

  g_unlink (file);
  g_free (file);
}

static void
test_load_missing (void)
{
  GError *error = NULL;
  GPtrArray *profiles;

  reset_config ();
  profiles = profiles_load (&error);
  g_assert_no_error (error);
  g_assert_nonnull (profiles);
  g_assert_cmpuint (profiles->len, ==, 0);
  g_ptr_array_unref (profiles);
}

static void
test_roundtrip (void)
{
  GPtrArray *profiles = g_ptr_array_new_with_free_func ((GDestroyNotify) profile_free);
  GPtrArray *loaded;
  GError *error = NULL;
  Profile *a, *b, *c;

  reset_config ();
  a = profile_new ("Café; #1 = main", "firefox-esr");
  b = profile_new ("Résumé review", "google-chrome");
  c = profile_new ("Hidden_one", "librewolf");
  c->active = FALSE;
  g_ptr_array_add (profiles, a);
  g_ptr_array_add (profiles, b);
  g_ptr_array_add (profiles, c);

  g_assert_true (g_uuid_string_is_valid (a->id));
  g_assert_cmpstr (a->id, !=, b->id);

  g_assert_true (profiles_save (profiles, &error));
  g_assert_no_error (error);

  loaded = profiles_load (&error);
  g_assert_no_error (error);
  g_assert_cmpuint (loaded->len, ==, 3);
  for (guint i = 0; i < 3; i++)
    {
      Profile *expected = g_ptr_array_index (profiles, i);
      Profile *got = g_ptr_array_index (loaded, i);

      g_assert_cmpstr (got->id, ==, expected->id);
      g_assert_cmpstr (got->name, ==, expected->name);
      g_assert_cmpstr (got->browser, ==, expected->browser);
      g_assert_cmpint (got->active, ==, expected->active);
    }

  g_assert_true (profiles_find (loaded, b->id) == g_ptr_array_index (loaded, 1));
  g_assert_null (profiles_find (loaded, "nope"));

  g_ptr_array_unref (loaded);
  g_ptr_array_unref (profiles);
}

static void
test_load_skips_foreign_groups (void)
{
  gchar *file = profiles_get_config_file ();
  GError *error = NULL;
  GPtrArray *profiles;
  Profile *p;

  write_file (file,
              "[General]\nFoo=bar\n"
              "[0b5c3c4e-4f0a-4d6e-9a2b-1c2d3e4f5a6b]\nName=  Spaced  \nBrowser=chromium\n"
              "[../../etc]\nName=Evil\nBrowser=firefox\n"
              "[1b5c3c4e-4f0a-4d6e-9a2b-1c2d3e4f5a6b]\nBrowser=firefox\nActive=false\n",
              0644);

  profiles = profiles_load (&error);
  g_assert_no_error (error);
  g_assert_cmpuint (profiles->len, ==, 2);

  p = g_ptr_array_index (profiles, 0);
  g_assert_cmpstr (p->name, ==, "Spaced");
  g_assert_true (p->active);

  p = g_ptr_array_index (profiles, 1);
  g_assert_cmpstr (p->name, ==, "Unnamed");
  g_assert_false (p->active);

  g_ptr_array_unref (profiles);
  g_free (file);
}

static void
test_load_broken (void)
{
  gchar *file = profiles_get_config_file ();
  GError *error = NULL;
  GPtrArray *profiles;

  write_file (file, "this is [not a key file\n\x01\x02", 0644);
  profiles = profiles_load (&error);
  g_assert_null (profiles);
  g_assert_nonnull (error);
  g_error_free (error);
  g_free (file);
}

static void
test_name_taken (void)
{
  GPtrArray *profiles = g_ptr_array_new_with_free_func ((GDestroyNotify) profile_free);
  Profile *work = profile_new ("Résumé", "firefox");

  g_ptr_array_add (profiles, work);
  g_ptr_array_add (profiles, profile_new ("Home", "firefox"));

  g_assert_true (profiles_name_taken (profiles, "RÉSUMÉ", NULL));
  g_assert_true (profiles_name_taken (profiles, "home", NULL));
  g_assert_false (profiles_name_taken (profiles, "Résumé", work));
  g_assert_false (profiles_name_taken (profiles, "Other", NULL));

  g_ptr_array_unref (profiles);
}

static void
test_dirs (void)
{
  Profile *profile = profile_new ("Dirs", "firefox");
  gchar *root = profiles_get_data_root ();
  gchar *dir = profile_get_dir (profile);
  gchar *nested, *outside, *link;
  GError *error = NULL;
  GStatBuf st;

  g_assert_true (g_str_has_prefix (dir, root));
  g_assert_true (profile_ensure_dir (profile, &error));
  g_assert_no_error (error);
  g_assert_cmpint (g_stat (dir, &st), ==, 0);
  g_assert_cmpint (st.st_mode & 0777, ==, 0700);
  g_assert_true (profile_ensure_dir (profile, &error)); /* idempotent */

  /* nested content and a symlink to a file outside: the link goes, the file stays */
  nested = g_build_filename (dir, "a", "b", "c.txt", NULL);
  write_file (nested, "x", 0600);
  outside = tmp_path ("outside.txt");
  write_file (outside, "keep me", 0644);
  link = g_build_filename (dir, "a", "link", NULL);
  g_assert_cmpint (symlink (outside, link), ==, 0);

  g_assert_true (profile_delete_dir (profile, &error));
  g_assert_no_error (error);
  g_assert_false (g_file_test (dir, G_FILE_TEST_EXISTS));
  g_assert_true (g_file_test (outside, G_FILE_TEST_IS_REGULAR));
  g_assert_true (g_file_test (root, G_FILE_TEST_IS_DIR));

  /* deleting a missing folder is fine */
  g_assert_true (profile_delete_dir (profile, &error));

  /* an id that is not a UUID never turns into a path */
  g_free (profile->id);
  profile->id = g_strdup ("..");
  g_assert_false (profile_delete_dir (profile, &error));
  g_assert_nonnull (error);
  g_clear_error (&error);
  g_assert_true (g_file_test (root, G_FILE_TEST_IS_DIR));

  g_free (nested);
  g_free (outside);
  g_free (link);
  g_free (dir);
  g_free (root);
  profile_free (profile);
}

static void
test_kinds (void)
{
  g_assert_cmpstr (browser_kind_for_executable ("/usr/lib/firefox-esr/firefox-esr")->id, ==, "firefox-esr");
  g_assert_cmpstr (browser_kind_for_executable ("google-chrome-stable")->id, ==, "google-chrome");
  g_assert_cmpstr (browser_kind_for_executable ("/usr/bin/chromium-browser")->id, ==, "chromium");
  g_assert_null (browser_kind_for_executable ("/usr/bin/flatpak"));
  g_assert_null (browser_kind_for_executable (NULL));
  g_assert_cmpint (browser_kind_lookup ("librewolf")->family, ==, BROWSER_FAMILY_FIREFOX);
  g_assert_cmpint (browser_kind_lookup ("vivaldi")->family, ==, BROWSER_FAMILY_CHROMIUM);
  g_assert_null (browser_kind_lookup ("netscape"));
  g_assert_cmpstr (browsers_get_name ("netscape"), ==, "netscape");
  g_assert_cmpstr (browsers_get_name ("google-chrome"), ==, "Google Chrome");
}

static void
test_argv (void)
{
  Browser firefox = { browser_kind_lookup ("firefox"), (gchar *) "/usr/bin/firefox", NULL };
  Browser chrome = { browser_kind_lookup ("google-chrome"), (gchar *) "/opt/chrome", NULL };
  gchar **argv;

  argv = browser_build_argv (&firefox, "/home/u/my profile");
  g_assert_cmpuint (g_strv_length (argv), ==, 3);
  g_assert_cmpstr (argv[0], ==, "/usr/bin/firefox");
  g_assert_cmpstr (argv[1], ==, "--profile");
  g_assert_cmpstr (argv[2], ==, "/home/u/my profile");
  g_strfreev (argv);

  argv = browser_build_argv (&chrome, "/home/u/my profile");
  g_assert_cmpuint (g_strv_length (argv), ==, 2);
  g_assert_cmpstr (argv[1], ==, "--user-data-dir=/home/u/my profile");
  g_strfreev (argv);
}

static void
test_detect (void)
{
  GPtrArray *browsers = browsers_detect ();
  const Browser *chrome;
  GIcon *icon;
  gchar *expected_exe;

  /* firefox family first, then chromium; the PWA entry does not hide or
   * change the real Chrome, the unknown app is ignored */
  g_assert_cmpuint (browsers->len, ==, 2);
  g_assert_cmpstr (((Browser *) g_ptr_array_index (browsers, 0))->kind->id, ==, "firefox-esr");
  chrome = g_ptr_array_index (browsers, 1);
  g_assert_cmpstr (chrome->kind->id, ==, "google-chrome");

  expected_exe = g_build_filename (bin_dir, "google-chrome-stable", NULL);
  g_assert_cmpstr (chrome->executable, ==, expected_exe);
  g_free (expected_exe);

  icon = browsers_get_icon (browsers, "google-chrome");
  g_assert_true (G_IS_THEMED_ICON (icon));
  g_assert_cmpstr (g_themed_icon_get_names (G_THEMED_ICON (icon))[0], ==, "google-chrome");
  g_object_unref (icon);

  /* uninstalled browser: themed fallback icon */
  icon = browsers_get_icon (browsers, "vivaldi");
  g_assert_cmpstr (g_themed_icon_get_names (G_THEMED_ICON (icon))[0], ==, "vivaldi");
  g_object_unref (icon);

  g_assert_null (browsers_find (browsers, "firefox"));
  g_ptr_array_unref (browsers);
}

static gchar *
wait_for_file (const gchar *path)
{
  gchar *contents = NULL;

  for (int i = 0; i < 100 && !g_file_get_contents (path, &contents, NULL, NULL); i++)
    g_usleep (20000);

  return contents;
}

static void
test_launch (void)
{
  GPtrArray *browsers = browsers_detect ();
  Profile *profile = profile_new ("Launch", "firefox-esr");
  gchar *dir = profile_get_dir (profile);
  gchar *args_path = tmp_path ("firefox-esr.args");
  gchar *expected = g_strdup_printf ("--profile\n%s\n", dir);
  GError *error = NULL;
  gchar *args;

  g_assert_true (profile_ensure_dir (profile, &error));
  g_assert_true (browser_launch (browsers_find (browsers, "firefox-esr"), dir, &error));
  g_assert_no_error (error);

  args = wait_for_file (args_path);
  g_assert_cmpstr (args, ==, expected);

  g_free (args);
  g_free (expected);
  g_free (args_path);
  g_free (dir);
  profile_free (profile);
  g_ptr_array_unref (browsers);
}

static void
set_lock (const gchar *dir,
          const gchar *name,
          const gchar *target)
{
  gchar *lock = g_build_filename (dir, name, NULL);

  g_unlink (lock);
  if (target != NULL)
    g_assert_cmpint (symlink (target, lock), ==, 0);
  g_free (lock);
}

static void
test_in_use (void)
{
  Profile *profile = profile_new ("Lock", "chromium");
  gchar *dir = profile_get_dir (profile);
  gchar *argv[] = { (gchar *) "/bin/sh", (gchar *) "-c", (gchar *) "sleep 30", dir, NULL };
  gchar *target;
  GPid pid;

  g_assert_true (profile_ensure_dir (profile, NULL));
  g_assert_false (browser_profile_in_use (dir));

  /* a process whose command line mentions the folder holds the lock */
  g_assert_true (g_spawn_async (NULL, argv, NULL, G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &pid, NULL));
  target = g_strdup_printf ("myhost-%d", (int) pid);
  set_lock (dir, "SingletonLock", target);
  g_assert_true (browser_profile_in_use (dir));
  g_free (target);
  set_lock (dir, "SingletonLock", NULL);

  target = g_strdup_printf ("127.0.0.1:+%d", (int) pid);
  set_lock (dir, "lock", target);
  g_assert_true (browser_profile_in_use (dir));
  g_free (target);

  kill (pid, SIGKILL);
  g_spawn_close_pid (pid);
  waitpid (pid, NULL, 0);

  /* dead owner: stale lock */
  g_assert_false (browser_profile_in_use (dir));

  /* live pid that is not this profile's browser (reused pid): stale */
  target = g_strdup_printf ("127.0.0.1:+%d", (int) getpid ());
  set_lock (dir, "lock", target);
  g_assert_false (browser_profile_in_use (dir));
  g_free (target);

  /* unknown format: be careful, treat as in use */
  set_lock (dir, "lock", "garbage");
  g_assert_true (browser_profile_in_use (dir));

  g_assert_true (profile_delete_dir (profile, NULL));
  g_free (dir);
  profile_free (profile);
}

static gboolean
remove_tree (const gchar *path)
{
  gchar *argv[] = { (gchar *) "/bin/rm", (gchar *) "-rf", (gchar *) path, NULL };

  return g_spawn_sync (NULL, argv, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL);
}

int
main (int argc,
      char **argv)
{
  gchar *path;
  int result;

  tmp_root = g_dir_make_tmp ("bp-test-XXXXXX", NULL);
  g_assert_nonnull (tmp_root);
  bin_dir = tmp_path ("bin");

  /* XDG dirs are cached by GLib on first use: set them before anything else */
  path = tmp_path ("config");
  g_setenv ("XDG_CONFIG_HOME", path, TRUE);
  g_free (path);
  path = tmp_path ("data");
  g_setenv ("XDG_DATA_HOME", path, TRUE);
  g_setenv ("XDG_DATA_DIRS", path, TRUE);
  g_free (path);
  path = g_strconcat (bin_dir, ":/usr/bin:/bin", NULL);
  g_setenv ("PATH", path, TRUE);
  g_free (path);

  add_fake_browser ("firefox-esr", "firefox-esr", "firefox-esr", TRUE);
  add_fake_browser ("google-chrome-stable", "google-chrome", "google-chrome", TRUE);
  add_fake_browser ("google-chrome-stable", "chrome-pwa-abc", "chrome-pwa-icon", FALSE);
  add_fake_browser ("some-editor", "some-editor", "editor", FALSE);

  g_test_init (&argc, &argv, NULL);
  g_test_add_func ("/profiles/load-missing", test_load_missing);
  g_test_add_func ("/profiles/roundtrip", test_roundtrip);
  g_test_add_func ("/profiles/foreign-groups", test_load_skips_foreign_groups);
  g_test_add_func ("/profiles/broken-file", test_load_broken);
  g_test_add_func ("/profiles/name-taken", test_name_taken);
  g_test_add_func ("/profiles/dirs", test_dirs);
  g_test_add_func ("/browsers/kinds", test_kinds);
  g_test_add_func ("/browsers/argv", test_argv);
  g_test_add_func ("/browsers/detect", test_detect);
  g_test_add_func ("/browsers/launch", test_launch);
  g_test_add_func ("/browsers/in-use", test_in_use);

  result = g_test_run ();

  remove_tree (tmp_root);
  g_free (bin_dir);
  g_free (tmp_root);

  return result;
}
