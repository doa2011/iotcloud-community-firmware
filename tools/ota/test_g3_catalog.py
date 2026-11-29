import tempfile
import unittest
from pathlib import Path
import json
import hashlib
from g3_catalog import publish

class CatalogTest(unittest.TestCase):
    def test_publish_and_reject_reuse(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            mcu=root/"screen.bin"
            mcu.write_bytes(bytes(421888))
            p=publish(root/"site","dev",1,[("mcu","0.0.0-abcdef",mcu)])
            a=json.loads(p.read_text())["components"]["mcu"]
            self.assertEqual(a["sha256"],hashlib.sha256(mcu.read_bytes()).hexdigest())
            self.assertEqual((p.parent/a["url"]).read_bytes(),mcu.read_bytes())
            with self.assertRaises(ValueError):
                publish(root/"site","dev",1,[("mcu","0.0.0-abcdef",mcu)])
    def test_raw_download_only_and_invalid_size(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            raw=root/"g3.ota.bin.raw"
            raw.write_bytes(b"\xe9"+bytes(99))
            p=publish(root/"site","dev",1,[("esp32","1.0.0-abcdef",raw)])
            self.assertEqual(json.loads(p.read_text())["components"]["esp32"]["format"],"raw")
            with self.assertRaises(ValueError):
                publish(root/"site","dev",2,[("mcu","0.0.0-abcdef",raw)])
if __name__=="__main__": unittest.main()
