"""Send a BIN payload to GoldHEN's BinLoader, optionally capturing klog meanwhile.

usage: python send_payload.py <payload.bin> <ps4-ip> [--klog out.txt --seconds N]
"""
import argparse
import socket
import sys
import threading
import time


def capture_klog(host, path, seconds, ready):
    try:
        s = socket.create_connection((host, 3232), timeout=5)
    except OSError as e:
        print(f"klog: no connection ({e})", file=sys.stderr)
        ready.set()
        return
    s.settimeout(0.5)
    ready.set()
    end = time.time() + seconds
    with open(path, "wb") as f:
        while time.time() < end:
            try:
                data = s.recv(65536)
            except socket.timeout:
                continue
            if not data:
                break
            f.write(data)
            f.flush()
    s.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("payload")
    ap.add_argument("host", help="the PS4's IP address")
    ap.add_argument("--port", type=int, default=9090)
    ap.add_argument("--klog")
    ap.add_argument("--seconds", type=int, default=40)
    a = ap.parse_args()

    blob = open(a.payload, "rb").read()
    t = None
    if a.klog:
        ready = threading.Event()
        t = threading.Thread(target=capture_klog, args=(a.host, a.klog, a.seconds, ready))
        t.start()
        ready.wait(6)
        time.sleep(1.0)  # let the klog replay finish before the payload starts

    with socket.create_connection((a.host, a.port), timeout=10) as s:
        s.sendall(blob)
    print(f"sent {len(blob)} bytes to {a.host}:{a.port}")

    if t:
        t.join()
        print(f"klog saved to {a.klog}")


if __name__ == "__main__":
    main()
