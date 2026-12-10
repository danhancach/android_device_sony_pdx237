#!/system/bin/sh
# Cong cu can thiep truc tiep mixer mic cho pdx237 (card 0)
# Comment trong code dung tieng Viet khong dau theo quy chuan workspace.

CARD=0
STATE_FILE="${MIC_STATE_FILE:-/data/local/tmp/miccheck/mixer_backup.txt}"

# Danh sach control ma apply co the thay doi (chi backup/restore nhom nay de an toan)
MIC_CTLS="
TX_AIF1_CAP Mixer DEC0
TX_AIF1_CAP Mixer DEC1
TX_AIF1_CAP Mixer DEC2
TX_AIF1_CAP Mixer DEC3
TX_AIF1_CAP Mixer DEC4
TX_AIF1_CAP Mixer DEC5
TX_AIF1_CAP Mixer DEC6
TX_AIF1_CAP Mixer DEC7
TX DEC0 MUX
TX DEC1 MUX
TX DEC2 MUX
TX DEC3 MUX
TX DEC4 MUX
TX DEC5 MUX
TX DEC6 MUX
TX DEC7 MUX
TX DMIC MUX0
TX DMIC MUX1
TX DMIC MUX2
TX DMIC MUX3
TX DMIC MUX4
TX DMIC MUX5
TX DMIC MUX6
TX DMIC MUX7
TX_DEC0 Volume
TX_DEC1 Volume
TX_DEC2 Volume
TX_DEC3 Volume
TX_DEC4 Volume
TX_DEC5 Volume
TX_DEC6 Volume
TX_DEC7 Volume
"

read_ctl_val() {
    ctl="$1"
    # tinymix -D 0 "<ctl>" tra ve dang: <ctl>: <val> (hoac nhieu dong enum co >)
    raw=$(tinymix -D "$CARD" "$ctl" 2>/dev/null)
    if [ -z "$raw" ]; then
        return 1
    fi
    # Neu la enum nhieu muc co dau ">", lay dung token sau ">"; nguoc lai lay sau dau ":"
    sel=$(printf '%s\n' "$raw" | sed -n 's/.*>\([^[:space:],]*\).*/\1/p' | head -n 1)
    if [ -n "$sel" ]; then
        printf '%s' "$sel"
        return 0
    fi
    val=$(printf '%s\n' "$raw" | head -n 1 | sed 's/^[^:]*:[[:space:]]*//;s/[[:space:]]*(range.*$//;s/[[:space:]]*$//')
    printf '%s' "$val"
}

cmd_dump() {
    out="${1:-$STATE_FILE}"
    mkdir -p "$(dirname "$out")"
    : > "$out"
    printf '%s\n' "$MIC_CTLS" | while IFS= read -r ctl; do
        [ -z "$ctl" ] && continue
        val=$(read_ctl_val "$ctl")
        if [ -n "$val" ]; then
            printf '%s|%s\n' "$ctl" "$val" >> "$out"
        fi
    done
    echo "Da luu trang thai mixer ($(wc -l < "$out") control) -> $out"
}

cmd_restore() {
    src="${1:-$STATE_FILE}"
    if [ ! -f "$src" ]; then
        echo "Khong tim thay file backup: $src" >&2
        return 1
    fi
    while IFS='|' read -r ctl val; do
        [ -z "$ctl" ] && continue
        tinymix -D "$CARD" "$ctl" "$val" >/dev/null 2>&1
    done < "$src"
    echo "Da khoi phuc mixer tu $src"
}

reset_all_dec() {
    i=0
    while [ "$i" -le 7 ]; do
        tinymix -D "$CARD" "TX_AIF1_CAP Mixer DEC$i" 0 >/dev/null 2>&1
        tinymix -D "$CARD" "TX DMIC MUX$i" ZERO >/dev/null 2>&1
        i=$((i + 1))
    done
}

cmd_apply() {
    idx="$1"
    case "$idx" in
        0|1|2|3|4|5|6|7)
            dec=2
            dmic="DMIC$idx"
            ;;
        *)
            echo "Chi so mic khong hop le: $idx (ho tro 0..7)" >&2
            return 1
            ;;
    esac

    reset_all_dec
    tinymix -D "$CARD" "TX DEC$dec MUX" MSM_DMIC >/dev/null 2>&1
    tinymix -D "$CARD" "TX DMIC MUX$dec" "$dmic" >/dev/null 2>&1
    tinymix -D "$CARD" "TX_DEC$dec Volume" 84 >/dev/null 2>&1
    tinymix -D "$CARD" "TX_AIF1_CAP Mixer DEC$dec" 1 >/dev/null 2>&1
    echo "Da ap dung profile mic idx=$idx ($dmic -> DEC$dec -> TX_AIF1_CAP)"
}

case "$1" in
    dump)
        cmd_dump "$2"
        ;;
    restore)
        cmd_restore "$2"
        ;;
    apply)
        cmd_apply "$2"
        ;;
    *)
        echo "Cach dung: $0 {dump [file]|restore [file]|apply <0..7>}" >&2
        exit 1
        ;;
esac
