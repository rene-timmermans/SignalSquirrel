#!/usr/bin/env bash
# Extract translatable strings and keep po/<lang>/signalsquirrel.po in sync.
#
#   scripts/translations.sh           update po/signalsquirrel.pot and merge it into every .po
#   scripts/translations.sh --check   fail when a .po misses, has fuzzy or untranslated strings
#
# The check runs as a unit test (translationstest); it exits 77 (skipped) when
# the gettext tools are not installed.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
MODE=${1:-update}

for tool in xgettext msgmerge msgattrib msgfmt msgcmp python3; do
    if ! command -v "$tool" >/dev/null; then
        echo "SKIP: $tool not found"
        exit 77
    fi
done

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

# KXmlGui translates <text> elements of the ui.rc file in the application domain.
python3 - "$ROOT/src/signalsquirrelui.rc" "$WORK/rc.cpp" <<'EOF'
import sys
import xml.etree.ElementTree as ET
ns = "{http://www.kde.org/standards/kxmlgui/1.0}"
root = ET.parse(sys.argv[1]).getroot()
with open(sys.argv[2], "w", encoding="utf-8") as out:
    for el in root.iter(ns + "text"):
        text = (el.text or "").replace("\\", "\\\\").replace('"', '\\"')
        ctx = el.get("context")
        if ctx:
            out.write(f'i18nc("{ctx}", "{text}");\n')
        else:
            out.write(f'i18n("{text}");\n')
EOF

(cd "$ROOT" && xgettext --from-code=UTF-8 --language=C++ --kde \
    --keyword=i18n:1 --keyword=i18nc:1c,2 --keyword=i18np:1,2 --keyword=i18ncp:1c,2,3 \
    --keyword=ki18n:1 --keyword=ki18nc:1c,2 --keyword=ki18np:1,2 --keyword=ki18ncp:1c,2,3 \
    --keyword=I18N_NOOP:1 --keyword=I18NC_NOOP:1c,2 \
    --package-name=signalsquirrel --msgid-bugs-address=rene.timmermans@gmail.com \
    --sort-by-file --add-comments=i18n: \
    -o "$WORK/signalsquirrel.pot" src/*.cpp "$WORK/rc.cpp")

if [ "$MODE" = "--check" ]; then
    status=0
    for po in "$ROOT"/po/*/signalsquirrel.po; do
        lang=$(basename "$(dirname "$po")")
        # Every string in the sources must be in the catalog...
        if ! msgcmp --use-untranslated "$po" "$WORK/signalsquirrel.pot" 2>"$WORK/msgcmp.log"; then
            echo "$lang: strings missing from the catalog, run scripts/translations.sh:"
            grep -m 20 "this message is used but not defined" "$WORK/msgcmp.log" || cat "$WORK/msgcmp.log"
            status=1
        fi
        # No obsolete (#~) entries: scripts/translations.sh removes them.
        if grep -q '^#~' "$po"; then
            echo "$lang: obsolete entries in the catalog, run scripts/translations.sh"
            status=1
        fi
        # ...and every one of them translated, none fuzzy.
        stats=$(LC_ALL=C msgfmt --statistics -o /dev/null "$po" 2>&1)
        echo "$lang: $stats"
        if [[ $stats == *fuzzy* || $stats == *untranslated* ]]; then
            status=1
        fi
        # Plural messages need both forms, the plural with every placeholder
        # (review N14); Dutch may use the same word twice ("1 uur", "2 uur").
        if ! python3 - "$po" <<'PY'
import re
import sys
text = open(sys.argv[1], encoding='utf-8').read()
bad = []
for block in text.split('\n\n'):
    if block.lstrip().startswith('#~') or 'msgid_plural' not in block:
        continue
    def joined(key):
        m = re.search(r'^' + re.escape(key) + r' ((?:".*"\n?)+)', block, re.M)
        return ''.join(re.findall(r'"(.*)"', m.group(1))) if m else ''
    forms = [joined('msgstr[0]'), joined('msgstr[1]')]
    wanted = set(re.findall(r'%\d', joined('msgid_plural')))
    if not all(forms) or not wanted <= set(re.findall(r'%\d', forms[1])):
        bad.append(joined('msgid'))
for msgid in bad:
    print('plural form missing or without its placeholders:', msgid)
sys.exit(1 if bad else 0)
PY
        then
            status=1
        fi
    done
    exit $status
fi

cp "$WORK/signalsquirrel.pot" "$ROOT/po/signalsquirrel.pot"
for po in "$ROOT"/po/*/signalsquirrel.po; do
    msgmerge --quiet --update --backup=none --no-fuzzy-matching "$po" "$ROOT/po/signalsquirrel.pot"
    # Obsolete (#~) entries are never used and would pile up with every text
    # change; git history keeps them.
    msgattrib --no-obsolete --output-file="$po" "$po"
    echo "$(basename "$(dirname "$po")"): $(LC_ALL=C msgfmt --statistics -o /dev/null "$po" 2>&1)"
done
