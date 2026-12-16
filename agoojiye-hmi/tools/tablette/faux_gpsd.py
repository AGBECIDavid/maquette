#!/usr/bin/env python3
"""Faux gpsd : sert des positions dans la zone de Glo-Djigbé, comme gpsd.

    python3 faux_gpsd.py                 # port 2947 (celui de gpsd)
    python3 faux_gpsd.py --port 2948     # à côté d'un vrai gpsd
    python3 faux_gpsd.py --sans-fix      # récepteur branché, pas de satellites

La position va et vient entre l'entrée nord et SIPI 2, à ~30 km/h.
"""
import argparse
import json
import math
import socket
import threading
import time

ap = argparse.ArgumentParser()
ap.add_argument("--port", type=int, default=2947)
ap.add_argument("--sans-fix", action="store_true")
args = ap.parse_args()

A = (6.61241, 2.26039)   # entrée nord
B = (6.59307, 2.25328)   # SIPI 2


def tpv(t):
    if args.sans_fix:
        return {"class": "TPV", "mode": 1}
    # aller-retour, 8,3 m/s
    dlat, dlon = (B[0] - A[0]) * 110574, (B[1] - A[1]) * 110574 * math.cos(math.radians(A[0]))
    length = math.hypot(dlat, dlon)
    d = (t * 8.3) % (2 * length)
    f = d / length if d < length else 2 - d / length
    lat, lon = A[0] + (B[0] - A[0]) * f, A[1] + (B[1] - A[1]) * f
    track = math.degrees(math.atan2(dlon, dlat)) % 360
    if d >= length:
        track = (track + 180) % 360
    return {"class": "TPV", "mode": 3, "lat": lat, "lon": lon, "speed": 8.3, "track": track}


def serve(conn):
    start = time.time()
    try:
        conn.sendall(b'{"class":"VERSION","release":"faux"}\n')
        while True:
            conn.sendall((json.dumps(tpv(time.time() - start)) + "\n").encode())
            time.sleep(1)
    except OSError:
        pass


srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", args.port))
srv.listen()
print("faux gpsd sur 127.0.0.1:%d" % args.port, flush=True)
while True:
    c, _ = srv.accept()
    threading.Thread(target=serve, args=(c,), daemon=True).start()
