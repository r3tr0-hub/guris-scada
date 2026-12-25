"""Offline cross-check of ZBC2 metadata, recorded fixtures and read-only reports.

Accepts exported JSON and ZIPs only. No DLL loading, requests or subscriptions.
Run from the repository root. See docs/ZBC2_EVENTS_RU.md for input formats.
"""
import argparse
import json
from pathlib import Path
import struct
from zipfile import ZipFile


def require(condition, note):
    if not condition:
        raise ValueError(note)


def read_json(archive, suffix):
    items = [i for i in archive.infolist() if i.filename == suffix or i.filename.endswith("/" + suffix)]
    require(len(items) == 1 and items[0].file_size <= 16 * 1024 * 1024, "Expected one bounded " + suffix)
    return json.loads(archive.read(items[0]))


def members(group):
    result = {entry["name"]: entry for entry in group}
    require(len(result) == len(group), "Duplicate metadata name")
    return result


def enumeration(types, name):
    return {key: obj["value"]["value"] for key, obj in members(types[name]["variables"]).items()}


def check_library(lib, windows):
    t = members(lib["types"])
    methods = members(t["IZBC2MasterSession"]["functions"])
    require(methods["RequestAsynchronousUpdate"]["vtable_offset"] == 132, "AIU slot")
    sub = methods["SubscribeAsynchronousUpdates"]
    require(sub["vtable_offset"] == 140, "AIS slot")
    require([(p["name"], p["type_raw"], p["flags"]) for p in sub["parameters"]] == [
        ("Op", "0xd0", 1), ("pUpdateItems", "0xe0", 1), ("pItemFlags", "0x8", 1),
        ("lCountUpdateItems", "0x80030003", 1), ("pMonitor", "0x800d000d", 1),
        ("lMessageId", "0x8", 10)], "AIS parameter layout")
    monitor = members(t["IZBC2MasterResponseMonitor"]["functions"])
    require(monitor["OnMessage"]["vtable_offset"] == 24, "OnMessage slot")
    if windows and "EAsyncSubscriptions" not in t:
        print("PASS x86 reduced ABI only. Event metadata unavailable in this export.")
        return
    events = enumeration(t, "EAsyncSubscriptions")
    for idx, name in [(0, "JOB_SELECT"), (1, "TRANSMITFIELD"), (7, "PRINT_CYCLE_STARTS"),
                      (13, "PRINT_CYCLE_COMPLETES"), (17, "JOB_ALLOCATION_COMPLETE"),
                      (18, "PRINT_FAILED"), (20, "PRINTER_ENTERS_FAULT"),
                      (21, "PRINT_SIGNAL_IGNORED"), (26, "JOB_ALLOCATION_ABORTED")]:
        require(events["AIS_" + name] == idx, "Event mismatch " + name)
    require(events["AIS_MAX_SUB_VALUE"] == (29 if windows else 30), "Unexpected event range")
    require(events.get("AIS_IASSURE_CAPTURE_READY") == (None if windows else 29), "iAssure boundary")
    require(enumeration(t, "EAsyncSubsOp") == {"AIS_ADD": 0, "AIS_DEL": 1, "AIS_SET": 2}, "AIS operations")
    require(enumeration(t, "eAIUFlags")["AF_TRANSMITFIELD"] == 512, "AIU flag")
    field = members(t["IZBC2TransmittedField"]["functions"])["TransmittedField"]
    require(field["vtable_offset"] == 12 and field["parameters"][0]["flags"] == 10, "Field getter")
    if windows:
        require(field["parameters"][0]["type"] == "BSTR*", "Field text return type")
    print("PASS", "x86" if windows else "ARM", "ABI, event IDs, upper bound", events["AIS_MAX_SUB_VALUE"])


def check_vectors(vectors):
    # These are *recorded* numeric event fixtures, never device traffic. Confirm
    # their actual payload sizes separately from the producer's inner length.
    events, multi, ops = [], 0, []
    for row in vectors:
        data = bytes.fromhex(row["hex"])
        require(len(data) == row["writer_size"], "Writer size mismatch")
        if row["kind"] == "AIS":
            typ, size, op, count = struct.unpack_from("<HIBI", data)
            require(typ == 0x5035 and size == len(data) == 11 + 6 * count, "AIS record size")
            require(op == row["operation"], "AIS operation")
            ops.append(op)
            continue
        require(row["kind"] == "AIR", "Unsupported fixture")
        typ, size, count = struct.unpack_from("<HII", data)
        require(typ == 0x5036 and 1 <= count <= 30, "AIR count/type")
        require(size == row["declared_size"] == len(data) + 6 * count, "Unexpected native length")
        require(row["fragment_payload_size"] == len(data), "Fragment length")
        pos, ids = 10, []
        for _ in range(count):
            event, length = struct.unpack_from("<HI", data, pos)
            require(2 <= event <= 29, "Expected a numeric event")
            require(length == 6 + {7: 16, 16: 8}.get(event, 4), "Event payload size")
            ids.append(event)
            pos += length
        require(pos == len(data), "Trailing data or truncation")
        if count == 1:
            require(ids[0] == row["event"], "Event ID mismatch")
            events.extend(ids)
        else:
            require(ids == [2, 13, 29], "Multi-event fixture")
            multi += 1
    require(sorted(ops) == [0, 1, 2] and sorted(events) == list(range(2, 30)) and multi == 1,
            "Incomplete fixture set")
    print("PASS 3 AIS + 29 AIR fixtures. Events 0 and 1 have no native fixture.")


def capture(path):
    with ZipFile(path) as archive:
        rows = read_json(archive, "parameters_01.json")
    def value(key):
        matches = [r["value"] for r in rows if r["path"] == key]
        require(len(matches) <= 1, "Ambiguous parameter " + key)
        return str(matches[0]) if matches else ""
    mode = value("Imaging/TransmittedField/TriggerMode")
    count = value("Imaging/CLARiTY Data File/Count")
    batch = value("Performance/BatchCount")
    fld = value("Imaging/UserFields/5-1-1/Value")
    delta = int(count) - int(batch) if count.isdecimal() and batch.isdecimal() else "?"
    print("Snapshot: TriggerMode", mode if mode in ("0", "1", "2") else "?",
          "DataFile minus BatchCount", delta, "field 5",
          "zero" if fld == "000000000" else "present" if fld else "missing")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--windows", type=Path, help="Full type.json or reduced windows/docs/abi_contracts.json")
    parser.add_argument("--analysis", type=Path, help="Local 6330 analysis ZIP with ARM metadata and fixtures")
    parser.add_argument("reports", type=Path, nargs="*", help="Local read ZIPs with parameters_01.json")
    args = parser.parse_args()
    if not (args.windows or args.analysis or args.reports):
        parser.error("Pass at least one local input")
    if args.windows:
        lib = json.loads(args.windows.read_text(encoding="utf-8-sig"))
        if isinstance(lib, list):
            lib = next(x for x in lib if x["path"] == "CLARiTYConfig/ZBC2.dll")
        check_library(lib, True)
    if args.analysis:
        with ZipFile(args.analysis) as archive:
            lib = next(x for x in read_json(archive, "data/com_typelibs.json") if x["name"] == "ZBC2Lib")
            check_library(lib, False)
            modes = read_json(archive, "data/state_enums.json")["en"]["TriggerMode"]
            require(modes == {"0": "Disabled", "1": "Transmit on Job Select/Update",
                              "2": "Transmit on Print"}, "Unknown trigger mode enum")
            vectors = read_json(archive, "deep/session/notifications/native_notification_fixtures.json")
            check_vectors(vectors["fixtures"])
    for report in args.reports:
        capture(report)


if __name__ == "__main__":
    main()
