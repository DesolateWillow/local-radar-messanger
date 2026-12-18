import socket
import sys

host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
port = 49500

with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
    for pkt in (b"", b"GARBAGE|1|HELLO|1205|Ivan|", b"ITTOP|1|HELLO|1205"):
        udp.sendto(pkt, (host, port))

with socket.create_connection((host, port), timeout=3) as tcp:
    tcp.sendall(b"ITTOP|1|MSG|1205|Ivan|no_newline")

print(f"Sent malformed UDP and TCP packets to {host}:{port}")
