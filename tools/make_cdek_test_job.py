#!/usr/bin/env python3
"""Build a separate, non-production 10-print CIFF from the approved original.

No device I/O. The allocation of 10 is also required at job selection.
Usage: python tools/make_cdek_test_job.py path/to/CDEK_code128.ciff [--out-dir DIR]
"""
import argparse
import codecs
import hashlib
from pathlib import Path
import xml.etree.ElementTree as ET

BASE_SHA256 = "aadbaca2eaa6c57abc0286dc2bdb2f7ee87cfde4de2c46b640fb654f3cdfbe41"
NAME = "CDEK_code128_AUTO.ciff"
FIRST = "000000001"
LAST = "000000010"
PROFILE = "DataFlex 6330(53mm) - Intermittent"


def verify_layout(root):
    """CIFF lengths are hundredths of a mm. KP4 reports 640 x 900 dots at 12 dots/mm."""
    check(root.find("Header").get("DesignedFor") == PROFILE, "Wrong printer profile")
    image, = root.findall("SubImage")
    meta = image.find("SubHeader")
    check(meta.findtext("ImageRotation") == "0" and meta.findtext("XRes") == "0.120000",
          "Unexpected print resolution or rotation")
    width, height = (int(meta.findtext("Image" + k)) for k in ("Width", "Height"))
    for k, size, dots in (("Width", width, 640), ("Height", height, 900)):
        limit = int(meta.findtext("MaxImage" + k))
        check(0 < size <= limit and limit * 12 <= dots * 100,
              f"Image{k} {size} exceeds the 6330 canvas")
    for field in image.findall("Field"):
        x, y, w, h = (int(field.findtext(k)) for k in ("X", "Y", "W", "H"))
        rotation = field.findtext("Orientation", "0")
        check(rotation in ("0", "90"), "Unexpected field rotation")
        if rotation == "90":
            w, h = h, w
        check(0 <= x < x+w <= width and 0 <= y < y+h <= height,
              "Field outside the canvas: " + field.get("Name", "?"))


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def validate(raw):
    """Check both visible fields, their linked sources and the bounded local counter."""
    check(raw.startswith(codecs.BOM_UTF16_LE), "CIFF must be UTF-16LE with BOM")
    root = ET.fromstring(raw)
    check(root.tag == "ImageDesign" and root.get("Version") == "23", "Unexpected CIFF version")
    verify_layout(root)
    fields = {f.get("Name"): f for f in root.findall("SubImage/Field")}
    check(len(fields) == len(root.findall("SubImage/Field")), "Ambiguous field names")
    check(root.find(".//Encryption") is None, "External data source")
    check(fields["Field01"].find("Barcode/Code128") is not None, "Missing Code 128")
    check(fields["Field02"].findtext("FldType") == "MergeField", "Missing plaintext")
    obj = fields["5"].find("Data/Object")
    check(fields["5"].findtext("FldType") == "CounterText" and
          obj.findtext("DataType") == "4", "Wrong CIFF counter type")
    counter = obj.find("CounterText")
    check(counter.find("ParentCounter") is None and len(counter.findall("SubCnt")) == 1
          and counter.find("SubCnt").attrib == {"Significance": "0"}, "Counter must be local")
    for path, want in (("Rollover", "0"), ("ResetOnSel", "ResetToStartVal"),
                       ("PrnPerCnt", "1"), ("SubCnt/StepSize", "1"), ("SubCnt/NoOfChars", "9"),
                       ("SubCnt/StartVal", FIRST), ("SubCnt/EndVal", LAST),
                       ("SubCnt/CurrVal", FIRST)):
        check(counter.findtext(path) == want, "Unexpected " + path)
    for name in ("2", "4"):
        check(fields[name].find("Data/Object/VarText/Prompt") is not None, "Missing job prompt")
    defaults = ["[T", "00", "]", "16", FIRST]
    for i, value in enumerate(defaults, 1):
        field = fields[str(i)]
        check(field.findtext("Data/Object/Default") == field.findtext("CalcData") == value,
              "Inconsistent source cache")
    for name in ("Field01", "Field02"):
        field = fields[name]
        objects = field.findall("Data/Object")
        check([o.find("SrcField").get("SrcFieldName") for o in objects] == list("12345"),
              "Unexpected field bindings")
        check([o.findtext("Default") for o in objects] == defaults and
              field.findtext("CalcData") == "".join(defaults), "Inconsistent output cache")


def build(source):
    check(hashlib.sha256(source).hexdigest() == BASE_SHA256,
          "The source CIFF does not match the reviewed original")
    snapshot = ET.fromstring(source).findtext("SubImage/Field[@Name='5']/CalcData")
    # The saved 23-character caption extended to 458 + 7942 = 8400.
    # For the 16-character trial bound the caption by the existing barcode's
    # far edge (492 + 6666). Neither its font nor the barcode has to be scaled.
    text = source[len(codecs.BOM_UTF16_LE):].decode("utf-16le")
    for old, new, n in (
        ("<ImageHeight>8400</ImageHeight>", "<ImageHeight>7158</ImageHeight>", 1),
        ("<Y>458</Y><W>7942</W>", "<Y>458</Y><W>6700</W>", 1),
        ("<![CDATA[[P", "<![CDATA[[T", 6),
        (snapshot, FIRST, 5),
        ("<Encryption>CLARiTY.Encryption.DataFile</Encryption>", "", 1),
        ("<Default><![CDATA[000000000]]></Default>", f"<Default><![CDATA[{FIRST}]]></Default>", 1),
        ("<CounterText><Rollover>0</Rollover>",
         "<CounterText><ResetOnSel>ResetToStartVal</ResetOnSel>"
         "<Rollover>0</Rollover><PrnPerCnt>1</PrnPerCnt>", 1),
        ("<EndVal><![CDATA[999999999]]></EndVal>",
         f"<StartVal><![CDATA[{FIRST}]]></StartVal><EndVal><![CDATA[{LAST}]]></EndVal>"
         f"<StepSize>1</StepSize><CurrVal><![CDATA[{FIRST}]]></CurrVal>", 1),
    ):
        check(text.count(old) == n, "Unexpected number of CIFF substitutions")
        text = text.replace(old, new)
    result = codecs.BOM_UTF16_LE + text.encode("utf-16le")
    validate(result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("--out-dir", type=Path)
    args = parser.parse_args()
    output = (args.out_dir or args.original.parent) / NAME
    try:
        job = build(args.original.read_bytes())
        output.parent.mkdir(parents=True, exist_ok=True)
        if output.exists():
            check(output.read_bytes() == job, "Refusing to overwrite an existing different job")
        else:
            with output.open("xb") as file:
                file.write(job)
        check(output.read_bytes() == job, "Read-back failed")
    except (OSError, ValueError, ET.ParseError) as exc:
        parser.error(str(exc))
    print(hashlib.sha256(job).hexdigest(), output)


if __name__ == "__main__":
    main()
