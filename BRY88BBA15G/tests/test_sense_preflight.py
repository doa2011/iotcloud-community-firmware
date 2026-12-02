import importlib.util
import inspect
from pathlib import Path
import struct
import unittest
import base64
import zlib

spec=importlib.util.spec_from_file_location("install_sense",Path(__file__).resolve().parents[1]/"tools"/"install_sense.py")
sense=importlib.util.module_from_spec(spec)
spec.loader.exec_module(sense)

def layout():
    data=bytearray(9520)
    data[:4]=b"SCN3"
    struct.pack_into("<I",data,4,7)
    data[8:10]=bytes((6,5))
    data[16]=1
    items=[(1,0,0,0,0,0,4,2,0),(5,0,6,0,0,2,4,1,0),
           (2,0,1,2,0,3,4,1,0),(4,0,1,0,0,4,4,1,0),(3,0,1,3,0,5,4,1,0)]
    for i,item in enumerate(items):
        struct.pack_into("<H8B",data,304+288*i,*item)
    return data

class Device:
    def __init__(self,data):
        self.data=data
    def command(self,action,params=None):
        assert action in ("screen.sense.get","screen.sense.receipt.get","screen.layout.get")
        if action=="screen.sense.get":
            return {"supported":True,"state":"complete"}
        at=params["offset"]
        return {"total":len(self.data),"offset":at,"revision":7,
                "crc":zlib.crc32(self.data),"bytes":base64.b64encode(self.data[at:at+params["limit"]]).decode()}

class ReceiptDevice:
    def __init__(self):
        self.calls=[]
    def command(self,action,params=None):
        self.calls.append((action,params))
        if action=="screen.sense.get":
            return {"supported":True,"state":"pending","session":17,"request":4}
        if action=="screen.sense.receipt.get":
            assert params is None
            return {"supported":True,"state":"complete","code":0,"session":17,"request":4}
        raise AssertionError(action)

class SenseCheck(unittest.TestCase):
    def test_wait_uses_parameterless_receipt_endpoint(self):
        device=ReceiptDevice()
        result=sense.wait(device,{"session":17,"request":4,"state":"pending"})
        self.assertEqual(result["state"],"complete")
        self.assertEqual(device.calls,[("screen.sense.receipt.get",None)])
    def test_home(self):
        data=layout()
        self.assertTrue(sense.preflight(Device(data))["sense_home_compatible"])
        data[304+8]=1
        self.assertFalse(sense.preflight(Device(data))["sense_home_compatible"])
    def test_hidden(self):
        data=layout()
        data[304+83]=1
        self.assertFalse(sense.sense_home_compatible(data))
    def test_home_accepts_supported_local_sensor_rebindings(self):
        data=layout()
        data[304+288*2+4]=1  # temperature -> humidity
        data[304+288*3+4]=4  # temperature -> TVOC
        self.assertTrue(sense.sense_home_compatible(data))
        data[304+288*2+4]=5  # formaldehyde is not a supported Sense slot
        self.assertFalse(sense.sense_home_compatible(data))
    def test_bad_revision(self):
        data=layout()
        data[4]=8
        with self.assertRaises(ValueError):
            sense.read_layout(Device(data))

class UploadTests(unittest.TestCase):
    def test_default_chunk_size_is_512(self):
        self.assertEqual(sense.DEFAULT_CHUNK_SIZE,512)
        args=sense.build_parser().parse_args(["--validate-only","--pack","unused.pack"])
        self.assertEqual(args.chunk_size,512)
        self.assertEqual(inspect.signature(sense.upload).parameters["chunk_size"].default,512)

    class Mock:
        def __init__(self,data):
            self.data=data;self.crc=zlib.crc32(data);self.offset=16;self.request=0
            self.calls=[];self.active=True;self.resource=6;self.lost=False
        def state(self):
            return {"supported":True,"available":True,"state":"complete","code":0,"session":17,"request":self.request,
                    "resource_state":self.resource,"active":self.active,"received":self.offset,"total":len(self.data),"crc":self.crc}
        def command(self,action,params=None):
            self.calls.append((action,params));self.request+=1
            if action=="screen.sense.chunk":
                assert params["offset"]==self.offset
                self.offset+=len(base64.b64decode(params["bytes"]))
                if not self.lost:self.lost=True;raise TimeoutError("lost ACK")
            elif action=="screen.sense.commit":self.active=False;self.resource=1
            elif action not in ("screen.sense.get","screen.sense.receipt.get"):raise AssertionError(action)
            return self.state()
    def test_resume_after_lost_ack_never_repeats_chunk(self):
        from unittest.mock import patch
        d=self.Mock(bytes(600))
        with patch.object(sense.time,"sleep"):
            final=sense.upload(d,d.data,d.state(),resume=True,chunk_size=256,interval=0)
        self.assertEqual(final["resource_state"],1)
        self.assertEqual([p["offset"] for a,p in d.calls if a=="screen.sense.chunk"],[16,272,528])
    def test_resume_identity_mismatch(self):
        d=self.Mock(bytes(600))
        with self.assertRaises(RuntimeError):sense.upload(d,bytes([1])*600,d.state(),resume=True)
        self.assertEqual(d.calls,[])
    def test_complete_receipt_no_extra_query(self):
        d=self.Mock(bytes(600));self.assertEqual(sense.wait(d,d.state()),d.state());self.assertEqual(d.calls,[])
    def test_truncated_directory(self):
        with self.assertRaises(ValueError):sense.validate(struct.pack("<8sIHH",b"IOTSNS01",36,120,0)+bytes(20))
if __name__=="__main__":
    unittest.main()
