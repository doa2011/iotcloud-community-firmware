import hashlib
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "ota"))
import publish_g3_catalog as sync


class G3McuReleaseValidationTests(unittest.TestCase):
    def fixture(self):
        image = b"\xff" * 421888
        commit = "a" * 40
        manifest = {
            "source": {"version": "0.0.0-aaaaaa", "commit": commit, "dirty": False},
            "target": "BRY88BBA15G-screen",
            "application_base": 0x14000,
            "application_limit": 0x67000,
            "size": len(image),
            "sha256": hashlib.sha256(image).hexdigest(),
            "installable": True,
        }
        release = {"tag_name": "screen-" + commit}
        return release, manifest, image

    def test_accepts_only_exact_installable_g3_image(self):
        release, manifest, image = self.fixture()
        self.assertEqual(sync.validate_mcu_release(release, manifest, image),
                         ("0.0.0-aaaaaa", "a" * 40, hashlib.sha256(image).hexdigest()))

    def test_rejects_non_installable_or_wrong_target(self):
        release, manifest, image = self.fixture()
        for changed in (dict(manifest, installable=False),
                        dict(manifest, target="other"),
                        dict(manifest, application_base=0),
                        dict(manifest, application_limit=0x66000)):
            with self.subTest(changed=changed), self.assertRaises(ValueError):
                sync.validate_mcu_release(release, changed, image)

    def test_rejects_digest_size_and_release_identity_mismatch(self):
        release, manifest, image = self.fixture()
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            sync.validate_mcu_release(release, dict(manifest, sha256="0" * 64), image)
        with self.assertRaisesRegex(ValueError, "421,888"):
            sync.validate_mcu_release(release, manifest, image[:-1])
        with self.assertRaisesRegex(ValueError, "commit"):
            sync.validate_mcu_release({"tag_name": "screen-" + "b" * 40}, manifest, image)


if __name__ == "__main__":
    unittest.main()
