#!/system/bin/sh
# Shared JSONL event logger with bounded retention.
IL2CPP_LOG_DIR=/data/adb/zygisk-il2cppdumper/logs
IL2CPP_EVENT_LOG="$IL2CPP_LOG_DIR/events.jsonl"
IL2CPP_LOG_MAX_BYTES=1048576
IL2CPP_LOG_ROTATIONS=3
IL2CPP_LOCK_DIR="$IL2CPP_LOG_DIR/.events.lock"
il2cpp_json_escape() { printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g; s/	/\\t/g; s/\r/\\r/g'; }
il2cpp_log_unlock() { rmdir "$IL2CPP_LOCK_DIR" 2>/dev/null; }
il2cpp_log_rotate() {
 [ -f "$IL2CPP_EVENT_LOG" ] || return 0
 size=$(wc -c < "$IL2CPP_EVENT_LOG" 2>/dev/null); case "$size" in ''|*[!0-9]*) return 0;; esac
 [ "$size" -lt "$IL2CPP_LOG_MAX_BYTES" ] && return 0
 rm -f "$IL2CPP_EVENT_LOG.$IL2CPP_LOG_ROTATIONS"
 n=$((IL2CPP_LOG_ROTATIONS - 1))
 while [ "$n" -ge 1 ]; do [ ! -f "$IL2CPP_EVENT_LOG.$n" ] || mv -f "$IL2CPP_EVENT_LOG.$n" "$IL2CPP_EVENT_LOG.$((n + 1))"; n=$((n - 1)); done
 mv -f "$IL2CPP_EVENT_LOG" "$IL2CPP_EVENT_LOG.1"
}
il2cpp_log() {
 LEVEL="$1"; COMPONENT="$2"; PACKAGE="${3:-}"; MESSAGE="${4:-}"
 case "$LEVEL" in DEBUG|INFO|WARN|ERROR) ;; *) LEVEL=INFO;; esac
 case "$COMPONENT" in *[!A-Za-z0-9_.-]*|'') COMPONENT=cli;; esac
 mkdir -p "$IL2CPP_LOG_DIR" 2>/dev/null || return 0
 chmod 700 /data/adb/zygisk-il2cppdumper "$IL2CPP_LOG_DIR" 2>/dev/null
 tries=0
 while ! mkdir "$IL2CPP_LOCK_DIR" 2>/dev/null; do tries=$((tries + 1)); [ "$tries" -ge 20 ] && return 0; sleep 1; done
 trap 'il2cpp_log_unlock' EXIT HUP INT TERM
 il2cpp_log_rotate
 TS=$(date '+%Y-%m-%dT%H:%M:%S%z' 2>/dev/null); [ -n "$TS" ] || TS=unknown
 TS=$(il2cpp_json_escape "$TS"); LEVEL=$(il2cpp_json_escape "$LEVEL"); COMPONENT=$(il2cpp_json_escape "$COMPONENT")
 PACKAGE=$(il2cpp_json_escape "$PACKAGE"); MESSAGE=$(il2cpp_json_escape "$MESSAGE")
 printf '{"timestamp":"%s","level":"%s","source":"cli","component":"%s","package":"%s","pid":%s,"tid":null,"message":"%s"}\n' "$TS" "$LEVEL" "$COMPONENT" "$PACKAGE" "$$" "$MESSAGE" >> "$IL2CPP_EVENT_LOG"
 chmod 600 "$IL2CPP_EVENT_LOG" 2>/dev/null
 il2cpp_log_unlock; trap - EXIT HUP INT TERM
}
