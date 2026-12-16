#!/usr/bin/env python3
"""Faux véhicule : se branche sur la prise de la tablette et envoie des trames.

Sert à vérifier l'interface sans la navette, et d'exemple à l'équipe qui
écrira la vraie passerelle (CAN → tablette). Le protocole est décrit dans
TABLETTE.md : une ligne JSON par trame, réponse « ok » ou « erreur|… ».

    python3 faux_vehicule.py                  # trames toutes les 200 ms
    python3 faux_vehicule.py --duree 10       # puis se tait (liaison perdue)
    python3 faux_vehicule.py --port 7700

Les demandes du conducteur (« commande ») sont affichées, puis appliquées
comme le ferait un vrai véhicule : il renvoie le nouvel état dans la trame
suivante.
"""
import argparse
import json
import math
import socket
import sys
import time

ap = argparse.ArgumentParser()
ap.add_argument("--port", type=int, default=7700)
ap.add_argument("--duree", type=float, default=0, help="secondes (0 : sans fin)")
ap.add_argument("--une", help="envoie cette seule trame JSON, affiche la réponse, quitte")
args = ap.parse_args()

sock = socket.create_connection(("127.0.0.1", args.port), timeout=5)
reader = sock.makefile("r", encoding="utf-8")

if args.une:
    sock.sendall((args.une + "\n").encode())
    print(reader.readline().strip())
    sys.exit(0)

state = {
    "vehicleName": "AGOOJIYE", "vin": "TEST0000000000001", "softwareVersion": "0.9.0",
    "speed": 0.0, "batteryLevel": 76, "consumption": 12.0, "driveGear": "D",
    "systemReady": True, "charging": False, "outsideTemp": 31, "motorTemp": 64,
    "batteryTemp": 33, "cabinTemp": 29, "odometer": 1532, "speedLimit": 30,
    "seatbeltFastened": True, "parkingBrake": False, "driveMode": "ECO",
    "headlights": "auto", "turnSignal": "off", "wipers": "off",
    "tyreFrontLeft": 2.4, "tyreFrontRight": 2.5, "tyreRearLeft": 2.5, "tyreRearRight": 2.5,
    "startupChecks": [{"label": "Batterie", "ok": True}, {"label": "Connexion véhicule", "ok": True},
                      {"label": "Frein de stationnement", "ok": True}, {"label": "Portes", "ok": True}],
}
sock.settimeout(0.05)
start = time.time()
buf = ""
while True:
    t = time.time() - start
    if args.duree and t > args.duree:
        print("silence : la tablette doit afficher « Liaison véhicule perdue »")
        time.sleep(4)
        break
    state["speed"] = round(max(0.0, 18 + 8 * math.sin(t / 4)), 1)
    sock.sendall((json.dumps(state) + "\n").encode())
    deadline = time.time() + 0.2
    while time.time() < deadline:
        try:
            chunk = sock.recv(4096).decode()
            if not chunk:
                sys.exit("la tablette a fermé la liaison")
            buf += chunk
        except socket.timeout:
            continue
        while "\n" in buf:
            line, buf = buf.split("\n", 1)
            if line.startswith("erreur"):
                print("refusé :", line)
            elif line.startswith("{"):
                cmd = json.loads(line).get("commande", {})
                print("demande du conducteur :", cmd)
                cmd.pop("openings", None)
                state.update(cmd)
