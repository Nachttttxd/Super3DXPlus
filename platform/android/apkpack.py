#!/usr/bin/env python3
"""The APK's last steps in Python, with no Android SDK and no Java: aligning the files Android maps straight from the APK, and signing it with
APK Signature Scheme v2 (Android 7+; the app needs 9+). Used on the phone itself (Termux, docs/ANDROID_ON_DEVICE.md), where the SDK's zipalign,
apksigner and keytool would need a 200 MB Java; the PC build can use it too.

    python platform/android/apkpack.py sign <in.apk> <out.apk> <keystore>     align and sign (the keystore is made if it does not exist)
    python platform/android/apkpack.py verify <file.apk>                      check a v2 signature

The keystore is a PKCS#12 file (keytool's default since Java 9: a key made by keytool on a PC works here, and one made here works there), password
STORE_PASS, alias super3dx. Needs the `cryptography` package (Termux: pkg install python-cryptography)."""
import hashlib
import os
import struct
import sys
import zipfile

STORE_PASS = b"super3dxdebug"  # (platform/android/build_apk.py STORE_PASS)
ALIAS = "super3dx"
SIG_RSA_PKCS1_SHA256 = 0x0103
V2_ID = 0x7109871A
CHUNK = 1 << 20
PAGE = 16384  # (the native libraries: 16 KB pages, which also suits 4 KB ones)


# ---------------------------------------------------------------------------------------------------------------------------- the key
def load_or_make_key(path, say=print):
    """(private key, certificate DER) from the keystore at path, made first if it does not exist"""
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import rsa
    from cryptography.hazmat.primitives.serialization import pkcs12
    if os.path.isfile(path):
        key, cert, _ = pkcs12.load_key_and_certificates(open(path, "rb").read(), STORE_PASS)
        if key is None or cert is None:
            raise SystemExit("the keystore %s has no key in it" % path)
        return key, cert.public_bytes(serialization.Encoding.DER)
    import datetime
    from cryptography import x509
    from cryptography.x509.oid import NameOID
    say("making a signing key (%s): keep it, an update only installs over an app signed with the same key" % path)
    key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "Super3DX debug")])
    now = datetime.datetime.now(datetime.timezone.utc)
    cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key())
            .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=1))
            .not_valid_after(now + datetime.timedelta(days=10000)).sign(key, hashes.SHA256()))
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    data = pkcs12.serialize_key_and_certificates(ALIAS.encode(), key, cert, None, serialization.BestAvailableEncryption(STORE_PASS))
    with open(path, "wb") as f:
        f.write(data)
    return key, cert.public_bytes(serialization.Encoding.DER)


# ------------------------------------------------------------------------------------------------------------------------- aligning
def _align_extra(offset, name, align):
    """an extra field (zipalign's 0xD935) that puts a stored entry's data, after a local header at offset, on an `align` boundary"""
    base = offset + 30 + len(name.encode("utf-8"))
    pad = (-(base + 6)) % align
    return struct.pack("<HHH", 0xD935, 2 + pad, align) + b"\0" * pad


def realign(src, dst, keep=None):
    """a copy of the zip src with each stored file's data aligned: native libraries on 16 KB, the rest on 4 bytes (resources.arsc must be: an app
    for Android 11+ will not install otherwise). keep(name) -> False leaves an entry out."""
    with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, "w") as zout:
        for info in zin.infolist():
            if keep and not keep(info.filename):
                continue
            data = zin.read(info.filename)
            out = zipfile.ZipInfo(info.filename, date_time=info.date_time)
            out.compress_type = info.compress_type
            out.external_attr = info.external_attr
            out.create_system = info.create_system
            if info.compress_type == zipfile.ZIP_STORED:
                align = PAGE if info.filename.endswith(".so") else 4
                out.extra = _align_extra(zout.start_dir, info.filename, align)
            zout.writestr(out, data)


def add_aligned(z, path, arcname, stored, align=4, level=6):
    """write a file into an open zip (mode "w" or "a"): stored ones aligned, others deflated"""
    info = zipfile.ZipInfo(arcname, date_time=(2020, 1, 1, 0, 0, 0))
    info.external_attr = 0o644 << 16
    if stored:
        info.compress_type = zipfile.ZIP_STORED
        info.extra = _align_extra(z.start_dir, arcname, align)  # (where zipfile writes the next local header)
    else:
        info.compress_type = zipfile.ZIP_DEFLATED
        info._compresslevel = level
    with open(path, "rb") as f, z.open(info, "w", force_zip64=os.path.getsize(path) > 0x7FFF0000) as w:
        for b in iter(lambda: f.read(1 << 20), b""):
            w.write(b)


# -------------------------------------------------------------------------------------------------------------------------- signing
def _lp(b):
    return struct.pack("<I", len(b)) + b


def _eocd(data):
    """(offset of the end of central directory record, central directory offset, its size)"""
    i = data.rfind(b"PK\x05\x06", max(0, len(data) - 65557))
    if i < 0:
        raise SystemExit("not a zip file")
    size, off = struct.unpack_from("<II", data, i + 12)
    if off == 0xFFFFFFFF:
        raise SystemExit("a ZIP64 central directory: the APK is too big to sign this way")
    return i, off, size


def _digest(sections):
    """APK Signature Scheme v2's content digest (SHA-256) of the sections, 1 MB chunks"""
    chunks = []
    for s in sections:
        for i in range(0, len(s), CHUNK):
            c = s[i:i + CHUNK]
            h = hashlib.sha256(b"\xa5" + struct.pack("<I", len(c)))
            h.update(c)
            chunks.append(h.digest())
    return hashlib.sha256(b"\x5a" + struct.pack("<I", len(chunks)) + b"".join(chunks)).digest()


def sign(src, dst, keystore, say=print, aligned=False):
    """dst: src aligned (unless it is already: aligned=True, as add_aligned writes) and signed (v2). The file is mapped, not read in."""
    import mmap
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import padding
    key, cert = load_or_make_key(keystore, say)
    tmp = None
    if not aligned:
        tmp = dst + ".aligned"
        realign(src, tmp)
        src = tmp
    f_in = open(src, "rb")
    data = mmap.mmap(f_in.fileno(), 0, access=mmap.ACCESS_READ)
    e, cd_off, cd_size = _eocd(data)
    if cd_off + cd_size != e:
        raise SystemExit("the zip has something between its central directory and its end: cannot sign it")
    mv = memoryview(data)
    entries, cd, eocd = mv[:cd_off], bytes(mv[cd_off:e]), bytes(mv[e:])
    digest = _digest([entries, memoryview(cd), memoryview(eocd)])
    signed = _lp(_lp(struct.pack("<I", SIG_RSA_PKCS1_SHA256) + _lp(digest))) + _lp(_lp(cert)) + _lp(b"")
    sig = key.sign(signed, padding.PKCS1v15(), hashes.SHA256())
    pub = key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
    signer = _lp(signed) + _lp(_lp(struct.pack("<I", SIG_RSA_PKCS1_SHA256) + _lp(sig))) + _lp(pub)
    value = _lp(_lp(signer))
    pair = struct.pack("<Q", 4 + len(value)) + struct.pack("<I", V2_ID) + value
    size = len(pair) + 8 + 16  # (the size counts the pairs, the size again and the magic)
    block = struct.pack("<Q", size) + pair + struct.pack("<Q", size) + b"APK Sig Block 42"
    eocd = eocd[:16] + struct.pack("<I", cd_off + len(block)) + eocd[20:]
    with open(dst + ".part", "wb") as f:
        for i in range(0, cd_off, 1 << 24):
            f.write(entries[i:min(cd_off, i + (1 << 24))])
        f.write(block)
        f.write(cd)
        f.write(eocd)
    del entries, mv
    data.close()
    f_in.close()
    if tmp:
        os.remove(tmp)
    os.replace(dst + ".part", dst)
    return dst


def verify(path):
    """True if path carries a v2 signature whose digest and signature match its contents (what Android checks; not the certificate's trust)"""
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes
    from cryptography.hazmat.primitives.asymmetric import padding
    import mmap
    f_in = open(path, "rb")
    data = mmap.mmap(f_in.fileno(), 0, access=mmap.ACCESS_READ)
    e, cd_off, cd_size = _eocd(data)
    if data[cd_off - 16:cd_off] != b"APK Sig Block 42":
        return False
    size = struct.unpack_from("<Q", data, cd_off - 24)[0]
    start = cd_off - size - 8
    pairs = data[start + 8:cd_off - 24]
    p = 0
    while p < len(pairs):
        n = struct.unpack_from("<Q", pairs, p)[0]
        pid = struct.unpack_from("<I", pairs, p + 8)[0]
        if pid == V2_ID:
            v = pairs[p + 12:p + 8 + n]
            signer = v[8:8 + struct.unpack_from("<I", v, 4)[0]]
            sd_len = struct.unpack_from("<I", signer, 0)[0]
            signed = signer[4:4 + sd_len]
            q = 4 + sd_len
            sigs = signer[q + 4:q + 4 + struct.unpack_from("<I", signer, q)[0]]
            sig = sigs[4 + 4 + 4:]
            sig = sig[:struct.unpack_from("<I", sigs, 8)[0]]
            dig = signed[4 + 4 + 4 + 4:]
            dig = dig[:struct.unpack_from("<I", signed, 12)[0]]
            certs = signed[4 + struct.unpack_from("<I", signed, 0)[0]:]
            cert = x509.load_der_x509_certificate(certs[8:8 + struct.unpack_from("<I", certs, 4)[0]])
            try:
                cert.public_key().verify(sig, signed, padding.PKCS1v15(), hashes.SHA256())
            except Exception:
                return False
            eocd = data[e:16 + e] + struct.pack("<I", start) + data[e + 20:]
            mv = memoryview(data)
            ok = _digest([mv[:start], mv[cd_off:e], memoryview(eocd)]) == dig
            del mv
            return ok
        p += 8 + n
    return False


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[:1] == ["sign"] and len(a) == 4:
        sign(a[1], a[2], a[3])
        print("signed", a[2])
    elif a[:1] == ["verify"] and len(a) == 2:
        ok = verify(a[1])
        print("v2 signature:", "good" if ok else "BAD or missing")
        sys.exit(0 if ok else 1)
    else:
        sys.exit(__doc__)
