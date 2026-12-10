# python -I tools/qa/savebox.py <listen port> <host port> <seconds>: the UDP box of qa/savebad_* (the checkpoint transfer). The partner
# joins 127.0.0.1:<listen port>. Try 1 the host says another script hash,
# try 2 one piece is damaged, try 3 100 ms each way, 5 % loss, about 250 KB/s towards the partner. Then only the delay (30 ms).
import heapq, random, select, socket, sys, time
LISTEN, TARGET, END = int(sys.argv[1]), ('127.0.0.1', int(sys.argv[2])), time.time() + float(sys.argv[3])
random.seed(7)
front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); front.bind(('127.0.0.1', LISTEN))
backs = {}          # partner address -> socket towards the host
owner = {}
queue, n = [], 0
tries, lastinfo, damaged, dropped, count, freeat = 0, 0, False, 0, 0, 0.0
def put(at, sock, data, to):
    global n
    n += 1
    heapq.heappush(queue, (at, n, sock, data, to))
while time.time() < END:
    wait = max(0.0, min(0.05, queue[0][0] - time.time())) if queue else 0.05
    for s in select.select([front] + list(owner), [], [], wait)[0]:
        try:
            data, addr = s.recvfrom(4096)
        except OSError:
            continue
        now = time.time()
        if s is front:
            if addr not in backs:
                b = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); b.bind(('127.0.0.1', 0))
                backs[addr] = b; owner[b] = addr
            if data[4:15] == b'coopSaveAsk' and now - lastinfo > 2.0:
                tries += 1; lastinfo = now; damaged = False
                print('try', tries, flush=True)
            out, to = backs[addr], TARGET
        else:
            out, to = front, owner[s]
            if data[4:16] == b'coopSaveInfo' and tries == 1:
                data = data[:-16] + b'0123456789abcdef'
            if data[4:16] == b'coopSaveData':
                lastinfo = now
                if tries == 2 and not damaged:
                    damaged = True; data = data[:-1] + bytes([data[-1] ^ 1]); print('damaged one piece', flush=True)
        save = b'coopSave' in data[:16]
        if tries == 3 and save:
            count += 1
            if random.random() < 0.05:
                dropped += 1
                continue
            at = now + 0.1
            if s is not front:
                freeat = max(freeat, now) + len(data) / 250000.0
                if freeat - now > 0.5: # the link's queue is full
                    dropped += 1; freeat -= len(data) / 250000.0
                    continue
                at = freeat + 0.1
            put(at, out, data, to)
        else:
            put(now + 0.03, out, data, to)
    while queue and queue[0][0] <= time.time():
        _, _, out, data, to = heapq.heappop(queue)
        try:
            out.sendto(data, to)
        except OSError:
            pass
print('packets of try 3:', count, 'lost:', dropped, flush=True)
