"""QA: forged co-op messages to a running pair (pair forge, qa/forge_host.txt).

Sends out-of-band packets ("\\xff\\xff\\xff\\xff<text>") to the copies' co-op ports for a while, as a third machine would,
from a port of its own: CoopNet must ignore them (not the other player's address). With --as-peer it also sends the
messages that carry a map name from the host copy's own address (127.0.0.1:28960, a forged sender address) to the partner:
CoopNet must refuse those map names (";quit" after the name would run as a console command and close the game).

    python -I tools/qa/forge_oob.py --after 25 --seconds 10 [--as-peer]

Windows lets a socket bind 127.0.0.1:<port> while the game holds 0.0.0.0:<port> (SO_REUSEADDR); the forged packet then
leaves from that address. The socket is closed right after each send, so the game misses at most that moment's packets.
"""
import argparse
import os
import re
import socket
import time

HOST_PORT = 28960     # coop_port of the host copy (default)
PARTNER_PORT = 28961  # coop_port of the partner copy (forge_partner.txt)


def protocol():
    """The session protocol of the source beside this tool (CoopNet.cpp PROTOCOL): the forged coopConnect must carry the
    running build's number, or it is refused as another protocol and not as a third PC's connect to a running session."""
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'Components', 'Modules', 'Coop', 'CoopNet.cpp')
    with open(src, encoding='utf-8', errors='replace') as f:
        m = re.search(r'constexpr int PROTOCOL = (0x[0-9A-Fa-f]+);', f.read())
    if not m:
        raise SystemExit('forge_oob: PROTOCOL not found in ' + src)
    return int(m.group(1), 16)

# Each would end the session, load a level or run a console command when taken.
FROM_THIRD = [
    (PARTNER_PORT, 'coopLaunch killhouse;quit 12345 1 1 0 - - -'),
    (PARTNER_PORT, 'coopMap killhouse;quit 999'),
    (PARTNER_PORT, 'coopReject COOP_WRONGFILES'),
    (PARTNER_PORT, 'coopDis FORGED'),
    (HOST_PORT, 'coopDis FORGED'),
    # a heartbeat from the other PC's IP and another port moves the session there only with the session's id (FollowPort):
    # a made-up id must not ("ignored "coopHb" ...", never "now come from port")
    (PARTNER_PORT, 'coopHb 12345'),
    (HOST_PORT, 'coopHb 12345'),
    # a third PC's connect to a running session (another version of the mod): refused, the session's partner stays
    (HOST_PORT, 'coopConnect %d 0 - forged -' % protocol()),
]
# From the host's address: only the map names (a forged coopDis from there would end the session: an address can be forged)
AS_PEER = [
    'coopLaunch killhouse;quit 12345 1 1 0 - - -',
    'coopMap killhouse;quit 999',
]


def send(text, to_port, from_port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        if from_port:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            s.bind(('127.0.0.1', from_port))
        s.sendto(b'\xff\xff\xff\xff' + text.encode('latin-1'), ('127.0.0.1', to_port))
    finally:
        s.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--after', type=float, default=25.0, help='seconds to wait before the first packet')
    ap.add_argument('--seconds', type=float, default=10.0, help='how long to keep sending (one round a second)')
    ap.add_argument('--as-peer', action='store_true', help='also send the map names from the host copy\'s address')
    a = ap.parse_args()
    time.sleep(a.after)
    end = time.time() + a.seconds
    rounds = 0
    while time.time() < end:
        if a.as_peer:
            for text in AS_PEER:
                send(text, PARTNER_PORT, HOST_PORT)
        for port, text in FROM_THIRD:
            send(text, port, 0)
        rounds += 1
        time.sleep(1.0)
    print('forge_oob: %d rounds sent%s' % (rounds, ' (map names also from the host\'s address)' if a.as_peer else ''))


if __name__ == '__main__':
    main()
