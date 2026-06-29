#!/bin/sh
# 5 saatlik kayan limit penceresini izler.
# Ilk mesajda baslangic epoch'unu yazar; pencere doldukca (>=5sa) yenisini baslatir.
# Pencere icindeki sonraki mesajlar baslangici DEGISTIRMEZ.
F="$HOME/.claude/claude_5h_window"
now=$(date +%s)
if [ -f "$F" ]; then
  start=$(cat "$F" 2>/dev/null)
  case "$start" in
    ''|*[!0-9]*) start=$now; echo "$now" > "$F" ;;          # bozuk -> sifirla
    *) [ $((now - start)) -ge 18000 ] && { start=$now; echo "$now" > "$F"; } ;;
  esac
else
  echo "$now" > "$F"
fi
