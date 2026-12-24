#!/bin/bash
# pkg-config mínimo por si la Mac no lo tiene: sólo lee los .pc de esta compilación.
D="$PKG_CONFIG_LIBDIR"; M=; L=(); for a in "$@"; do case "$a" in --version) echo 0.29; exit;; --exists|--cflags|--libs|--modversion) M="$M $a";; --variable=*|--static|--print-errors|--short-errors|--silence-errors) ;; '>='|'='|'>'|'<'|'<='|[0-9]*) ;; *) for w in $a; do case $w in '>='|'='|'>'|[0-9]*) ;; *) L+=("$w");; esac; done;; esac; done
val() { sed -n "s/^$2:[ ]*//p" "$D/$1.pc"; }
vars() { local s; s=$(cat); while read -r l; do k=${l%%=*}; v=${l#*=}; s=${s//\$\{$k\}/$v}; done < <(grep -E '^[a-z_]+=' "$D/$1.pc" | tail -r 2>/dev/null || grep -E '^[a-z_]+=' "$D/$1.pc" | tac); echo "$s"; }
walk() { [ -f "$D/$1.pc" ] || exit 1; O="$O $1"; for r in $(val "$1" Requires); do walk "$r"; done; }
O=; for l in "${L[@]}"; do walk "$l"; done; R=
for l in $O; do case "$M" in *--modversion*) val "$l" Version; exit;; esac; [[ $M = *--cflags* ]] && R="$R $(val "$l" Cflags | vars "$l")"; [[ $M = *--libs* ]] && R="$R $(val "$l" Libs | vars "$l") $(val "$l" Libs.private | vars "$l")"; done; [ -n "$R" ] && echo $R; exit 0
