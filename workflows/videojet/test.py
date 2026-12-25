"""Model tests. Optionally replay parameter rows from local diagnostic ZIPs."""
from pathlib import Path
import argparse
import hashlib
import json
import runpy
import subprocess
import tempfile
import zipfile

BASE=Path(__file__).resolve().parent

def run(*cmd):
    return subprocess.run(cmd, check=True, stdout=subprocess.PIPE,
                          text=True, encoding="utf-8").stdout

def replay(exe, archive, tmp):
    with zipfile.ZipFile(archive) as z:
        records=json.loads(z.read("parameters_01.json"))
        events=(json.loads(line) for line in z.read("events.jsonl").splitlines())
        tags=[ev["data"] for ev in events if ev["kind"]=="information"]
    jobs=[t for t in tags if t["tag"]==8]
    counts=[t for t in tags if t["tag"]==2]
    assert jobs and counts and len({(t["job"],t["selection_ole_date"]) for t in jobs})==1
    assert all(t["error_type"]==0 for t in tags if t["tag"]==1)
    pairs={r["path"]:str(r["value"]) for r in records if r["path"].startswith("Imaging/")}
    rows=tmp/"input.tsv"
    rows.write_text("".join(f"{p}\t{v}\n" for p,v in pairs.items()
                        if "\n" not in v and "\r" not in v and len(v)<256),encoding="utf-8")
    fields=[pairs["Imaging/UserFields/"+s+"/Value"] for s in ("2-1","4-1")]
    count=int(pairs["Imaging/CLARiTY Data File/Count"])
    expected=" ".join(["ready",jobs[0]["job"],*fields,str(count)])
    queue=" ".join(["queue",*(pairs.get("Imaging/"+key,"-1") for key in
            ("UpdateQueue/QueueEmpty","UpdateQueue/QueueFull","ResetPrintLimitOnStartup"))])
    assert run(str(exe),str(rows)).splitlines()==[queue,expected]
    print("PASS",archive.name,"product",fields[0],"supplier",fields[1],
          "DataFile",count,"batch",counts[0]["batch_count"])

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc",default="cc")
    parser.add_argument("--dll",type=Path)
    parser.add_argument("--auto-job",type=Path)
    parser.add_argument("archives",type=Path,nargs="*")
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as d:
        tmp=Path(d)
        exe=tmp/"test-model"
        run(args.cc,"-Wall","-Wextra","-Werror","-std=c11",str(BASE/"test_model.c"),"-o",str(exe))
        assert run(str(exe)).strip()=="ready DEMO 12 16 201"
        print("PASS USB and ten-print test, guards, allocation progress and field XML")
        for archive in args.archives:
            replay(exe,archive,tmp)
    if args.dll:
        sha=hashlib.sha256(args.dll.read_bytes()).hexdigest()
        assert ('#define VJ_HASH "'+sha+'"') in (BASE/"model.h").read_text()
        print("PASS supported ZBC2.dll checksum")
    if args.auto_job:
        validator=runpy.run_path(str(BASE.parents[1]/"tools"/"make_cdek_test_job.py"))
        raw=args.auto_job.read_bytes()
        validator["validate"](raw)
        # Regression: a 90 degree caption can extend beyond the bottom of the
        # frame even when its height in the XML is much smaller than the limit.
        for key,good,bad in (("ImageHeight","7158","8400"), ("W","6700","7942")):
            def attr(value):
                return f"<{key}>{value}</{key}>".encode("utf-16le")
            assert raw.count(attr(good))==1
            try:
                validator["validate"](raw.replace(attr(good),attr(bad)))
            except ValueError as exc:
                assert ("ImageHeight" if key=="ImageHeight" else "Field02") in str(exc)
            else:
                raise AssertionError("Oversized test design accepted")
        sha=hashlib.sha256(raw).hexdigest()
        assert args.auto_job.name=="CDEK_code128_AUTO.ciff"
        assert ('#define VJ_AUTO_HASH "'+sha+'"') in (BASE/"auto_job.h").read_text()
        print("PASS pinned CIFF, 6330 canvas, rotated caption and field links")

if __name__=="__main__":
    main()
