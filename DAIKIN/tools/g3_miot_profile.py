#!/usr/bin/env python3
"""Generate G3 read-only MIoT application mapping from an authorized spec export.

No device identity, keys, binding implementation or third-party product data.
The input must be the developer's own authorized MIoT-Spec instance.
"""
import argparse
import json
import math
from pathlib import Path

FIELDS = {
    ("environment", "temperature"): ("Temperature", {"celsius"}),
    ("environment", "relative-humidity"): ("Humidity", {"percentage"}),
    ("environment", "co2-density"): ("CO2", {"ppm"}),
    ("environment", "pm2.5-density"): ("PM25", {"ug/m3", "μg/m3", "µg/m3"}),
    ("environment", "tvoc-density"): ("TVOC", {"ppb"}),
    ("battery", "battery-level"): ("Battery", {"percentage"}),
}
FORMATS = {"float":"Float","int8":"Int8","uint8":"UInt8","int16":"Int16",
           "uint16":"UInt16","int32":"Int32","uint32":"UInt32"}
LIMITS = {"int8":(-128,127),"uint8":(0,255),"int16":(-32768,32767),
          "uint16":(0,65535),"int32":(-16777216,16777216),"uint32":(0,16777216)}


def slug(urn, kind):
    parts = urn.split(":") if isinstance(urn, str) else []
    if len(parts) < 5 or parts[:3] != ["urn","miot-spec-v2",kind]:
        return None
    return parts[3]


def iid(value):
    if type(value) is not int or not 1 <= value <= 65535:
        raise ValueError("invalid instance ID")
    return value


def number(value):
    if type(value) not in (int,float) or not math.isfinite(value):
        raise ValueError("non-finite numeric range")
    # G3 sensor values are single precision. Reject extreme metadata.
    if abs(value) > 16777216:
        raise ValueError("range outside adapter precision")
    return float(value)


def mapping(spec):
    if not isinstance(spec, dict) or not slug(spec.get("type"), "device"):
        raise ValueError("MIoT-Spec device instance required")
    seen_ids, seen_fields, result = set(),set(),[]
    service_ids = set()
    for service in spec["services"]:
        siid = iid(service["iid"])
        if siid in service_ids:
            raise ValueError("duplicate service instance")
        service_ids.add(siid)
        service_name = slug(service.get("type"), "service")
        for prop in service.get("properties", []):
            piid = iid(prop["iid"])
            if (siid,piid) in seen_ids:
                raise ValueError("duplicate property instance")
            seen_ids.add((siid,piid))
            key = (service_name,slug(prop.get("type"),"property"))
            if key not in FIELDS:
                continue
            field, units = FIELDS[key]
            if field in seen_fields:
                raise ValueError("ambiguous sensor mapping: "+field)
            if "read" not in prop.get("access",[]) or "write" in prop.get("access",[]):
                raise ValueError("sensor property must be read-only: "+field)
            if prop.get("unit") not in units or prop.get("value-list"):
                raise ValueError("incompatible measurement unit or enumeration: "+field)
            fmt = prop.get("format")
            if fmt not in FORMATS:
                raise ValueError("unsupported numeric type: "+field)
            lo,hi,step = map(number, prop["value-range"])
            if hi < lo or step <= 0 or abs((hi-lo)/step-round((hi-lo)/step))>0.01:
                raise ValueError("invalid value range: "+field)
            if fmt in LIMITS:
                a,b = LIMITS[fmt]
                if not (a <= lo <= hi <= b and 0 < step <= b and
                        all(x.is_integer() for x in (lo,hi,step))):
                    raise ValueError("not representable by integer format: "+field)
            seen_fields.add(field)
            result.append((field,siid,piid,FORMATS[fmt],lo,hi,step,
                           "notify" in prop.get("access",[])))
    if not result:
        raise ValueError("no compatible read-only sensor properties")
    return result


def literal(v):
    return repr(v)+"f"


def header(rows):
    out=["#pragma once","#include \"g3_miot.h\"","namespace g3miot {",
         "inline Profile productProfile(){","  static const Property props[]={"]
    for field,siid,piid,fmt,lo,hi,step,notify in rows:
        out.append(f"    {{Field::{field},{siid},{piid},Format::{fmt},"
                   f"{literal(lo)},{literal(hi)},{literal(step)},{str(notify).lower()}}},")
    out += ["  };","  return {props,sizeof(props)/sizeof(props[0])};","}","}",""]
    return "\n".join(out)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("spec",type=Path)
    parser.add_argument("--output",type=Path,default=Path(__file__).resolve().parents[1]/"include/g3_miot_product.local.h")
    parser.add_argument("--authorized-product",action="store_true",
                        help="confirm the supplied spec is an authorized product instance")
    args=parser.parse_args()
    if not args.authorized_product:
        parser.error("confirm an authorized product instance")
    try:
        rows=mapping(json.loads(args.spec.read_text(encoding="utf-8")))
        args.output.write_text(header(rows),encoding="utf-8")
    except (OSError,ValueError,KeyError,TypeError,AttributeError,OverflowError) as err:
        parser.error(str(err))
    print(f"Mapped {len(rows)} read-only properties; no device identity or credentials generated")


if __name__=="__main__":
    main()
