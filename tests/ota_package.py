"""Offline release tests. Never read or replace the device signing key."""
import hashlib
from pathlib import Path
import sys
import unittest

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes, serialization as ser
from cryptography.hazmat.primitives.asymmetric import ec

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import release


class Package(unittest.TestCase):
    def setUp(self):
        self.key = ec.generate_private_key(ec.SECP256R1())
        public = self.key.public_key().public_bytes(ser.Encoding.DER, ser.PublicFormat.SubjectPublicKeyInfo)
        self.image = b"\xe9" + bytes(11) + b"\x09\x00" + bytes(1024) + b"GigiRadar-S3:42\0" + public

    def test_wire_format(self):
        data, build = release.package(self.key, self.image)
        self.assertEqual(len(data), len(self.image) + 128)
        self.assertEqual(build, 42)
        self.assertEqual(release.HEADER.unpack(data[:56]), (b"GigiRadar-S3-v1\0", 42, len(self.image), hashlib.sha256(data[128:]).digest()))
        signature = data[56:58+data[57]]
        verify = self.key.public_key().verify
        verify(signature, data[:56], ec.ECDSA(hashes.SHA256()))
        with self.assertRaises(InvalidSignature):
            verify(signature, data[:16]+b"*\x01"+data[18:56], ec.ECDSA(hashes.SHA256()))

    def test_reject_wrong_input(self):
        for image in (b"", self.image[:12]+b"\x00"+self.image[13:],self.image.replace(b":42", b":0"),self.image+bytes(0x640000)):
            with self.assertRaises(ValueError):
                release.package(self.key, image)
        with self.assertRaises(ValueError):
            release.package(ec.generate_private_key(ec.SECP256R1()), self.image)


if __name__ == "__main__":
    unittest.main()
