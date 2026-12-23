#!/usr/bin/env python3
"""Put the two PCs' values of a desync side by side.

  python -I tools/qa/desync_compare.py <host coop.log> <partner coop.log>

At the first tick where the two games differ, the partner sends the host a digest of what it hashed at that tick; the host
compares it with its own values and both logs get one "net: rec t <tick> ent <n> ..." line per entity that differs, each
PC's own values (CoopNet.cpp: RecLog, HostRec, PartnerRec). This reads those lines from both logs and prints, per desync,
each entity with the host's and the partner's values, what differs between them, and the values of the tick before (which
both PCs still agreed on). Entities 0 and 1 are the players.

Exit code: 0 when at least one desync with entity lines was found in both logs, 1 otherwise."""
import re
import sys

HEAD = re.compile(r'net: desync at tick (-?\d+), what differed(.*)')
ENT = re.compile(r'net: rec t (-?\d+) ent (\d+) type (-?\d+) class (\S+) health (-?\d+) pos (\S+) (\S+) (\S+) '
                 r'\((\w+) (\w+) (\w+)\) \(the tick before: ([^)]*)\)')
GONE = re.compile(r'net: rec t (-?\d+) ent (\d+) not in use on this PC \(the tick before: ([^)]*)\)')
NOTHING = re.compile(r'net: rec t (-?\d+): nothing the hash takes differs')


def blocks(path):
    """The desyncs of a log, in order: [{'tick', 'head', 'ents': {num: dict}, 'nothing'}]."""
    out, cur = [], None
    with open(path, encoding='utf-8', errors='replace') as f:
        for line in f:
            m = HEAD.search(line)
            if m:
                cur = {'tick': int(m.group(1)), 'head': m.group(2).strip(' :'), 'ents': {}, 'nothing': False}
                out.append(cur)
                continue
            if cur is None:
                continue
            m = ENT.search(line)
            if m and int(m.group(1)) == cur['tick']:
                cur['ents'][int(m.group(2))] = {
                    'type': m.group(3), 'cls': m.group(4), 'health': int(m.group(5)),
                    'pos': [float(m.group(6)), float(m.group(7)), float(m.group(8))],
                    'raw': [m.group(9), m.group(10), m.group(11)], 'before': m.group(12)}
                continue
            m = GONE.search(line)
            if m and int(m.group(1)) == cur['tick']:
                cur['ents'][int(m.group(2))] = {'gone': True, 'before': m.group(3)}
                continue
            m = NOTHING.search(line)
            if m and int(m.group(1)) == cur['tick']:
                cur['nothing'] = True
    return out


def show(who, e):
    if e is None:
        return '  %-8s (no line in this log)' % (who + ':')
    if e.get('gone'):
        return '  %-8s not in use                       (the tick before: %s)' % (who + ':', e['before'])
    return '  %-8s health %d pos %.3f %.3f %.3f   (the tick before: %s)' % (
        who + ':', e['health'], e['pos'][0], e['pos'][1], e['pos'][2], e['before'])


def differences(h, p):
    if h is None or p is None:
        return 'one log has no line of it'
    if h.get('gone') or p.get('gone'):
        return 'in use on one PC only' if h.get('gone') != p.get('gone') else 'in use on neither PC'
    out = []
    if h['health'] != p['health']:
        out.append('health %d / %d' % (h['health'], p['health']))
    for i, axis in enumerate('xyz'):
        if h['raw'][i] != p['raw'][i]:
            out.append('%s by %+.4f' % (axis, p['pos'][i] - h['pos'][i]))
    return ', '.join(out) if out else 'the same values'


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    host, partner = blocks(sys.argv[1]), blocks(sys.argv[2])
    used, found = set(), 0
    for hb in host:
        pb = next((b for i, b in enumerate(partner) if b['tick'] == hb['tick'] and i not in used), None)
        if pb is not None:
            used.add(partner.index(pb))
        print('desync at tick %d' % hb['tick'])
        print('  host:    %s' % hb['head'])
        print('  partner: %s' % (pb['head'] if pb else '(no block of this tick in the partner\'s log)'))
        if hb['nothing'] and not hb['ents']:
            print('  nothing the hash takes differs in the kept values')
        nums = sorted(set(hb['ents']) | set(pb['ents'] if pb else {}))
        for n in nums:
            h, p = hb['ents'].get(n), (pb['ents'].get(n) if pb else None)
            known = h if h and not h.get('gone') else p if p and not p.get('gone') else None
            print('ent %d%s' % (n, ' class %s type %s' % (known['cls'], known['type']) if known else ''))
            print(show('host', h))
            print(show('partner', p))
            print('  differs: %s' % differences(h, p))
        if nums and pb and pb['ents']:
            found += 1
        print()
    if not host:
        print('no "desync at tick ..., what differed" line in the host\'s log')
    return 0 if found else 1


if __name__ == '__main__':
    sys.exit(main())
