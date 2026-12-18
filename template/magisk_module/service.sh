#!/system/bin/sh
MODDIR=${0%/*}
DATA_DIR=/data/adb/zygisk-il2cppdumper
LOG_DIR="$DATA_DIR/logs"
mkdir -p "$LOG_DIR" || exit 0
chmod 700 "$DATA_DIR" "$LOG_DIR" 2>/dev/null
# logcat's own rotation keeps the persistent history bounded across reboots.
if command -v logcat >/dev/null 2>&1; then
    logcat -b all -v json -r 2048 -n 5 -f "$LOG_DIR/module.jsonl" -s Zygisk-Il2CppDumper:V
fi
