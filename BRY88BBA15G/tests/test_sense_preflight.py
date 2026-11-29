import importlib.util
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
        result=sense.wait(device,{"session":17,"request":4})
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
    def test_bad_revision(self):
        data=layout()
        data[4]=8
        with self.assertRaises(ValueError):
            sense.read_layout(Device(data))

if __name__=="__main__":
    unittest.main()
