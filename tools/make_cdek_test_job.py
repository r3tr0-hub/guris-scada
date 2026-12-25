#!/usr/bin/env python3
"""Verify the reviewed CLARiSOFT export and stage it byte-for-byte for the trial.

No device I/O. The test prefix, initial value and print limit are set at selection.
Usage: python tools/make_cdek_test_job.py path/to/CDEK_code128_AUTO.ciff [--out-dir DIR]
"""
import argparse
import codecs
import hashlib
from pathlib import Path
import xml.etree.ElementTree as ET

AUTO_SHA256 = "027868bb6dd109667f8e9ca13d1ed69ac8aee3739f8f57ded469d6e14b6887c9"
NAME = "CDEK_code128_AUTO.ciff"
PROFILE = "DataFlex 6330(53mm) - Intermittent"


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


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
        # CLARiSOFT keeps the five non-printed sources beside the visible canvas.
        source = field.get("Name") in ("1", "2", "3", "4", "5")
        check((field.findtext("Displayed", "1") == "0") == source,
              "Unexpected visibility of " + field.get("Name", "?"))
        if source:
            continue
        x, y, w, h = (int(field.findtext(k)) for k in ("X", "Y", "W", "H"))
        rotation = field.findtext("Orientation", "0")
        check(rotation in ("0", "90"), "Unexpected field rotation")
        if rotation == "90":
            w, h = h, w
        check(0 <= x < x+w <= width and 0 <= y < y+h <= height,
              "Field outside the canvas: " + field.get("Name", "?"))


def verify_fields(root):
    fields = {f.get("Name"): f for f in root.findall("SubImage/Field")}
    check(len(fields) == len(root.findall("SubImage/Field")), "Ambiguous field names")
    check({"1", "2", "3", "4", "5", "Field01", "Field02"} <= fields.keys(), "Missing field")
    check(root.find(".//Encryption") is None, "External data source")
    check(fields["Field01"].find("Barcode/Code128") is not None, "Missing Code 128")
    check(fields["Field02"].findtext("FldType") == "MergeField", "Missing plaintext")
    for name in ("1", "2", "4"):
        obj, = fields[name].findall("Data/Object")
        check(obj.get("Static") == "0" and obj.findtext("VarText/Prompt"),
              "Missing job prompt for field " + name)
    prefix = fields["1"].find("Data/Object")
    check(prefix.findtext("MaxNoOfChars") == "2" and prefix.find("FixedLen") is not None
          and prefix.find("VarText/Mask") is None, "Invalid two-character prefix")
    obj, = fields["5"].findall("Data/Object")
    check(fields["5"].findtext("FldType") == "CounterText" and obj.get("Static") == "0"
          and obj.findtext("DataType") == "4", "Wrong CIFF counter type")
    counter, = obj.findall("CounterText")
    check(counter.find("ParentCounter") is None and len(counter.findall("SubCnt")) == 1
          and counter.find("SubCnt").attrib == {"Significance": "0"}, "Counter must be local")
    check(counter.findtext("SubCnt/Prompt"), "Missing counter prompt")
    for path, want in (("Rollover", "0"), ("ResetOnSel", "PromptForValue"),
                       ("SubCnt/NoOfChars", "9"),
                       ("SubCnt/StartVal", "000000000"), ("SubCnt/EndVal", "999999999")):
        check(counter.findtext(path) == want, "Unexpected " + path)
    # CLARiSOFT omits unit step/repeat defaults. Rollover must be explicitly off.
    check(counter.findtext("PrnPerCnt", "1") == counter.findtext("SubCnt/StepSize", "1") == "1",
          "Expected one increment per print")
    defaults = ["[P", "00", "]", "16", "000000000"]
    for i, value in enumerate(defaults, 1):
        field = fields[str(i)]
        check(field.findtext("Data/Object/Default") == field.findtext("CalcData") == value,
              "Inconsistent source cache")
    for name in ("Field01", "Field02"):
        field = fields[name]
        objects = field.findall("Data/Object")
        check(all(len(o.findall("SrcField")) == 1 for o in objects) and
              [o.find("SrcField").get("SrcFieldName") for o in objects] == list("12345"),
              "Unexpected field bindings")
        check([o.findtext("Default") for o in objects] == defaults and
              field.findtext("CalcData") == "".join(defaults), "Inconsistent output cache")


def validate(raw):
    """Accept only the exact export used by the bundled Videojet bridge."""
    check(hashlib.sha256(raw).hexdigest() == AUTO_SHA256, "Unrecognized CLARiSOFT export")
    check(raw.startswith(codecs.BOM_UTF16_LE), "CIFF must be UTF-16LE with BOM")
    root = ET.fromstring(raw)
    check(root.tag == "ImageDesign" and root.get("Version") == "23", "Unexpected CIFF version")
    verify_layout(root)
    verify_fields(root)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("--out-dir", type=Path)
    args = parser.parse_args()
    output = (args.out_dir or args.original.parent) / NAME
    try:
        job = args.original.read_bytes()
        validate(job)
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
