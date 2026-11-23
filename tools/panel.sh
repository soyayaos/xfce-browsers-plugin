#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Soya Yaos <hi@soyayaos.com>
#
# Puts the plugin on the running Xfce panel or takes it off.
#
#   panel.sh deploy <plugin-name> <module-path>
#       on a panel already: restart only the plugin process, so the panel
#       loads the freshly installed module; otherwise add the plugin right
#       after the system tray (or at the end of the first panel) and restart
#       the panel
#   panel.sh remove <plugin-name>
#       take every instance of the plugin off all panels
#
# The panel restarts an external plugin without asking when its wrapper
# process dies from SIGUSR1 (xfce4-panel panel/panel-plugin-external.c).

set -eu

command=${1:?command}
name=${2:?plugin name}
module=${3:-}
channel=xfce4-panel

log() {
  printf 'panel: %s\n' "$*"
}

# unique D-Bus name of the running panel, empty when there is none
panel_owner() {
  gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
    --method org.freedesktop.DBus.GetNameOwner org.xfce.Panel 2>/dev/null |
    sed -n "s/^('\(.*\)',)\$/\1/p"
}

panel_running() {
  [ -n "$(panel_owner)" ]
}

wait_for_new_panel() {
  before=$1
  i=0
  while [ $i -lt 25 ]; do
    now=$(panel_owner)
    if [ -n "$now" ] && [ "$now" != "$before" ]; then
      return 0
    fi
    sleep 0.2
    i=$((i + 1))
  done
  return 1
}

restart_panel() {
  before=$(panel_owner)
  xfce4-panel -r
  if wait_for_new_panel "$before"; then
    return 0
  fi
  # Without xfce4-session the panel respawns itself before its old instance
  # leaves D-Bus, and the new one quits with "already a running instance".
  log "the panel did not come back after the restart, starting it"
  setsid -f xfce4-panel >/dev/null 2>&1 </dev/null
  wait_for_new_panel "$before"
}

# items of an array property, one per line
array_items() {
  xfconf-query -c "$channel" -p "$1" 2>/dev/null | tail -n +3
}

set_int_array() {
  property=$1
  shift
  if [ $# -eq 0 ]; then
    xfconf-query -c "$channel" -p "$property" -r
    return
  fi
  args=
  for item in "$@"; do
    args="$args -t int -s $item"
  done
  # shellcheck disable=SC2086 # items are plain integers
  xfconf-query -c "$channel" -p "$property" --force-array $args
}

# ids of the instances of this plugin
plugin_ids() {
  xfconf-query -c "$channel" -lv 2>/dev/null |
    awk -v name="$name" '$1 ~ /^\/plugins\/plugin-[0-9]+$/ && $2 == name { sub(/^\/plugins\/plugin-/, "", $1); print $1 }'
}

# "<panel> <plugin id>" for instances of this plugin placed on a panel
placed_instances() {
  ids=$(plugin_ids)
  [ -n "$ids" ] || return 0
  for panel in $(array_items /panels); do
    for id in $(array_items "/panels/panel-$panel/plugin-ids"); do
      if printf '%s\n' "$ids" | grep -qx "$id"; then
        printf '%s %s\n' "$panel" "$id"
      fi
    done
  done
}

wrapper_pids() {
  pattern=$(printf '%s' "$module" | sed 's/[][\.*^$+?(){}|]/\\&/g')
  pgrep -u "$(id -u)" -f "^[^ ]*/wrapper-2\\.0 $pattern " || true
}

wait_for_wrappers() {
  old=$1
  i=0
  while [ $i -lt 50 ]; do
    new=$(wrapper_pids)
    if [ -n "$new" ] && [ "$new" != "$old" ]; then
      log "running, pid $(printf '%s' "$new" | tr '\n' ' ')"
      return 0
    fi
    sleep 0.2
    i=$((i + 1))
  done
  log "the plugin did not start; see ~/.xsession-errors or run: PANEL_DEBUG=1 xfce4-panel -r"
  return 1
}

next_plugin_id() {
  {
    xfconf-query -c "$channel" -l | sed -n 's|^/plugins/plugin-\([0-9][0-9]*\).*|\1|p'
    for panel in $(array_items /panels); do
      array_items "/panels/panel-$panel/plugin-ids"
    done
  } | sort -n | tail -n 1 | awk '{ print $1 + 1 } END { if (NR == 0) print 1 }'
}

add_to_panel() {
  systray_ids=$(xfconf-query -c "$channel" -lv |
    awk '$1 ~ /^\/plugins\/plugin-[0-9]+$/ && $2 == "systray" { sub(/^\/plugins\/plugin-/, "", $1); print $1 }')
  target=
  after=
  for panel in $(array_items /panels); do
    for id in $(array_items "/panels/panel-$panel/plugin-ids"); do
      if [ -n "$systray_ids" ] && printf '%s\n' "$systray_ids" | grep -qx "$id"; then
        target=$panel
        after=$id
        break 2
      fi
    done
  done
  if [ -z "$target" ]; then
    target=$(array_items /panels | head -n 1)
  fi
  if [ -z "$target" ]; then
    log "no panels configured, add the plugin by hand"
    return 1
  fi

  new_id=$(next_plugin_id)
  items=
  for id in $(array_items "/panels/panel-$target/plugin-ids"); do
    items="$items $id"
    if [ "$id" = "$after" ]; then
      items="$items $new_id"
    fi
  done
  if [ -z "$after" ]; then
    items="$items $new_id"
  fi

  xfconf-query -c "$channel" -p "/plugins/plugin-$new_id" -n -t string -s "$name"
  # shellcheck disable=SC2086 # items are plain integers
  set_int_array "/panels/panel-$target/plugin-ids" $items

  if [ -n "$after" ]; then
    log "added to panel $target after the system tray (plugin-$new_id)"
  else
    log "added to the end of panel $target (plugin-$new_id)"
  fi
}

deploy() {
  [ -n "$module" ] || { log "module path is required"; exit 2; }
  if ! panel_running; then
    log "xfce4-panel is not running in this session; the files are installed"
    return 0
  fi

  if [ -z "$(placed_instances)" ]; then
    add_to_panel
    old=$(wrapper_pids)
    restart_panel
    wait_for_wrappers "$old"
    return
  fi

  old=$(wrapper_pids)
  if [ -n "$old" ]; then
    log "restarting the plugin with the new version"
    # shellcheck disable=SC2086 # pids
    kill -USR1 $old
  else
    log "the plugin is on the panel but not running: restarting the panel"
    restart_panel
  fi
  wait_for_wrappers "$old"
}

remove() {
  if ! command -v xfconf-query >/dev/null 2>&1; then
    return 0
  fi
  ids=$(plugin_ids)
  [ -n "$ids" ] || return 0

  for panel in $(array_items /panels); do
    current=$(array_items "/panels/panel-$panel/plugin-ids")
    kept=$(printf '%s\n' "$current" | grep -vxF "$ids" || true)
    if [ "$kept" != "$current" ]; then
      # shellcheck disable=SC2086 # items are plain integers
      set_int_array "/panels/panel-$panel/plugin-ids" $kept
      log "removed from panel $panel"
    fi
  done
  for id in $ids; do
    xfconf-query -c "$channel" -p "/plugins/plugin-$id" -r -R
  done

  if panel_running; then
    restart_panel
  fi
}

# root (sudo make install/uninstall) has no panel of its own to change
if [ "$(id -u)" -eq 0 ]; then
  exit 0
fi

case $command in
  deploy) deploy ;;
  remove) remove ;;
  *)
    log "unknown command: $command"
    exit 2
    ;;
esac
