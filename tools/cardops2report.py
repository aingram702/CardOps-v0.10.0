#!/usr/bin/env python3
"""
cardops2report.py - turn a CardOps SD capture folder into a Markdown report.

Reads the /cardops output files (CSV/pcap/txt) produced on the device and
summarizes them into an engagement-ready report: AP inventory, evil-twin
candidates, discovered hosts/services, captured handshakes and their
crackability, recovered RFID keys, captive-portal credentials, BLE/LoRa
findings, and anything flagged on-device.

Pure standard library. Usage:
    python3 cardops2report.py /path/to/SD/cardops [-o report.md]
    python3 cardops2report.py /path/to/SD/cardops --json   # machine-readable

Nothing here is engagement data of ours; treat the input as sensitive loot.
"""
import argparse
import csv
import glob
import json
import os
import struct
import sys
from collections import Counter, defaultdict


def _decomment(f):
    """Yield CSV lines, skipping CardOps '#cardops schema=...' preamble lines so
    the real header row is what csv.* sees. Firmware >= 0.8.0 stamps each CSV
    with a leading '#' line carrying schema name + firmware version."""
    for line in f:
        if line.lstrip().startswith("#"):
            continue
        yield line


def read_csv(path):
    try:
        with open(path, newline="", encoding="utf-8", errors="replace") as f:
            return list(csv.DictReader(_decomment(f)))
    except Exception:
        return []


def read_csv_rows(path):
    try:
        with open(path, newline="", encoding="utf-8", errors="replace") as f:
            return [r for r in csv.reader(_decomment(f))]
    except Exception:
        return []


def pcap_analyze(path):
    """Count records and EAPOL/PMKID in a classic 802.11 pcap, no deps."""
    out = {"packets": 0, "eapol": 0, "pmkid": 0}
    try:
        with open(path, "rb") as f:
            gh = f.read(24)
            if len(gh) < 24:
                return out
            magic = struct.unpack("<I", gh[:4])[0]
            endian = "<" if magic == 0xA1B2C3D4 else ">"
            while True:
                rh = f.read(16)
                if len(rh) < 16:
                    break
                _, _, incl, _ = struct.unpack(endian + "IIII", rh)
                data = f.read(incl)
                out["packets"] += 1
                i = data.find(b"\x88\x8e")           # EAPOL ethertype
                if 0 <= i < 64:
                    out["eapol"] += 1
                    if data.find(b"\x00\x0f\xac\x04", i) >= 0:
                        out["pmkid"] += 1
            return out
    except Exception:
        return out


def oui_load(path):
    m = {}
    if not path or not os.path.exists(path):
        return m
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.strip()
        if len(line) >= 7:
            m[line[:6].upper()] = line[6:].strip()
    return m


def oui_vendor(ouimap, mac):
    if not ouimap or not mac:
        return ""
    return ouimap.get(mac.replace(":", "").upper()[:6], "")


def latest(folder, prefix, ext):
    g = sorted(glob.glob(os.path.join(folder, f"{prefix}_*.{ext}")))
    return g


def collect(folder):
    data = {}

    # WiFi APs (merge all scan_*.csv)
    aps = []
    for p in latest(folder, "scan", "csv"):
        aps += read_csv(p)
    data["aps"] = aps
    twins = [a for a in aps if a.get("twins", "0") not in ("0", "", None)]
    data["evil_twins"] = twins

    # Probe presence
    probes = []
    for p in latest(folder, "probes", "csv"):
        probes += read_csv(p)
    data["probes"] = probes

    # Hosts
    hosts = []
    for p in latest(folder, "hosts", "csv"):
        hosts += read_csv(p)
    data["hosts"] = hosts

    # Port scans + banners
    ports = []
    for p in latest(folder, "portscan", "csv"):
        ports += read_csv(p)
    data["ports"] = ports
    banners = []
    for p in latest(folder, "banners", "csv"):
        banners += read_csv(p)
    data["banners"] = banners

    # Discovery (mdns/ssdp/nbns)
    disc = []
    for p in latest(folder, "discovery", "csv"):
        disc += read_csv(p)
    data["discovery"] = disc

    # Net info
    netinfo = []
    for p in latest(folder, "netinfo", "csv"):
        netinfo += read_csv(p)
    data["netinfo"] = netinfo

    # Handshakes: pair pcap with its .txt meta
    hs = []
    for meta in latest(folder, "handshake", "txt"):
        info = {"meta": os.path.basename(meta)}
        for line in open(meta, encoding="utf-8", errors="replace"):
            if "=" in line:
                k, v = line.strip().split("=", 1)
                info[k] = v
        pcap = meta[:-4] + ".pcap"
        info.update(pcap_analyze(pcap) if os.path.exists(pcap) else {"packets": 0, "eapol": 0, "pmkid": 0})
        hs.append(info)
    data["handshakes"] = hs

    # RFID
    badges = []
    for p in latest(folder, "badges", "csv"):
        badges += read_csv(p)
    data["badges"] = badges
    recover = []
    for p in latest(folder, "recover", "txt"):
        rec = {"file": os.path.basename(p), "known": 0, "unknown": 0, "uid": ""}
        for line in open(p, encoding="utf-8", errors="replace"):
            line = line.strip()
            if line.startswith("UID "):
                rec["uid"] = line[4:]
            elif "," in line and not line.startswith("sector,"):
                parts = line.split(",")
                if len(parts) == 3 and parts[0].isdigit():
                    if parts[1] != "?" or parts[2] != "?":
                        rec["known"] += 1
                    else:
                        rec["unknown"] += 1
        recover.append(rec)
    data["recover"] = recover

    # Portal creds
    creds = []
    for p in latest(folder, "portal", "csv"):
        creds += read_csv(p)
    data["creds"] = creds

    # BLE / LoRa / WIDS counts
    data["ble"] = sum(len(read_csv(p)) for p in latest(folder, "ble", "csv"))
    data["lora"] = sum(len(read_csv(p)) for p in latest(folder, "lora", "csv"))
    data["lorawan"] = sum(len(read_csv(p)) for p in latest(folder, "lorawan", "csv"))
    data["mesh"] = sum(len(read_csv(p)) for p in latest(folder, "mesh", "csv"))
    data["wids"] = []
    for p in latest(folder, "wids", "csv"):
        data["wids"] += read_csv(p)

    # Flags + session
    findings_path = os.path.join(folder, "findings.txt")
    data["findings"] = (open(findings_path, encoding="utf-8", errors="replace").read().splitlines()
                        if os.path.exists(findings_path) else [])
    summary_path = os.path.join(folder, "summary.txt")
    data["summary"] = (open(summary_path, encoding="utf-8", errors="replace").read()
                       if os.path.exists(summary_path) else "")
    return data


def md(data, ouimap=None):
    ouimap = ouimap or {}
    o = []
    o.append("# CardOps engagement report\n")
    if data["summary"]:
        o.append("```\n" + data["summary"].strip() + "\n```\n")

    o.append("## Summary\n")
    o.append(f"- APs seen: **{len(data['aps'])}** "
             f"({len(data['evil_twins'])} evil-twin candidate rows)")
    o.append(f"- Probe-request records: **{len(data['probes'])}**")
    o.append(f"- Hosts up: **{len(data['hosts'])}**")
    open_ports = [p for p in data["ports"] if p.get("state") == "open"]
    o.append(f"- Open ports found: **{len(open_ports)}**")
    o.append(f"- Service banners: **{len(data['banners'])}**")
    o.append(f"- Handshakes captured: **{len(data['handshakes'])}**")
    o.append(f"- Badges read: **{len(data['badges'])}**")
    o.append(f"- Portal credentials: **{len(data['creds'])}**")
    o.append(f"- BLE devices: **{data['ble']}** | LoRa pkts: **{data['lora']}** | "
             f"LoRaWAN: **{data['lorawan']}** | Meshtastic: **{data['mesh']}**")
    o.append(f"- Deauth/disassoc events (WIDS): **{len(data['wids'])}**\n")

    if data["evil_twins"]:
        o.append("## Evil-twin candidates\n")
        o.append("| SSID | BSSID | vendor | ch | rssi | twins |")
        o.append("|---|---|---|---|---|---|")
        for a in data["evil_twins"]:
            o.append(f"| {a.get('ssid','')} | {a.get('bssid','')} | {oui_vendor(ouimap, a.get('bssid',''))} "
                     f"| {a.get('channel','')} | {a.get('rssi','')} | {a.get('twins','')} |")
        o.append("")

    if open_ports:
        o.append("## Open ports\n| host | port |\n|---|---|")
        for p in open_ports:
            o.append(f"| {p.get('target','')} | {p.get('port','')} |")
        o.append("")

    if data["banners"]:
        o.append("## Service banners\n| host | port | banner |\n|---|---|---|")
        for b in data["banners"]:
            o.append(f"| {b.get('ip','')} | {b.get('port','')} | `{b.get('banner','')}` |")
        o.append("")

    if data["discovery"]:
        o.append("## Service discovery (mDNS/SSDP/NBNS)\n| proto | detail | addr |\n|---|---|---|")
        for d in data["discovery"]:
            o.append(f"| {d.get('proto','')} | {d.get('detail','')} | {d.get('addr','')} |")
        o.append("")

    if data["handshakes"]:
        o.append("## WPA handshakes\n| ESSID | BSSID | ch | verdict | pkts | eapol | pmkid |\n|---|---|---|---|---|---|---|")
        for h in data["handshakes"]:
            o.append(f"| {h.get('essid','')} | {h.get('bssid','')} | {h.get('channel','')} "
                     f"| **{h.get('verdict','?')}** | {h.get('packets',0)} | {h.get('eapol',0)} | {h.get('pmkid',0)} |")
        o.append("\n> Crack `*-crackable` captures: `hcxpcapngtool -o h.22000 <file>.pcap && "
                 "hashcat -m 22000 h.22000 wordlist`\n")

    if data["recover"]:
        o.append("## RFID key recovery\n| UID | known sectors | unknown |\n|---|---|---|")
        for r in data["recover"]:
            o.append(f"| {r['uid']} | {r['known']} | {r['unknown']} |")
        o.append("")

    if data["creds"]:
        o.append("## Captive-portal credentials\n| time | client | user | pass |\n|---|---|---|---|")
        for c in data["creds"]:
            o.append(f"| {c.get('time','')} | {c.get('client_ip','')} | {c.get('user','')} "
                     f"| {c.get('pass','')} |")
        o.append("")

    if data["findings"]:
        o.append("## Operator-flagged findings\n")
        for line in data["findings"]:
            o.append(f"- {line}")
        o.append("")

    return "\n".join(o)


def html(data, ouimap=None):
    """Minimal styled HTML rendering of the same report (converts the Markdown)."""
    body = md(data, ouimap)
    rows = []
    for line in body.splitlines():
        if line.startswith("# "):   rows.append(f"<h1>{line[2:]}</h1>")
        elif line.startswith("## "): rows.append(f"<h2>{line[3:]}</h2>")
        elif line.startswith("### "):rows.append(f"<h3>{line[4:]}</h3>")
        elif line.startswith("|"):   rows.append(line)      # handle tables below
        elif line.startswith("- "):  rows.append(f"<li>{line[2:]}</li>")
        elif line.startswith("```"): rows.append("")
        elif line.strip():           rows.append(f"<p>{line}</p>")
    # convert consecutive | table | lines into HTML tables
    htmlrows, i = [], 0
    while i < len(rows):
        if rows[i].startswith("|"):
            tbl = []
            while i < len(rows) and rows[i].startswith("|"):
                tbl.append(rows[i]); i += 1
            htmlrows.append("<table border=1 cellpadding=4 cellspacing=0>")
            for r, trow in enumerate(tbl):
                if set(trow.replace("|", "").strip()) <= set("-: "):
                    continue
                cells = [c.strip() for c in trow.strip("|").split("|")]
                tag = "th" if r == 0 else "td"
                htmlrows.append("<tr>" + "".join(f"<{tag}>{c}</{tag}>" for c in cells) + "</tr>")
            htmlrows.append("</table>")
        else:
            htmlrows.append(rows[i]); i += 1
    style = ("<style>body{font-family:sans-serif;max-width:900px;margin:24px auto;padding:0 16px}"
             "table{border-collapse:collapse;margin:8px 0}th{background:#eee}"
             "h1,h2,h3{border-bottom:1px solid #ddd}</style>")
    return "<!doctype html><html><head><meta charset=utf-8>" + style + "</head><body>" + \
           "\n".join(htmlrows) + "</body></html>"


def main():
    ap = argparse.ArgumentParser(description="CardOps SD capture -> report")
    ap.add_argument("folder", help="path to the SD /cardops folder")
    ap.add_argument("-o", "--out", help="output file (default: stdout)")
    ap.add_argument("--json", action="store_true", help="emit JSON")
    ap.add_argument("--html", action="store_true", help="emit HTML")
    ap.add_argument("--oui", help="optional OUI file (AABBCC Vendor per line) for vendor columns")
    args = ap.parse_args()

    if not os.path.isdir(args.folder):
        sys.exit(f"not a folder: {args.folder}")

    ouimap = oui_load(args.oui)
    data = collect(args.folder)
    if args.json:
        out = json.dumps(data, indent=2, default=str)
    elif args.html:
        out = html(data, ouimap)
    else:
        out = md(data, ouimap)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            f.write(out)
        print(f"wrote {args.out}")
    else:
        print(out)


if __name__ == "__main__":
    main()
