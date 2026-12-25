"""Model tests. Optionally replay parameter rows from local diagnostic ZIPs."""
from pathlib import Path
import argparse
import hashlib
import json
import runpy
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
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
    allocation=" ".join(["allocation",*(pairs.get("Imaging/"+key,"-1") for key in
            ("TotalPrintAllocation","PrintAllocationPrinted","PrintAllocationRemaining"))])
    mode=pairs.get("Imaging/TransmittedField/TriggerMode")
    transmit="transmit "+(mode if mode in ("0","1","2") else "-1")
    assert run(str(exe),str(rows)).splitlines()==[queue,allocation,transmit,expected]
    print("PASS",archive.name,"product",fields[0],"supplier",fields[1],
          "DataFile",count,"batch",counts[0]["batch_count"],transmit)

def check_template(path, tmp):
    script=BASE.parents[1]/"tools"/"make_cdek_test_job.py"
    validator=runpy.run_path(str(script))
    raw=path.read_bytes()
    validator["validate"](raw)
    assert ('#define VJ_AUTO_HASH "'+validator["AUTO_SHA256"]+'"') in (BASE/"auto_job.h").read_text()
    # Test the CLI on a private copy. The incoming file may have a suffix
    # added by the file transfer service, the staged file must not.
    source=tmp/"copy (1).ciff"
    target=tmp/"jobs"/validator["NAME"]
    source.write_bytes(raw)
    command=(sys.executable,str(script),str(source),"--out-dir",str(target.parent))
    run(*command)
    assert target.read_bytes()==raw
    target.write_bytes(b"existing")
    assert subprocess.run(command, capture_output=True).returncode!=0
    assert target.read_bytes()==b"existing"
    source.write_bytes(raw+b" ")
    target.unlink()
    assert subprocess.run(command, capture_output=True).returncode!=0 and not target.exists()

    # Check layout and binding regressions separately from the digest guard.
    for node,key,bad,reason in (
        ("SubImage/SubHeader/ImageHeight",None,"8400","ImageHeight"),
        ("SubImage/Field[@Name='Field02']/W",None,"7942","Field02"),
        ("SubImage/Field[@Name='1']/Displayed",None,"1","visibility"),
        ("SubImage/Field[@Name='1']/Data/Object","Static","1","prompt"),
        ("SubImage/Field[@Name='1']/Data/Object/MaxNoOfChars",None,"1","prefix"),
        ("SubImage/Field[@Name='Field01']//SrcField","SrcFieldName","2","bindings"),
        ("SubImage/Field[@Name='Field02']//SrcField","SrcFieldName","2","bindings"),
        (".//CounterText/Rollover",None,"1","Rollover"),
        (".//CounterText/Rollover",None,None,"Rollover"),
        (".//CounterText/ResetOnSel",None,"ResetToStartVal","ResetOnSel"),
        (".//CounterText/SubCnt","Global","14","local"),
        (".//CounterText/SubCnt/NoOfChars",None,"8","NoOfChars"),
        (".//CounterText/SubCnt/EndVal",None,"000000010","EndVal"),
    ):
        root=ET.fromstring(raw)
        element=root.find(node)
        assert element is not None
        if bad is None:
            root.find(".//CounterText").remove(element)
        elif key:
            element.set(key,bad)
        else:
            element.text=bad
        try:
            validator["verify_layout"](root)
            validator["verify_fields"](root)
        except ValueError as exc:
            assert reason in str(exc),str(exc)
        else:
            raise AssertionError("Invalid trial accepted: "+node)
    print("PASS exact CLARiSOFT copy, no overwrite, canvas, links, rollover off and prompted counter")

def check_readback(exe, path, original, tmp):
    def accepted(raw):
        src, dst = tmp/"incoming.bin", tmp/"normalized.bin"
        src.write_bytes(raw)
        if run(exe, src, dst).strip() != "body":
            return False
        digest = hashlib.sha256(dst.read_bytes()).hexdigest()
        return run(exe, digest).strip() == "accept"

    with zipfile.ZipFile(path) as archive:
        info = archive.getinfo("AUTO-Save.bin")
        assert 0 < info.file_size <= 65536
        raw = archive.read(info)
    native = original.read_bytes()
    assert accepted(native) and not accepted(native[:-2])
    assert accepted(raw), "unknown printer header or print definition"
    for src in (raw, native):
        def replace(old, new):
            a, b = [v.encode("utf-16le") for v in (old,new)]
            assert a in src, old
            return src.replace(a,b,1)

        xml = ET.fromstring(src)
        version = xml.findtext("Header/ClStVersionInfo")
        date = xml.findtext("Header/LastDownloaded")
        for count in (90,99,162,216,252):
            assert accepted(replace(version,version[:70]+'A'*(count-70)))
        for value in (version+'!', version+'!_'+('A'*27)):
            assert accepted(replace(version,value))
        for bad in ("", "A"*90, version+"<", version+"\0", version+"A"*1024,
                    version+"</ClStVersionInfo><Extra>"):
            assert not accepted(replace(version,bad))
        if date:
            for stamp in ("47951.123456", "46381.5", "46381"):
                assert accepted(replace(date,stamp))
            for bad in ("", "47951,123456","47951.","47951.0<","NaN","47951.1234567890"):
                assert not accepted(replace(date,bad))
        for a,b in (("<Rollover>0", "<Rollover>1"), ("<Code128", "<Code129"),
                    ("<NoOfChars>9", "<NoOfChars>8"), ("<EndVal><![CDATA[999", "<EndVal><![CDATA[998"),
                    ('SrcFieldName="5"', 'SrcFieldName="4"'), ("<Default><![CDATA[16", "<Default><![CDATA[17"),
                    ("<Default><![CDATA[[P", "<Default><![CDATA[[T"), ("<ImageWidth>3267", "<ImageWidth>3268"),
                    ("<ClStVersionInfo>P", "<ClStVersionInfo>Q"), ("6330(53mm)", "6530(53mm)"),
                    ("</Header>", "<Unknown/></Header>"), ("<Field ", "<FieldX "),
                    ('Version="23"', 'Version="24"'),("PromptForValue","ResetToStartVal")):
            assert not accepted(replace(a,b)),a
        for bad in (src[:-1], src+b"\x00", src[2:], src[:-2]+b"\x00\x00", src*6):
            assert not accepted(bad)
    print("PASS KP4 capture, variable header, profile, counter, bindings, layout and size guards")


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc",default="cc")
    parser.add_argument("--dll",type=Path)
    parser.add_argument("--auto-job",type=Path)
    parser.add_argument("--readback",type=Path,help="Local KP4 AUTO_read ZIP, requires --auto-job")
    parser.add_argument("archives",type=Path,nargs="*")
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as d:
        tmp=Path(d)
        read=tmp/"test-readback"
        run(args.cc,"-Wall","-Wextra","-Werror","-std=c11",str(BASE/"test_readback.c"),"-o",str(read))
        run(read)
        if args.readback:
            if not args.auto_job:
                parser.error("--readback requires --auto-job")
            check_readback(read, args.readback, args.auto_job, tmp)
        exe=tmp/"test-model"
        run(args.cc,"-Wall","-Wextra","-Werror","-std=c11",str(BASE/"test_model.c"),"-o",str(exe))
        assert run(str(exe)).strip()=="ready DEMO 12 16 201"
        print("PASS USB and ten-print test, guards, allocation progress and field XML")
        for archive in args.archives:
            replay(exe,archive,tmp)
        if args.auto_job:
            check_template(args.auto_job,tmp)
    if args.dll:
        sha=hashlib.sha256(args.dll.read_bytes()).hexdigest()
        assert ('#define VJ_HASH "'+sha+'"') in (BASE/"model.h").read_text()
        print("PASS supported ZBC2.dll checksum")
if __name__=="__main__":
    main()
