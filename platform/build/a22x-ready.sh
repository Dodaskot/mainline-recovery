#!/bin/sh
# SPDX-License-Identifier: MIT
# a22x-ready.sh: after the sign-in, says once whether the phone's mobile side is ready, or what it
# waits for. Runs as the signed-in user, reads only, needs no terminal. Installed by a22x-firstboot.sh.
#   a22x-ready.sh           wait for a result and show it as a notification, if it is news
#   a22x-ready.sh --print   the result now, on standard output
# No number, card identity or address is read; the operator's name is shown on this phone only.
set -u
SYS=${A22X_READY_ROOT:-}
WAIT=${A22X_READY_WAIT:-180}
MM=org.freedesktop.ModemManager1
seen=${XDG_STATE_HOME:-$HOME/.local/state}/a22x-ready
lang=${LC_ALL:-${LC_MESSAGES:-${LANG:-en}}}
say() { # EN|UK|DE
    case "$lang" in uk*) printf '%s' "$2" ;; de*) printf '%s' "$3" ;; *) printf '%s' "$1" ;; esac
}
prop() { busctl --system get-property "$MM" "$1" "$2" "$3" 2>/dev/null | sed 's/^[a-z]* //; s/^"//; s/"$//'; }

# Sets kind (ready, calm, wait, fault) and text.
look() {
    kind=wait text=
    if [ -f "$SYS/etc/a22x/firstboot.conf" ]; then
        text=$(say "The setup is not finished: it goes on when Wi-Fi is there. Connect Wi-Fi and leave the phone on." \
            "Налаштування ще не завершено: воно продовжиться, коли буде Wi-Fi. Підключіть Wi-Fi й не вимикайте телефон." \
            "Die Einrichtung ist noch nicht fertig: Sie geht weiter, sobald WLAN da ist. WLAN verbinden und das Telefon anlassen.")
        kind=fault; return
    fi
    if [ -s "$SYS/var/lib/a22x/modem-missing" ]; then
        text=$(say "Mobile network needs more programs: $(cat "$SYS/var/lib/a22x/modem-missing"). They are installed when Wi-Fi is there; then restart the phone." \
            "Мобільній мережі бракує програм: $(cat "$SYS/var/lib/a22x/modem-missing"). Вони встановляться, коли буде Wi-Fi; потім перезапустіть телефон." \
            "Für das Mobilnetz fehlen Programme: $(cat "$SYS/var/lib/a22x/modem-missing"). Sie werden mit WLAN installiert; danach das Telefon neu starten.")
        kind=fault; return
    fi
    if [ ! -e "$SYS/run/a22x/native-r/runtime.json" ]; then
        text=$(say "This BOOT has no modem driver. In Mainline Recovery: Settings, Updates, BOOT." \
            "У цьому BOOT немає драйвера модема. У Mainline Recovery: Налаштування, Оновлення, BOOT." \
            "Dieses BOOT enthält keinen Modemtreiber. In Mainline Recovery: Einstellungen, Updates, BOOT.")
        kind=fault; return
    fi
    if systemctl is-failed --quiet a22x-modemd.service 2>/dev/null || systemctl is-failed --quiet a22x-select.service 2>/dev/null; then
        text=$(say "The modem service did not start. Restart the phone; if it stays so, please report it." \
            "Служба модема не запустилася. Перезапустіть телефон; якщо не допоможе, повідомте про це." \
            "Der Modemdienst ist nicht gestartet. Telefon neu starten; bleibt es so, bitte melden.")
        kind=fault; return
    fi
    cards= ready= locked= other=
    for n in 0 1; do
        path=/org/freedesktop/ModemManager1/Modem/$n slot=$((n + 1))
        sim=$(prop "$path" $MM.Modem Sim)
        case "$sim" in ''|/) continue ;; esac
        cards="$cards $slot"
        unlock=$(prop "$path" $MM.Modem UnlockRequired)
        state=$(prop "$path" $MM.Modem.Modem3gpp RegistrationState)
        name=$(prop "$path" $MM.Modem.Modem3gpp OperatorName | tr -d '\\"' | cut -c1-24)
        case "$unlock" in
        0|1|'') case "$state" in 1|5) ready="$ready, SIM $slot ${name:-}" ;; 3) other="$other $slot" ;; esac ;;
        *) locked="$locked $slot" ;;
        esac
    done
    if [ -z "$cards" ]; then
        text=$(say "No SIM card. Wi-Fi works without one; insert a SIM card with the phone switched off." \
            "Немає SIM-картки. Wi-Fi працює і без неї; картку вставляйте у вимкнений телефон." \
            "Keine SIM-Karte. WLAN geht auch ohne; eine SIM-Karte bei ausgeschaltetem Telefon einlegen.")
        kind=calm; return
    fi
    if [ -n "$locked" ]; then
        text=$(say "SIM$locked is locked: enter its PIN in Settings, Mobile Network." \
            "SIM$locked заблоковано: введіть PIN у Налаштуваннях, «Мобільна мережа»." \
            "SIM$locked ist gesperrt: PIN in den Einstellungen unter Mobilfunk eingeben.")
        kind=calm; return
    fi
    # Every card in the phone is on a network.
    if [ "$(printf '%s' "$ready" | tr -cd , | wc -c)" -eq "$(printf '%s' "$cards" | wc -w)" ]; then
        text=$(say "Mobile network is ready: ${ready#, }." "Мобільна мережа готова: ${ready#, }." "Das Mobilnetz ist bereit: ${ready#, }.")
        kind=ready; return
    fi
    if [ -n "$other" ]; then
        text=$(say "The network refused SIM$other." "Мережа відхилила SIM$other." "Das Netz hat SIM$other abgelehnt.")
    else
        text=$(say "Still looking for a mobile network." "Пошук мобільної мережі ще триває." "Es wird noch ein Mobilfunknetz gesucht.")
    fi
}

look
if [ "${1:-}" != --print ]; then
    waited=0
    while [ "$kind" != ready ] && [ $waited -lt "$WAIT" ]; do
        sleep 5; waited=$((waited + 5)); look
    done
fi
programs=
result=$SYS/var/lib/a22x-phone-ui/result
if [ -s "$result" ] && { [ -e "$SYS/var/lib/a22x-phone-ui/pending" ] || [ -e "$SYS/var/lib/a22x-phone-ui/repair" ] || [ ! -e "$SYS/var/lib/a22x-phone-ui/installed" ]; }; then
    programs=$(cat "$result")
fi
[ "${1:-}" != --print ] || { printf '%s: %s\n' "$kind" "$text"; [ -z "$programs" ] || printf 'programs: %s\n' "$programs"; exit 0; }
[ -z "$programs" ] || text="$text
$programs"
[ "$(cat "$seen" 2>/dev/null)" != "$text" ] || exit 0
title=$(say "Galaxy A22 5G" "Galaxy A22 5G" "Galaxy A22 5G")
gdbus call --session --dest org.freedesktop.Notifications --object-path /org/freedesktop/Notifications \
    --method org.freedesktop.Notifications.Notify "A22x" 0 network-cellular-symbolic "$title" "$text" '[]' '{}' 15000 >/dev/null 2>&1 || exit 1
mkdir -p "${seen%/*}" && printf '%s\n' "$text" > "$seen"
