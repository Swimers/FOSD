"""Loop the 417 measured YZX scans into FOSD's MP receiver over IPv4 loopback."""
import argparse
import json
import math
from pathlib import Path
import socket
import struct
import time


HOST = "127.0.0.1"
MODEL_DIR = Path(__file__).resolve().parents[2] / "data" / "Model"
SCANS = 417
SENSORS = 30


def encode_records(values, label):
    if not isinstance(values, list) or len(values) != SENSORS:
        raise ValueError(f"{label}: expected {SENSORS} wavelengths")
    records = bytearray()
    for i, nm in enumerate(values):
        if type(nm) not in (float, int) or not 0 < nm < 1e6:
            raise ValueError(f"{label}: invalid wavelength at index {i}")
        # MP preserves IDs. Convert CH0/2/4/6/8 and S0..5 to one-based IDs.
        record = struct.pack("<BBf", 1 + 2 * (i // 6), 1 + i % 6, nm)
        if struct.unpack_from("<f", record, 2)[0] == 0:
            raise ValueError(f"{label}: wavelength underflows float32 at index {i}")
        records.extend(record)
    return bytes(records)


def load_scans(directory, with_zero):
    raw = json.loads((directory / "YZX5.replay.json").read_text(encoding="utf-8"))
    if not isinstance(raw, list) or len(raw) != SCANS:
        raise ValueError(f"YZX5.replay.json: expected {SCANS} complete scans")
    frames = [encode_records(row, f"scan {i}") for i, row in enumerate(raw, 1)]
    zero = None
    if with_zero:
        profile = json.loads((directory / "YZX5.json").read_text(encoding="utf-8"))
        zero = encode_records(profile["referenceNm"], "referenceNm")
    return frames, zero


def send(args):
    warmup = math.ceil(args.zero_seconds * 1000 / args.interval)
    frames, zero = load_scans(args.model_dir, warmup)
    period = args.interval / 1000
    sent = 0
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind((HOST, 0))
        print(f"MP UDP {HOST}:{args.port} | {args.interval} ms | "
              f"{warmup} reference frames then {SCANS} scans per loop | Ctrl+C to stop",
              flush=True)
        deadline = time.monotonic()
        while not args.count or sent < warmup + args.count:
            delay = deadline - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            index = sent - warmup
            payload = zero if index < 0 else frames[index % SCANS]
            header = struct.pack("<HBBHI", 0xA55A, 1, 1, SENSORS, (sent + 1) & 0xFFFFFFFF)
            sock.sendto(header + payload, (HOST, args.port))
            sent += 1
            if index >= 0 and index % SCANS in (0, 138, 277):
                case = {0: "01", 138: "02", 277: "03"}[index % SCANS]
                print(f"Loop {index // SCANS + 1} | {case}.txt | sequence {sent}", flush=True)
            # Keep the cadence after short delays without bursting after long stalls.
            deadline += period
            now = time.monotonic()
            if deadline < now:
                deadline = now + period
    print(f"Sent {sent} packets ({sent - warmup} measured scans)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=9000, help="FOSD local UDP port (9000)")
    parser.add_argument("--interval", type=int, default=100, help="milliseconds per scan (100)")
    parser.add_argument("--zero-seconds", type=int, default=5, help="initial reference duration (5)")
    parser.add_argument("--count", type=int, default=0, help="measured scans, 0 loops forever")
    parser.add_argument("--model-dir", type=Path, default=MODEL_DIR, help="directory with YZX5 JSON files")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or args.interval < 1 or args.zero_seconds < 0 or args.count < 0:
        parser.error("use port 1..65535, interval >= 1 ms, nonnegative zero-seconds and count")
    try:
        send(args)
    except KeyboardInterrupt:
        print("Stopped.")
    except (OSError, ValueError, KeyError, TypeError, OverflowError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
