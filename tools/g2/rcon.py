"""Minimal Source RCON client for the local test server: rcon.py <password> <command>..."""
import socket, struct, sys, time

def packet(rid, kind, body):
    data = struct.pack('<ii', rid, kind) + body.encode() + b'\x00\x00'
    return struct.pack('<i', len(data)) + data

def read(sock):
    head = b''
    while len(head) < 4:
        chunk = sock.recv(4 - len(head))
        if not chunk: raise EOFError
        head += chunk
    size = struct.unpack('<i', head)[0]
    data = b''
    while len(data) < size:
        data += sock.recv(size - len(data))
    rid, kind = struct.unpack('<ii', data[:8])
    return rid, kind, data[8:-2].decode(errors='replace')

def main():
    password, commands = sys.argv[1], sys.argv[2:]
    sock = socket.create_connection(('127.0.0.1', 27015), timeout=10)
    sock.sendall(packet(1, 3, password))
    while True:
        rid, kind, _ = read(sock)
        if kind == 2:
            if rid == -1: sys.exit('auth failed')
            break
    for i, command in enumerate(commands, start=10):
        sock.sendall(packet(i, 2, command))
        sock.sendall(packet(i + 1000, 0, ''))  # empty marker: its reply ends the command's output
        out = []
        while True:
            rid, kind, body = read(sock)
            if rid == i + 1000: break
            out.append(body)
        print(f'> {command}\n' + ''.join(out).rstrip())

main()
