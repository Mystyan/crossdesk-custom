# Fixed public signing material

These files give every custom build a stable signing identity. They are
committed to the public repository because this project cannot store GitHub
Actions secrets; treat them as public build keys, not as a security boundary.

- Android: `.github/signing/android/release.keystore`
  - alias: `crossdesk`
  - store/key password: `de45eb88be7be664af96719ec58aa3a1`
  - SHA-256 fingerprint: `5D:C2:9F:B7:55:C1:EC:7F:1D:13:E8:F6:61:7D:D0:C1:99:2C:B7:E8:08:1C:A5:0E:ED:6F:70:3E:B6:A7:8F:22`
- Windows: `.github/signing/windows/crossdesk-custom.pfx`
  - password: `37d5ebf2e5cec4252bfebe01cd106e96`
  - subject: `CN=CrossDesk Custom, O=CrossDesk, C=CN`, code-signing EKU
  - public certificate: `.github/signing/windows/crossdesk-custom.cer`

Windows builds sign the installer and executables with this certificate.
Because the certificate is self-signed, Windows still shows an unknown
publisher until the `.cer` is imported into "Trusted Root Certification
Authorities" / "Trusted Publishers" on the client. Android builds are signed
with the same fixed key on every run, so APK updates can be installed over a
previous custom build without uninstalling.

macOS, iOS and HarmonyOS still need vendor-issued certificates (Apple
Developer ID + notarization, Apple distribution profile, Huawei signing
profile). Those cannot be generated here without the corresponding accounts.
