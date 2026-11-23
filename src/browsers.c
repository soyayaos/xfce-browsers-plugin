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

#define _GNU_SOURCE /* memmem */

#include "browsers.h"

#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

static const BrowserKind kinds[] = {
  { "firefox", "Firefox", "firefox", BROWSER_FAMILY_FIREFOX, { "firefox", "firefox-bin", NULL } },
  { "firefox-esr", "Firefox ESR", "firefox-esr", BROWSER_FAMILY_FIREFOX, { "firefox-esr", NULL } },
  { "firefox-developer-edition", "Firefox Developer Edition", "firefox-developer-edition", BROWSER_FAMILY_FIREFOX, { "firefox-developer-edition", "firefox-devedition", NULL } },
  { "firefox-nightly", "Firefox Nightly", "firefox-nightly", BROWSER_FAMILY_FIREFOX, { "firefox-nightly", NULL } },
  { "librewolf", "LibreWolf", "librewolf", BROWSER_FAMILY_FIREFOX, { "librewolf", NULL } },
  { "waterfox", "Waterfox", "waterfox", BROWSER_FAMILY_FIREFOX, { "waterfox", NULL } },
  { "floorp", "Floorp", "floorp", BROWSER_FAMILY_FIREFOX, { "floorp", NULL } },
  { "zen-browser", "Zen Browser", "zen-browser", BROWSER_FAMILY_FIREFOX, { "zen-browser", "zen", NULL } },
  { "google-chrome", "Google Chrome", "google-chrome", BROWSER_FAMILY_CHROMIUM, { "google-chrome-stable", "google-chrome", NULL } },
  { "google-chrome-beta", "Google Chrome Beta", "google-chrome-beta", BROWSER_FAMILY_CHROMIUM, { "google-chrome-beta", NULL } },
  { "google-chrome-unstable", "Google Chrome Dev", "google-chrome-unstable", BROWSER_FAMILY_CHROMIUM, { "google-chrome-unstable", NULL } },
  { "chromium", "Chromium", "chromium", BROWSER_FAMILY_CHROMIUM, { "chromium", "chromium-browser", NULL } },
  { "brave-browser", "Brave", "brave-browser", BROWSER_FAMILY_CHROMIUM, { "brave-browser-stable", "brave-browser", "brave", NULL } },
  { "microsoft-edge", "Microsoft Edge", "microsoft-edge", BROWSER_FAMILY_CHROMIUM, { "microsoft-edge-stable", "microsoft-edge", NULL } },
  { "vivaldi", "Vivaldi", "vivaldi", BROWSER_FAMILY_CHROMIUM, { "vivaldi-stable", "vivaldi", NULL } },
  { "opera", "Opera", "opera", BROWSER_FAMILY_CHROMIUM, { "opera", NULL } },
  { "yandex-browser", "Yandex Browser", "yandex-browser", BROWSER_FAMILY_CHROMIUM, { "yandex-browser-stable", "yandex-browser", NULL } },
};

const BrowserKind *
browser_kind_lookup (const gchar *id)
{
  if (id == NULL)
    return NULL;

  for (gsize i = 0; i < G_N_ELEMENTS (kinds); i++)
    if (strcmp (kinds[i].id, id) == 0)
      return &kinds[i];

  return NULL;
}

const BrowserKind *
browser_kind_for_executable (const gchar *executable)
{
  const BrowserKind *found = NULL;
  gchar *base;

  if (executable == NULL)
    return NULL;

  base = g_path_get_basename (executable);
  for (gsize i = 0; i < G_N_ELEMENTS (kinds) && found == NULL; i++)
    for (gsize j = 0; kinds[i].executables[j] != NULL; j++)
      if (strcmp (kinds[i].executables[j], base) == 0)
        {
          found = &kinds[i];
          break;
        }

  g_free (base);
  return found;
}

static GIcon *
kind_themed_icon (const BrowserKind *kind)
{
  const gchar *names[] = { kind != NULL ? kind->icon_name : "web-browser", "web-browser", NULL };

  return g_themed_icon_new_from_names ((gchar **) names, -1);
}

static void
browser_free (Browser *browser)
{
  g_free (browser->executable);
  g_clear_object (&browser->icon);
  g_free (browser);
}

const Browser *
browsers_find (GPtrArray *browsers,
               const gchar *id)
{
  if (browsers == NULL || id == NULL)
    return NULL;

  for (guint i = 0; i < browsers->len; i++)
    {
      const Browser *browser = g_ptr_array_index (browsers, i);
      if (strcmp (browser->kind->id, id) == 0)
        return browser;
    }

  return NULL;
}

/* Adds browsers found among desktop entries. Each browser is taken from the
 * first entry that runs it; take_icon is FALSE for the fallback pass because
 * web apps (Chrome PWAs) run the browser binary under their own icon. */
static void
browsers_add_from_apps (GPtrArray *browsers,
                        GList *apps,
                        gboolean take_icon)
{
  for (GList *l = apps; l != NULL; l = l->next)
    {
      GAppInfo *app = l->data;
      const BrowserKind *kind = browser_kind_for_executable (g_app_info_get_executable (app));
      GIcon *icon;
      Browser *browser;
      gchar *path;

      if (kind == NULL || browsers_find (browsers, kind->id) != NULL)
        continue;

      /* returns absolute paths as is when they are executable */
      path = g_find_program_in_path (g_app_info_get_executable (app));
      if (path == NULL)
        continue;

      browser = g_new0 (Browser, 1);
      browser->kind = kind;
      browser->executable = path;
      icon = take_icon ? g_app_info_get_icon (app) : NULL;
      browser->icon = icon != NULL ? g_object_ref (icon) : kind_themed_icon (kind);
      g_ptr_array_add (browsers, browser);
    }
}

static gint
browser_compare (gconstpointer a,
                 gconstpointer b)
{
  const Browser *ba = *(const Browser *const *) a;
  const Browser *bb = *(const Browser *const *) b;

  return (gint) (ba->kind - kinds) - (gint) (bb->kind - kinds);
}

/* Detection goes through desktop entries rather than $PATH: Debian's
 * /usr/bin/firefox is a wrapper around firefox-esr, and a $PATH scan would
 * list the same browser twice. */
GPtrArray *
browsers_detect (void)
{
  GPtrArray *browsers = g_ptr_array_new_with_free_func ((GDestroyNotify) browser_free);
  GList *apps;

  apps = g_app_info_get_all_for_type ("x-scheme-handler/http");
  browsers_add_from_apps (browsers, apps, TRUE);
  g_list_free_full (apps, g_object_unref);

  apps = g_app_info_get_all ();
  browsers_add_from_apps (browsers, apps, FALSE);
  g_list_free_full (apps, g_object_unref);

  g_ptr_array_sort (browsers, browser_compare);
  return browsers;
}

GIcon *
browsers_get_icon (GPtrArray *browsers,
                   const gchar *id)
{
  const Browser *browser = browsers_find (browsers, id);

  if (browser != NULL)
    return g_object_ref (browser->icon);

  return kind_themed_icon (browser_kind_lookup (id));
}

const gchar *
browsers_get_name (const gchar *id)
{
  const BrowserKind *kind = browser_kind_lookup (id);

  if (kind != NULL)
    return kind->name;

  return id != NULL ? id : "";
}

gchar **
browser_build_argv (const Browser *browser,
                    const gchar *profile_dir)
{
  gchar **argv = g_new0 (gchar *, 4);

  argv[0] = g_strdup (browser->executable);
  if (browser->kind->family == BROWSER_FAMILY_FIREFOX)
    {
      /* Firefox 67+ keeps one remote instance per profile: a second call
       * opens a new window there, other profiles stay independent. */
      argv[1] = g_strdup ("--profile");
      argv[2] = g_strdup (profile_dir);
    }
  else
    {
      argv[1] = g_strconcat ("--user-data-dir=", profile_dir, NULL);
    }

  return argv;
}

static void
browser_child_setup (gpointer data)
{
  /* leave the panel's session so the browser outlives panel restarts */
  setsid ();
}

gboolean
browser_launch (const Browser *browser,
                const gchar *profile_dir,
                GError **error)
{
  gchar **argv = browser_build_argv (browser, profile_dir);
  gboolean ok;

  ok = g_spawn_async (g_get_home_dir (), argv, NULL,
                      G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      browser_child_setup, NULL, NULL, error);
  g_strfreev (argv);

  return ok;
}

/* The lock is a symlink whose target ends with the owner's pid:
 * Firefox "lock" -> "127.0.1.1:+12345", Chromium "SingletonLock" -> "host-12345". */
static gboolean
lock_is_alive (const gchar *lock_path,
               const gchar *profile_dir)
{
  gchar *target = g_file_read_link (lock_path, NULL);
  gchar *cmdline_path, *cmdline = NULL;
  const gchar *digits;
  gsize length = 0;
  gboolean alive;
  long pid;

  if (target == NULL)
    return FALSE;

  digits = target + strlen (target);
  while (digits > target && g_ascii_isdigit (digits[-1]))
    digits--;
  pid = *digits != '\0' ? strtol (digits, NULL, 10) : 0;
  g_free (target);

  /* unknown lock format: assume the profile is in use */
  if (pid <= 0)
    return TRUE;

  if (kill ((pid_t) pid, 0) != 0 && errno != EPERM)
    return FALSE;

  /* the pid may have been reused after a crash: check what runs under it */
  cmdline_path = g_strdup_printf ("/proc/%ld/cmdline", pid);
  alive = TRUE;
  if (g_file_get_contents (cmdline_path, &cmdline, &length, NULL))
    {
      alive = memmem (cmdline, length, profile_dir, strlen (profile_dir)) != NULL;
      g_free (cmdline);
    }
  g_free (cmdline_path);

  return alive;
}

gboolean
browser_profile_in_use (const gchar *profile_dir)
{
  static const gchar *lock_names[] = { "lock", "SingletonLock" };

  for (gsize i = 0; i < G_N_ELEMENTS (lock_names); i++)
    {
      gchar *lock_path = g_build_filename (profile_dir, lock_names[i], NULL);
      gboolean alive = lock_is_alive (lock_path, profile_dir);

      g_free (lock_path);
      if (alive)
        return TRUE;
    }

  return FALSE;
}
