#!/usr/bin/env python3
"""The XV-3080 in the Zynthian's catalogue of engines, by the UI's own library (zyngine/zynthian_lv2.py), in the steps
webconf takes for "search for new engines" and for its ENABLED box (lib/engines_handler.py).

catalogue.py check URI     exit 0 where it is there, its window with it
catalogue.py add URI       found, enabled and its preset list made
catalogue.py presets URI   its preset list made again
catalogue.py remove URI    taken out, with its preset list

An entry the user has turned off in webconf stays off: only a new one is enabled."""
import copy
import logging
import os
import sys

logging.basicConfig(level=logging.WARNING)
import zyngine.zynthian_lv2 as lv2

# the kind of window the library finds in the bundle (get_plugin_ui): one of the plugin's own, shown by `jalv -s`.  An
# entry from before the panel has none, and the library looks again only where webconf searches
WINDOW = 'UI'


def find(uri):
    return next((k for k, i in lv2.engines.items() if i.get('URL') == uri), None)


def main():
    what, uri = sys.argv[1:3]
    key = find(uri)
    if what == 'check':
        return 0 if key and lv2.engines[key].get('UI') == WINDOW else 1
    if what == 'add':
        if not key:
            before = copy.deepcopy(lv2.engines)
            lv2.update_engine_defaults(refresh=True)
            key = find(uri)
            entry = lv2.engines.get(key)
            # the search takes in every plugin not yet listed, and one may take the place of another of its name:
            # of what it found this one alone is kept, the rest as it was
            lv2.engines = before
            if entry:
                entry.update(ENABLED=True, EDIT=max(1, entry['EDIT']))
                before[key] = entry
                lv2.engines = dict(sorted(before.items(), key=lambda e: e[1]['TITLE'].casefold()))
            lv2.save_engines()
            if not entry:
                print('ERRO: o Zynthian não encontrou o plugin', file=sys.stderr)
                return 1
        elif lv2.engines[key].get('UI') != WINDOW:
            lv2.engines[key]['UI'] = WINDOW
            lv2.save_engines()
        lv2.generate_plugin_presets_cache(uri, False)
        print('==> No catálogo: %s, %s' % (key, 'habilitado' if lv2.engines[key]['ENABLED'] else 'desabilitado'))
    elif what == 'presets':
        lv2.generate_plugin_presets_cache(uri, False)
    elif what == 'remove' and key:
        cache = lv2._get_plugin_preset_cache_fpath(lv2.engines[key]['NAME'])
        del lv2.engines[key]
        lv2.save_engines()
        if os.path.exists(cache):
            os.remove(cache)
    return 0


sys.exit(main())
