#!/usr/bin/env python3
"""First-install-only weather assets through the authenticated G3 API.

Use a locally converted sense.pack. Never retry a mutating request blindly.
The MCU refuses any occupied NOR bank; no erase is exposed. Use external
power, stop album/camera and other resource/OTA jobs before installation.
"""
import argparse
import base64
import getpass
import os
import struct
import time
import zlib
from pathlib import Path
from backup_screen_boot import Device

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
    return device.command("screen.sense.get", {"passive": True} if passive else None)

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

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--url",required=True)
    ap.add_argument("--pack",type=Path,required=True)
    ap.add_argument("--confirm-install",action="store_true",required=True)
    args=ap.parse_args()
    data=args.pack.read_bytes()
    validate(data)
    if not os.environ.get("IOTCLOUD_AUTH"):
        os.environ["IOTCLOUD_AUTH"]="admin:"+getpass.getpass("G3 admin password: ")
    dev=Device(args.url)
    state=query(dev)
    if not state.get("supported"):
        raise RuntimeError("Update ESP32 then MCU to matching Sense installer firmware")
    if state.get("state")=="pending":
        state=wait(dev,state)
    if state.get("active"):
        raise RuntimeError("Existing install session active; inspect before continuing")
    crc=zlib.crc32(data)
    state=command(dev,"begin",{"header":b64(data[:16]),"crc32":crc})
    deadline=time.monotonic()+320
    while state["resource_state"]==7:
        if time.monotonic()>deadline:raise TimeoutError("blank scan timeout")
        print("Blank scan",state.get("scanned",0),"/",0x100000,flush=True)
        time.sleep(.65)
        state=query(dev)
        if state.get("state")=="pending":state=wait(dev,state)
    if state["resource_state"]!=6:
        raise RuntimeError("Bank is occupied or scan failed; no erase attempted: "+str(state))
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
    main()
