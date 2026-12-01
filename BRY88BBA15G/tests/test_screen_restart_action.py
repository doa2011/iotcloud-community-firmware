import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class ScreenRestartActionTests(unittest.TestCase):
    def test_restart_is_advertised_and_dispatched(self):
        capabilities = (ROOT / "DAIKIN" / "src" / "commands.inc").read_text()
        handlers = (ROOT / "BRY88BBA15G" / "screen_commands.inc").read_text()
        self.assertIn('"screen.recovery.restart"', capabilities)
        self.assertIn('if(action=="screen.recovery.restart")', handlers)


if __name__ == "__main__":
    unittest.main()
