#!/system/bin/sh
# Shared structured logger. One JSON object is appended per event.
IL2CPP_LOG_DIR=/data/adb/zygisk-il2cppdumper/logs
IL2CPP_EVENT_LOG="$IL2CPP_LOG_DIR/events.jsonl"

il2cpp_json_escape() {
    printf '%s' "$1" | sed 's/\\/\\\\/g; s/"/\\"/g; s/	/\\t/g; s/\r/\\r/g; s/\n/\\n/g'
}

il2cpp_log() {
    LEVEL="$1"
    COMPONENT="$2"
    PACKAGE="${3:-}"
    MESSAGE="${4:-}"
    case "$LEVEL" in DEBUG|INFO|WARN|ERROR) ;; *) LEVEL=INFO ;; esac
    case "$COMPONENT" in *[!A-Za-z0-9_.-]*|'') COMPONENT=cli ;; esac
    mkdir -p "$IL2CPP_LOG_DIR" 2>/dev/null || return 0
    chmod 700 /data/adb/zygisk-il2cppdumper "$IL2CPP_LOG_DIR" 2>/dev/null
    TS="$(date '+%Y-%m-%dT%H:%M:%S%z' 2>/dev/null)"
    [ -n "$TS" ] || TS=unknown
    TS="$(il2cpp_json_escape "$TS")"
    LEVEL="$(il2cpp_json_escape "$LEVEL")"
    COMPONENT="$(il2cpp_json_escape "$COMPONENT")"
    PACKAGE="$(il2cpp_json_escape "$PACKAGE")"
    MESSAGE="$(il2cpp_json_escape "$MESSAGE")"
    PID_VALUE="$$"
    printf '{"timestamp":"%s","level":"%s","source":"cli","component":"%s","package":"%s","pid":%s,"tid":null,"message":"%s"}\n' \
        "$TS" "$LEVEL" "$COMPONENT" "$PACKAGE" "$PID_VALUE" "$MESSAGE" >> "$IL2CPP_EVENT_LOG"
    chmod 600 "$IL2CPP_EVENT_LOG" 2>/dev/null
}
