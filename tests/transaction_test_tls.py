"""Generate a disposable TLS identity for transaction acceptance tests."""
import os
from pathlib import Path
import shutil
import subprocess


def configure_tls(directory):
    directory = Path(directory)
    openssl = shutil.which("openssl")
    if not openssl and os.name == "nt":
        root = Path(os.environ.get("LETO_OPENSSL_ROOT", "C:/msys64/clang64"))
        openssl = str(root / "bin/openssl.exe")
    if not openssl:
        raise RuntimeError("OpenSSL executable not found")
    conf = directory / "openssl-test.cnf"
    conf.write_text("[req]\ndistinguished_name=dn\nprompt=no\n[dn]\nCN=localhost\n",
                    encoding="ascii")
    env = {**os.environ, "OPENSSL_CONF": str(conf)}
    subprocess.run([openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-days", "1", "-keyout", str(directory / "key.pem"),
                    "-out", str(directory / "ca.pem"), "-subj", "/CN=localhost",
                    "-addext", "subjectAltName=IP:127.0.0.1"], env=env, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.environ.pop("LETO_TRANSPORT", None)
    os.environ.update(LETO_TLS_CERT=str(directory / "ca.pem"),
                      LETO_TLS_KEY=str(directory / "key.pem"),
                      LETO_TLS_CA=str(directory / "ca.pem"))
