#!/usr/bin/env python3
"""Weather assets through the authenticated G3 API.

Use a locally converted sense.pack. --confirm-replace explicitly requests
replacement in the MCU-owned bank. Never retry an uncertain mutation blindly.
Use external power and stop album/camera and other resource/OTA jobs first.
"""
import argparse
import base64
import getpass
import hashlib
import http.client
import json
import os
import struct
import time
import urllib.request
import urllib.error
import uuid
import zlib
from pathlib import Path

DEFAULT_CHUNK_SIZE = 512

def b64(p):
    return base64.b64encode(p).decode()

def validate(data):
    if len(data)<36 or len(data)>0x100000:
        raise ValueError("pack size outside bank")
    magic,n,count,reserved=struct.unpack_from("<8sIHH",data)
    if magic!=b"IOTSNS01" or n!=len(data) or reserved or not 1<=count<=120:
        raise ValueError("invalid header")
    end=16+20*count
    if end>n:raise ValueError("truncated directory")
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

class Device:
    """Standalone MessagePack client. Mutating requests are never retried."""
    def __init__(self,url,timeout=12,log=None):
        import msgpack
        self.msgpack=msgpack;self.url=url.rstrip("/");self.timeout=timeout;self.log=log
        self.headers={"Content-Type":"application/msgpack"}
        auth=os.environ.get("IOTCLOUD_AUTH")
        if auth:self.headers["Authorization"]="Basic "+b64(auth.encode())
        self.opener=urllib.request.build_opener(urllib.request.ProxyHandler({}))
    def record(self,action,params=None,state=None,error=None):
        if self.log is None:return
        event={"time":time.strftime("%Y-%m-%dT%H:%M:%S"),"action":action}
        if params:event["params"]={k:v for k,v in params.items() if k not in ("bytes","header")}
        if state is not None:event["receipt"]=state
        if error is not None:event["error"]=str(error)
        with self.log.open("a",encoding="utf-8") as f:f.write(json.dumps(event,ensure_ascii=False)+"\n")
    def command(self,action,params=None):
        read=action in ("screen.sense.receipt.get","screen.sense.get","screen.layout.get","screen.sense.preview.receipt.get")
        body=self.msgpack.packb({"request_id":uuid.uuid4().hex,"action":action,"params":params or {}},use_bin_type=True)
        req=urllib.request.Request(self.url+"/api/v1/command",body,self.headers)
        for attempt in range(3 if read else 1):
            try:
                with self.opener.open(req,timeout=self.timeout) as r:
                    reply=self.msgpack.unpackb(r.read(),raw=False)
                if reply.get("code") not in ("ok","accepted"):
                    raise RuntimeError(f"{action}: {reply.get('code')}")
                state=reply.get("data",{});self.record(action,params,state)
                return state
            except urllib.error.HTTPError as e:
                self.record(action,params,error=e)
                if e.code==401:raise PermissionError("HTTP 401; check admin credentials") from None
                if not read or e.code not in (502,503,504) or attempt==2:raise
            except (urllib.error.URLError,TimeoutError,ConnectionError,http.client.HTTPException) as e:
                self.record(action,params,error=e)
                if not read or attempt==2:raise
            time.sleep(.25*(attempt+1))
        raise RuntimeError("unreachable transport state")

def query(device, passive=False):
    return device.command("screen.sense.receipt.get" if passive else "screen.sense.get")

def wait(device,receipt,timeout=45,poll=.12):
    deadline=time.monotonic()+timeout
    state=receipt
    while True:
        if state.get("state")=="complete" and state.get("code")==0:
            return state
        if state.get("state")!="pending":
            raise RuntimeError("MCU receipt not complete: "+str(state))
        if time.monotonic()>=deadline:
            raise TimeoutError("receipt uncertain; inspect --status before retry")
        state=query(device,passive=True)
        if state.get("session")!=receipt.get("session") or state.get("request")!=receipt.get("request"):
            raise RuntimeError("MCU session/request changed; stop other clients")
        if state.get("state")=="pending":time.sleep(poll)

def command(device,op,params=None,timeout=45,poll=.12):
    return wait(device,device.command("screen.sense."+op,params),timeout,poll)

def fresh_status(device,timeout=45,poll=.12):
    # screen.sense.get can return a cached receipt for 500 ms. Wait out
    # that window before issuing a new MCU query. Pending requests must
    # settle first; a firmware timeout is recoverable only by a fresh query.
    prior=query(device,passive=True)
    if prior.get("state")=="pending":
        try:wait(device,prior,timeout,poll)
        except RuntimeError:
            settled=query(device,passive=True)
            if settled.get("session")!=prior.get("session") or settled.get("request")!=prior.get("request") or settled.get("state") not in ("timeout","mcu_rejected"):raise
    time.sleep(.60)
    state=query(device)
    if not state.get("supported"):raise RuntimeError("Sense capability unavailable; check MCU communication")
    state=wait(device,state,timeout,poll)
    if not state.get("available"):raise RuntimeError("No fresh MCU Sense receipt")
    return state

RESOURCE={0:"idle",1:"ready",2:"occupied / unknown data",3:"NOR I/O error",4:"MCU timeout",5:"invalid / cancelled",6:"transfer",7:"scan / erase"}
def same_transfer(state,crc,total,session=None):
    if session is not None and state.get("session")!=session:raise RuntimeError("MCU business session changed")
    if state.get("crc")!=crc or state.get("total")!=total:
        raise RuntimeError("Active transfer identity differs (size/CRC32); do not resume")
    if not isinstance(state.get("received"),int) or not 16<=state["received"]<=total:
        raise RuntimeError("Invalid acknowledged offset")
    return state["received"]

def upload(device,data,state,replace=False,resume=False,chunk_size=DEFAULT_CHUNK_SIZE,timeout=45,prepare_timeout=620,poll=.12,interval=.03):
    crc=zlib.crc32(data);total=len(data)
    if resume:
        if not state.get("active") or state.get("resource_state") not in (6,7):
            raise RuntimeError("No resumable live transfer; use --confirm-replace to start over")
        same_transfer(state,crc,total)
    else:
        if state.get("active"):raise RuntimeError("Previous transfer active; use --resume for the same file or --cancel")
        params={"header":b64(data[:16]),"crc32":crc}
        if replace:params["replace"]=1
        state=command(device,"begin",params,timeout,poll)
        same_transfer(state,crc,total)
    session=state["session"]
    deadline=time.monotonic()+prepare_timeout
    while state["resource_state"]==7:
        if time.monotonic()>=deadline:raise TimeoutError("bank scan/erase wait expired; inspect --status")
        print(f"Preparing bank: {state.get('scanned',0)}/1048576 bytes (scan/erase)",flush=True)
        time.sleep(.75)
        state=wait(device,query(device),timeout,poll)
        same_transfer(state,crc,total,session)
    if state["resource_state"]!=6 or not state.get("active"):
        raise RuntimeError("Bank preparation stopped: "+RESOURCE.get(state["resource_state"],str(state)))
    offset=same_transfer(state,crc,total,session);started=time.monotonic();initial=offset;last=0
    print(f"Writing from acknowledged offset {offset}/{total}, chunk={chunk_size}",flush=True)
    while offset<total:
        chunk=data[offset:offset+chunk_size];expected=offset+len(chunk)
        try:
            state=command(device,"chunk",{"offset":offset,"bytes":b64(chunk)},timeout,poll)
        except (TimeoutError,OSError,http.client.HTTPException,RuntimeError) as error:
            # A lost HTTP/MCU ACK does not imply a lost write. Obtain a
            # fresh query, never blindly resend or overwrite a chunk.
            print(f"Chunk receipt uncertain at {offset}: {error}; checking MCU",flush=True)
            state=fresh_status(device,timeout,poll)
            at=same_transfer(state,crc,total,session)
            if state.get("resource_state")!=6 or not state.get("active") or at not in (offset,expected):
                raise RuntimeError("Cannot safely reconcile chunk; inspect --status") from error
            if at==offset:
                raise RuntimeError("MCU has not acknowledged this chunk; run --resume explicitly") from error
        if same_transfer(state,crc,total,session)!=expected or state.get("resource_state")!=6:
            raise RuntimeError("Unexpected chunk receipt")
        offset=expected;now=time.monotonic()
        if now-last>=1 or offset==total:
            speed=(offset-initial)/max(now-started,.001)
            print(f"Uploaded {offset}/{total} ({100*offset/total:.1f}%) {speed/1024:.1f} KiB/s",flush=True);last=now
        if interval:time.sleep(interval)
    try:state=command(device,"commit",timeout=timeout,poll=poll)
    except (TimeoutError,OSError,http.client.HTTPException,RuntimeError):
        # Commit might have succeeded even if the response was lost.
        state=fresh_status(device,timeout,poll)
    if state.get("session")!=session or state.get("resource_state")!=1 or state.get("crc")!=crc or state.get("received")!=total or state.get("active"):
        raise RuntimeError("Commit not verified: "+str(state))
    print(f"Installed; CRC32 {crc:08x}, bytes {total}",flush=True)
    return state

def sense_home_compatible(data):
    """Mirror the MCU's five-widget Sense homepage gate (SCN3)."""
    if len(data)!=9520 or data[:4]!=b"SCN3" or not 1<=data[8]<=8 or data[9]>32:
        raise ValueError("invalid SCN3 layout")
    if data[16]!=1:
        return False
    expected={(1,0,0,0,0,4,2,0), (5,6,0,0,2,4,1,0),
              (2,1,0,0,3,4,1,0), (4,1,0,0,4,4,1,0),
              (3,1,0,0,5,4,1,0)}
    actual=[]
    for i in range(data[9]):
        at=304+i*288
        ident,page,kind,binding,x,y,w,h,source=struct.unpack_from("<H8B",data,at)
        if page!=0:
            continue
        if data[at+83] or (kind==1 and (data[at+82] or binding>4)):
            return False
        # Keep the MCU's fixed geometry while accepting supported local sensor
        # bindings (temperature through TVOC), matching sense_default_home().
        actual.append((ident,kind,0,x,y,w,h,source))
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

def build_parser():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--url")
    ap.add_argument("--pack",type=Path)
    mode=ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--confirm-install",action="store_true")
    mode.add_argument("--confirm-replace",action="store_true",help="Explicitly replace a recognized Sense bank; old pack is erased")
    mode.add_argument("--check",action="store_true",help="Query capability and saved homepage; never write NOR")
    mode.add_argument("--status",action="store_true",help="Read current resource status, no NOR writes")
    mode.add_argument("--resume",action="store_true",help="Resume an active matching file from the MCU-acknowledged offset")
    mode.add_argument("--cancel",action="store_true",help="Explicitly cancel an earlier transfer; does not restore old pack")
    ap.add_argument("--chunk-size",type=int,choices=(128,256,512),default=DEFAULT_CHUNK_SIZE)
    ap.add_argument("--http-timeout",type=float,default=12)
    ap.add_argument("--receipt-timeout",type=float,default=45)
    ap.add_argument("--prepare-timeout",type=float,default=620)
    ap.add_argument("--interval-ms",type=int,default=30)
    ap.add_argument("--log",type=Path,default=Path("sense-upload.jsonl"))
    mode.add_argument("--validate-only",action="store_true",help="Validate a local pack without contacting the device")
    return ap


def main():
    ap=build_parser()
    args=ap.parse_args()
    if not 1<=args.http_timeout<=60 or not 20<=args.receipt_timeout<=180 or not 30<=args.prepare_timeout<=1200 or not 0<=args.interval_ms<=500:
        ap.error("invalid timeout/interval")
    if (args.confirm_install or args.confirm_replace or args.resume or args.validate_only) and not args.pack:
        ap.error("--pack is required")
    if not args.validate_only and not args.url:
        ap.error("--url is required")
    data=args.pack.read_bytes() if args.pack else None
    if data is not None:
        validate(data)
        if len(data)>0xff000:raise ValueError("pack exceeds journaled payload bank (1044480 bytes)")
        print("Valid pack:",len(data),"bytes, CRC32",f"{zlib.crc32(data):08x}","SHA256",hashlib.sha256(data).hexdigest())
    if args.validate_only:
        return
    if not os.environ.get("IOTCLOUD_AUTH"):
        os.environ["IOTCLOUD_AUTH"]="admin:"+getpass.getpass("G3 admin password: ")
    dev=Device(args.url,args.http_timeout,args.log)
    if args.check:
        print(json.dumps(preflight(dev),indent=2,ensure_ascii=False))
        return
    state=fresh_status(dev,args.receipt_timeout)
    print("Current resource:",RESOURCE.get(state.get("resource_state"),"unknown"),json.dumps(state,ensure_ascii=False),flush=True)
    if args.status:return
    if args.cancel:
        state=command(dev,"cancel",timeout=args.receipt_timeout)
        print(json.dumps(state,indent=2,ensure_ascii=False));return
    upload(dev,data,state,replace=args.confirm_replace,resume=args.resume,
           chunk_size=args.chunk_size,timeout=args.receipt_timeout,
           prepare_timeout=args.prepare_timeout,interval=args.interval_ms/1000)

if __name__=="__main__":
    try:
        main()
    except PermissionError as error:
        raise SystemExit(f"Authentication failed: {error}") from None
    except (ValueError, RuntimeError, TimeoutError, OSError, http.client.HTTPException) as error:
        raise SystemExit(f"Sense installer stopped safely: {error}") from None
