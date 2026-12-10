#!/system/bin/sh
# Script kiem tra thu am truc tiep tung duong DMIC tren pdx237 qua micprobe + micmixer.sh

BASE_DIR="/data/local/tmp/miccheck"
DIR_SELF="$(dirname "$0")"
MIXER_SH="$DIR_SELF/micmixer.sh"
MICPROBE="$DIR_SELF/micprobe"
BACKUP_BEFORE="$BASE_DIR/mixer_before.txt"
BACKUP_AFTER="$BASE_DIR/mixer_after.txt"
DURATION="${MIC_DURATION:-4}"
RATE="${MIC_RATE:-48000}"
CHANNELS="${MIC_CHANNELS:-2}"
SOURCE="${MIC_SOURCE:-mic}"
DEVICE="${MIC_DEVICE:-builtin}"
BATCH_MODE=0
INDICES="0 1 2 3 4 5"

while [ $# -gt 0 ]; do
    case "$1" in
        --batch)
            BATCH_MODE=1
            shift
            ;;
        --indices)
            INDICES="$2"
            shift 2
            ;;
        *)
            shift
            ;;
    esac
done

mkdir -p "$BASE_DIR"
chmod 755 "$MIXER_SH" "$MICPROBE" 2>/dev/null

if [ ! -x "$MICPROBE" ]; then
    echo "LOI: Khong tim thay $MICPROBE" >&2
    exit 1
fi

echo "=== Khoi tao kiem tra mic pdx237 ==="
"$MIXER_SH" dump "$BACKUP_BEFORE" || exit 1

if ! "$MICPROBE" --probe -t 1 -r "$RATE" -c "$CHANNELS" -s "$SOURCE" -d "$DEVICE"; then
    echo "LOI: micprobe --probe that bai (kiem tra quyen RECORD_AUDIO hoac HAL)" >&2
    "$MIXER_SH" restore "$BACKUP_BEFORE"
    exit 2
fi

cleanup() {
    "$MIXER_SH" restore "$BACKUP_BEFORE" >/dev/null 2>&1
}
trap cleanup EXIT INT TERM

# Lam nong graph 1 giay de tranh pop ban dau
"$MICPROBE" -t 1 -r "$RATE" -c "$CHANNELS" -s "$SOURCE" -d "$DEVICE" -o /dev/null >/dev/null 2>&1

for idx in $INDICES; do
    wav="$BASE_DIR/mic${idx}.wav"
    rm -f "$wav"
    if [ "$BATCH_MODE" -eq 0 ]; then
        echo ""
        echo ">>> Chuan bi test DMIC$idx: hay go nhe / noi gan mic can test roi nhan Enter..."
        read -r _dummy
    else
        echo ">>> Batch capture DMIC$idx (${DURATION}s)..."
    fi
    "$MICPROBE" -t "$DURATION" -r "$RATE" -c "$CHANNELS" -s "$SOURCE" -d "$DEVICE" \
        --after-start "$MIXER_SH apply $idx" -o "$wav" --rms
    rc=$?
    sz=$(wc -c < "$wav" 2>/dev/null || echo 0)
    echo "    DMIC$idx rc=$rc size=${sz}B -> $wav"
done

"$MIXER_SH" restore "$BACKUP_BEFORE"
"$MIXER_SH" dump "$BACKUP_AFTER" >/dev/null

echo ""
echo "=== Kiem tra khoi phuc mixer ==="
if diff -u "$BACKUP_BEFORE" "$BACKUP_AFTER" >/dev/null 2>&1; then
    echo "MIXER_RESTORE=PASS (khong sai lech)"
else
    echo "MIXER_RESTORE=FAIL (co sai lech):"
    diff -u "$BACKUP_BEFORE" "$BACKUP_AFTER"
fi
