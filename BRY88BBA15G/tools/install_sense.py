#!/usr/bin/env python3
"""Weather assets through the authenticated G3 API.

Use a locally converted sense.pack. --confirm-replace explicitly requests
replacement in the MCU-owned bank. Never retry an uncertain mutation blindly.
Use external power and stop album/camera and other resource/OTA jobs first.
"""
import argparse
import base64
import getpass
import json
import os
import struct
import time
import zlib
from pathlib import Path

def b64(p):
    return base64.b64encode(p).decode()

def validate(data):
    if len(data)<36 or len(data)>0x100000:
        raise ValueError("pack size outside bank")
    magic,n,count,reserved=struct.unpack_from("<8sIHH",data)
    if magic!=b"IOTSNS01" or n!=len(data) or reserved or not 1<=count<=120:
        raise ValueError("invalid header")
    end=16+20*count
    previous=0
    for i in range(count):
        ident,w,h,codec,offset,length,crc=struct.unpack_from("<HHHHIII",data,16+20*i)
        if not previous<ident<=120 or not(1<=w<=480 and 1<=h<=480) or offset!=end or not length or offset+length>n:
            raise ValueError("invalid directory")
        raw=data[offset:offset+length]
        if codec==1:
            if length%4 or length>=w*h*3:
                raise ValueError("invalid RLE")
            out=bytearray()
            for j in range(0,length,4):
                if not raw[j] or len(out)+raw[j]*3>w*h*3:
                    raise ValueError("invalid run")
                out.extend(raw[j+1:j+4]*raw[j])
            raw=out
        elif codec!=0:
            raise ValueError("unknown codec")
        if len(raw)!=w*h*3 or zlib.crc32(raw)!=crc:
            raise ValueError("invalid pixel CRC")
        end=offset+length
        previous=ident
    if end!=n:
        raise ValueError("unexpected trailing data")

def query(device, passive=False):
    # Poll the existing receipt through a parameterless read-only endpoint.
    # Do not rely on MessagePack bool decoding for a passive flag.
    return device.command("screen.sense.receipt.get" if passive else "screen.sense.get")

def wait(device,receipt):
    deadline=time.monotonic()+25
    while time.monotonic()<deadline:
        state=query(device, passive=True)
        if state.get("session")!=receipt.get("session"):
            raise RuntimeError("MCU session changed")
        if state.get("request")!=receipt.get("request"):
            raise RuntimeError("request changed; inspect device before continuing")
        if state.get("state")=="complete" and state.get("code")==0:
            return state
        if state.get("state") in ("timeout","mcu_rejected"):
            raise RuntimeError(str(state))
        time.sleep(.06)
    raise TimeoutError("receipt uncertain; do not retry blindly")

def command(device,op,params=None):
    return wait(device,device.command("screen.sense."+op,params))

def sense_home_compatible(data):
    """Mirror the MCU's five-widget Sense homepage gate (SCN3)."""
    if len(data)!=9520 or data[:4]!=b"SCN3" or not 1<=data[8]<=8 or data[9]>32:
        raise ValueError("invalid SCN3 layout")
    if data[16]!=1:
        return False
    expected={(1,0,0,0,0,4,2,0), (5,6,0,0,2,4,1,0),
              (2,1,2,0,3,4,1,0), (4,1,0,0,4,4,1,0),
              (3,1,3,0,5,4,1,0)}
    actual=[]
    for i in range(data[9]):
        at=304+i*288
        ident,page,kind,binding,x,y,w,h,source=struct.unpack_from("<H8B",data,at)
        if page!=0:
            continue
        if data[at+83] or (kind==1 and data[at+82]):
            return False
        # The MCU ignores clock/weather binding.
        actual.append((ident,kind,binding if kind==1 else 0,x,y,w,h,source))
    return len(actual)==5 and set(actual)==expected

def read_layout(device):
    data=bytearray()
    revision=crc=None
    while len(data)<9520:
        part=device.command("screen.layout.get", {"offset":len(data),"limit":512})
        if part.get("total")!=9520 or part.get("offset")!=len(data):
            raise ValueError("unexpected layout chunk")
        if revision is None:
            revision,crc=part["revision"],part["crc"]
        if part["revision"]!=revision or part["crc"]!=crc:
            raise RuntimeError("layout changed during check")
        chunk=base64.b64decode(part["bytes"],validate=True)
        if not chunk or len(chunk)>min(512,9520-len(data)):
            raise ValueError("invalid layout chunk length")
        data.extend(chunk)
    if zlib.crc32(data)!=crc or struct.unpack_from("<I",data,4)[0]!=revision:
        raise ValueError("layout CRC or revision mismatch")
    return data

def preflight(device):
    state=query(device)
    if state.get("state")=="pending":
        state=wait(device,state)
    result={"sense":state}
    if state.get("supported"):
        result["sense_home_compatible"]=sense_home_compatible(read_layout(device))
    return result

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--url")
    ap.add_argument("--pack",type=Path)
    mode=ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--confirm-install",action="store_true")
    mode.add_argument("--confirm-replace",action="store_true",help="Explicitly replace a recognized Sense bank; old pack is erased")
    mode.add_argument("--check",action="store_true",help="Query capability and saved homepage; never write NOR")
    mode.add_argument("--validate-only",action="store_true",help="Validate a local pack without contacting the device")
    args=ap.parse_args()
    if (args.confirm_install or args.confirm_replace or args.validate_only) and not args.pack:
        ap.error("--pack is required")
    if not args.validate_only and not args.url:
        ap.error("--url is required")
    data=args.pack.read_bytes() if args.pack else None
    if data is not None:
        validate(data)
        print("Valid pack:",len(data),"bytes, CRC32",f"{zlib.crc32(data):08x}")
    if args.validate_only:
        return
    from backup_screen_boot import Device
    if not os.environ.get("IOTCLOUD_AUTH"):
        os.environ["IOTCLOUD_AUTH"]="admin:"+getpass.getpass("G3 admin password: ")
    dev=Device(args.url)
    if args.check:
        print(json.dumps(preflight(dev),indent=2,ensure_ascii=False))
        return
    state=query(dev)
    if not state.get("supported"):
        raise RuntimeError("Update ESP32 then MCU to matching Sense installer firmware")
    if state.get("state")=="pending":
        state=wait(dev,state)
    if state.get("active"):
        raise RuntimeError("Existing install session active; inspect before continuing")
    crc=zlib.crc32(data)
    params={"header":b64(data[:16]),"crc32":crc}
    if args.confirm_replace:
        if len(data)>0xff000:raise ValueError("pack exceeds journaled payload bank")
        params["replace"]=1
    state=command(dev,"begin",params)
    deadline=time.monotonic()+620
    while state["resource_state"]==7:
        if time.monotonic()>deadline:raise TimeoutError("blank scan timeout")
        print("Checking / erasing Sense bank",state.get("scanned",0),"/",0x100000,flush=True)
        time.sleep(.65)
        state=query(dev)
        if state.get("state")=="pending":state=wait(dev,state)
    if state["resource_state"]!=6:
        raise RuntimeError("Bank preparation failed; inspect the receipt before retrying: "+str(state))
    for offset in range(16,len(data),512):
        chunk=data[offset:offset+512]
        state=command(dev,"chunk",{"offset":offset,"bytes":b64(chunk)})
        if state.get("received")!=offset+len(chunk):
            raise RuntimeError("Unexpected receipt")
        if (offset-16)%8192==0:print("Uploaded",state["received"],"/",len(data),flush=True)
    state=command(dev,"commit")
    if state.get("resource_state")!=1 or state.get("crc")!=crc:
        raise RuntimeError("Commit not verified: "+str(state))
    print("Installed; CRC32:",f"{crc:08x}","bytes:",len(data))

if __name__=="__main__":
    try:
        main()
    except PermissionError as error:
        raise SystemExit(f"Authentication failed: {error}") from None
    except (RuntimeError, TimeoutError, OSError) as error:
        raise SystemExit(f"Sense installer stopped safely: {error}") from None
