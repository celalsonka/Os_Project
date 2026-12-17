#!/bin/sh
# Stop hook: if there are commits that the development log has not caught up with,
# ask Claude (once per turn) to update the log and its memory before stopping.
cd "$CLAUDE_PROJECT_DIR" 2>/dev/null || exit 0
input=$(cat)
# Already reminded in this turn: let Claude stop (avoids an endless loop).
echo "$input" | grep -q '"stop_hook_active": *true' && exit 0

LOG=Os_docs/os-gecis-paketi/docs/10-gelistirme-gunlugu.md
last=$(git log -1 --format=%H -- "$LOG" 2>/dev/null)
[ -n "$last" ] || exit 0
# Non-merge commits made after the log was last changed.
new=$(git log --no-merges --oneline "$last..HEAD" 2>/dev/null)
[ -n "$new" ] || exit 0

msg="These commits are not in $LOG yet: $(echo "$new" | tr '\n' ';') If a work package is finished, add a short entry there (in the same commit as the code next time), update Sistem_Yapısı.md 'Durum' if needed, and update memory. If the work is not finished, just stop."
printf '{"decision":"block","reason":"%s"}\n' "$(echo "$msg" | sed 's/"/\\"/g')"
