import copy
import importlib.util
import pathlib
import unittest

path = pathlib.Path(__file__).resolve().parents[1] / "tools/g3_miot_profile.py"
spec = importlib.util.spec_from_file_location("g3_miot_profile", path)
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)


class TestProfile(unittest.TestCase):
    def setUp(self):
        self.property = {"iid": 11, "type": "urn:miot-spec-v2:property:temperature:TEST:1",
                         "format": "float", "unit": "celsius",
                         "access": ["read", "notify"], "value-range": [-40, 85, 0.5]}
        self.service = {"iid": 101, "type": "urn:miot-spec-v2:service:environment:TEST:1",
                        "properties": [self.property]}
        self.product = {"type": "urn:miot-spec-v2:device:air-monitor:TEST:local-test:1",
                        "services": [self.service]}

    def test_profile(self):
        rows = gen.mapping(self.product)
        self.assertEqual(rows[0], ("Temperature",101,11,"Float",-40.0,85.0,0.5,True))
        self.assertIn("Field::Temperature,101,11,Format::Float", gen.header(rows))

    def test_duplicate(self):
        self.service["properties"].append(copy.deepcopy(self.property))
        with self.assertRaises(ValueError):
            gen.mapping(self.product)

    def test_units(self):
        self.property["unit"] = "fahrenheit"
        with self.assertRaises(ValueError):
            gen.mapping(self.product)

    def test_incompatible_tvoc(self):
        self.property["type"] = "urn:miot-spec-v2:property:tvoc-density:TEST:1"
        self.property["unit"] = "mg/m3"
        with self.assertRaises(ValueError):
            gen.mapping(self.product)

    def test_write_rejected(self):
        self.property["access"].append("write")
        with self.assertRaises(ValueError):
            gen.mapping(self.product)

    def test_integer_format(self):
        self.property["format"] = "int8"
        with self.assertRaises(ValueError):
            gen.mapping(self.product)

    def test_bad_range(self):
        self.property["value-range"] = [0, 100, 0]
        with self.assertRaises(ValueError):
            gen.mapping(self.product)
