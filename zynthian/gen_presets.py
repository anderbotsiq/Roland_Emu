#!/usr/bin/env python3
"""The XV-3080's patches as LV2 presets, for the Zynthian's preset browser.

gen_presets.py NAMES BUNDLE     NAMES from xv-names (tools/zynthian/xv_names.c), "-" for standard input

A preset sets the ports modo, bank_msb, bank_lsb and program, and the plugin sends the machine the bank select and the
program change.  A file per bank, as the host reads a preset's whole file when it is chosen.  The names are the ROMs':
the bundle is made on the device and stays there (docs/zynthian.md).

The browser sorts banks and presets by their names, and takes a bank's name off the front of a preset's: the banks are
"Patch PR-A", so that a preset stays "PR-A 001 Name" in the chain's title too.  The rhythm sets are one bank, and the
performances another.

The SRX boards' (xv-names --placa) are a bank each, "SRX-08 Platinum Trax", its rhythm sets after its patches.  With
them come the plugin's two parameters, the slots E and F, a choice among those boards: the page "Expansões".  They are
in this bundle, made on the device, as the boards are the device's; lilv takes a bundle's manifest whole, so the
Zynthian and jalv find them with the plugin's own."""
import os
import re
import shutil
import sys

PLUGIN = 'https://github.com/anderbotsiq/roland-emu#xv3080'
PREFIXES = '''@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix pset: <http://lv2plug.in/ns/ext/presets#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
'''
SLOTS = '''@prefix atom: <http://lv2plug.in/ns/ext/atom#> .
@prefix patch: <http://lv2plug.in/ns/ext/patch#> .
@prefix pg: <http://lv2plug.in/ns/ext/port-groups#> .
@prefix rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> .

<%(p)s> patch:writable <%(p)s-slot_e> , <%(p)s-slot_f> .

<%(p)s-expansoes>
\ta pg:Group ;
\tlv2:name "Expansões" ;
\tlv2:symbol "expansoes" ;
\tlv2:displayPriority 8 .
'''
SLOT = '''
<%(p)s-slot_%(k)s>
\ta lv2:Parameter ;
\trdfs:label "Slot %(K)s" ;
\tlv2:symbol "slot_%(k)s" ;
\trdfs:range atom:Int ;
\tlv2:default 0 ;
\tlv2:minimum 0 ;
\tlv2:maximum 127 ;
\tpg:group <%(p)s-expansoes> ;
\tlv2:displayPriority %(priority)d ;
\tlv2:scalePoint %(points)s .
'''
KINDS = {'P': 'patch', 'R': 'ritmo', 'F': 'performance'}


def quoted(text):
    return '"%s"' % text.replace('\\', '\\\\').replace('"', '\\"')


def main():
    source, bundle = sys.argv[1:3]
    with (sys.stdin if source == '-' else open(source, encoding='latin1')) as f:
        rows = [line.rstrip('\r\n').split('\t') for line in f if line.strip()]
    if not rows:
        sys.exit('ERRO: nenhum nome de timbre')
    banks = {}
    boards = {}
    for kind, bank, board, number, msb, lsb, program, name in rows:
        if bank.startswith('SRX-'):
            # "Platinum Trax (JUNO-DS EXP-01)": the board's name, short enough for the screen
            title = re.sub(r'\s*\(.*\)$', '', board).strip()
            label = '%s %s' % (bank, title)
            boards[int(bank[4:])] = label
        else:
            label = {'P': 'Patch %s %s' % (bank, board), 'R': 'Ritmo', 'F': 'Performance'}[kind].strip()
        banks.setdefault(label, []).append((kind, bank, int(number), int(msb), int(lsb), int(program), name))

    made = bundle.rstrip('/') + '.new'
    shutil.rmtree(made, ignore_errors=True)
    os.makedirs(made)
    manifest = [PREFIXES]
    for label, presets in sorted(banks.items()):
        symbol = re.sub('[^A-Za-z0-9]+', '-', label).strip('-')
        manifest.append('<%s-banco-%s>\n\ta pset:Bank ;\n\tlv2:appliesTo <%s> ;\n\trdfs:label %s .\n'
                        % (PLUGIN, symbol, PLUGIN, quoted(label)))
        with open('%s/%s.ttl' % (made, symbol), 'w', encoding='utf-8') as f:
            f.write(PREFIXES)
            for kind, bank, number, msb, lsb, program, name in presets:
                uri = '%s-%s-%s-%03d' % (PLUGIN, KINDS[kind], bank, number)
                manifest.append('<%s> a pset:Preset ; lv2:appliesTo <%s> ; rdfs:seeAlso <%s.ttl> .'
                                % (uri, PLUGIN, symbol))
                ports = (('modo', int(kind == 'F')), ('bank_msb', msb), ('bank_lsb', lsb), ('program', program))
                shown = '%s %03d %s' % (bank, number, name)
                if bank.startswith('SRX-') and kind == 'R':
                    shown = '%s Ritmo %03d %s' % (bank, number, name)
                f.write('\n<%s>\n\ta pset:Preset ;\n\tlv2:appliesTo <%s> ;\n\tpset:bank <%s-banco-%s> ;\n\trdfs:label %s ;\n\tlv2:port %s .\n'
                        % (uri, PLUGIN, PLUGIN, symbol, quoted(shown),
                           ' , '.join('[ lv2:symbol "%s" ; pset:value %d.0 ]' % p for p in ports)))
    if boards:
        points = ' , '.join('[ rdfs:label %s ; rdf:value %d ]' % (quoted(label), number)
                            for number, label in [(0, 'Vazio')] + sorted(boards.items()))
        manifest.append(SLOTS % {'p': PLUGIN})
        for k, priority in (('e', 2), ('f', 1)):
            manifest.append(SLOT % {'p': PLUGIN, 'k': k, 'K': k.upper(), 'priority': priority, 'points': points})
    with open(made + '/manifest.ttl', 'w', encoding='utf-8') as f:
        f.write('\n'.join(manifest) + '\n')
    shutil.rmtree(bundle, ignore_errors=True)
    os.rename(made, bundle)
    print('==> %d timbres em %d bancos%s' % (len(rows), len(banks), ', %d placas SRX' % len(boards) if boards else ''))


main()
