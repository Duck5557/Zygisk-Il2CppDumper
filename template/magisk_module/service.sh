#!/system/bin/sh
MODDIR=${0%/*}
DATA_DIR=/data/adb/zygisk-il2cppdumper
LOG_DIR="$DATA_DIR/logs"
LOG_FILE="$LOG_DIR/module.jsonl"
PID_FILE="$DATA_DIR/logcat.pid"

mkdir -p "$LOG_DIR" || exit 0
chmod 700 "$DATA_DIR" "$LOG_DIR" 2>/dev/null

# Avoid spawning duplicate collectors after repeated service invocations.
if [ -f "$PID_FILE" ]; then
    OLD_PID="$(cat "$PID_FILE" 2>/dev/null)"
    case "$OLD_PID" in
        ''|*[!0-9]*) OLD_PID="" ;;
    esac
    if [ -n "$OLD_PID" ] && kill -0 "$OLD_PID" 2>/dev/null; then
        exit 0
    fi
    rm -f "$PID_FILE"
fi

if ! command -v logcat >/dev/null 2>&1; then
    exit 0
fi

# Android logcat emits one JSON record per line; built-in rotation bounds disk use.
# Run asynchronously so the module service hook never waits for the collector.
logcat -b all -v json -r 2048 -n 5 -f "$LOG_FILE" -s Zygisk-Il2CppDumper:V </dev/null >/dev/null 2>&1 &
LOGGER_PID=$!
case "$LOGGER_PID" in
    ''|*[!0-9]*) exit 0 ;;
esac
printf '%s\n' "$LOGGER_PID" > "$PID_FILE"
chmod 600 "$PID_FILE" 2>/dev/null
exit 0
