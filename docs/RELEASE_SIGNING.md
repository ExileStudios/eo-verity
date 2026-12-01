# Signing and notarizing the macOS packages

The macOS packages (`eo-verity-VERSION-server-macos-arm64.tar.gz`, `eo-verity-VERSION-tools-macos-arm64.tar.gz`) are
built, signed and notarized by `.github/workflows/release-macos.yml` on GitHub's macOS runner. No Mac is needed: the
identity and the API key below are made on Windows and stored as repository secrets. This page is for the
repository's owner, written here as `<Your Name>` and team `<TEAMID>`.

The job signs every program with the Developer ID Application identity (hardened runtime, secure timestamp), submits
each tarball's programs to Apple's notary service with `xcrun notarytool submit --wait`, and checks them with
`codesign --verify --strict` and Gatekeeper (`spctl`). Command-line programs cannot be stapled, so nothing is:
Gatekeeper asks Apple's service online the first time a program runs. Without the secrets the job says so and
uploads the packages unsigned.

The macOS tools package's faces (`fonts/*.eofont`) come from the Windows release; they are not drawn on macOS or in
CI, because GDI on GitHub's Windows runner draws other bytes. The job downloads the Windows tools package of this
version's release, or of the latest release before this one is published, and checks it against that release's
`SHA256SUMS`. `verity-release fonts OUT --faces DIR` then accepts the faces only if they are exactly the ones
`tools/release/faces.sha256` lists. With no release published, the job fails; it never skips the tools package. When
a version changes a face, publish its Windows release first, then run the workflow.

## 1. The Developer ID Application certificate, on Windows

Only the Apple Developer account's **Account Holder** can create Developer ID certificates. Everything below runs in
PowerShell with OpenSSL (Git for Windows has one: `C:\Program Files\Git\usr\bin\openssl.exe`). Work in a folder only
you can read, such as `$HOME\signing`.

1. Make the private key and the certificate signing request:

       openssl genrsa -out developer-id.key 2048
       openssl req -new -key developer-id.key -out developer-id.csr `
         -subj "/emailAddress=<you@example.org>/CN=<Your Name>/C=<CC>"

2. At [developer.apple.com](https://developer.apple.com/account/resources/certificates/list), Certificates, **+**:
   choose **Developer ID Application**, the **G2 Sub-CA** profile, upload `developer-id.csr`, and download the
   certificate (`developerID_application.cer`).
3. Download Apple's intermediate, **Developer ID - G2** (`DeveloperIDG2CA.cer`), from
   [apple.com/certificateauthority](https://www.apple.com/certificateauthority/).
4. Convert both to PEM and build the `.p12`. macOS's `security import` reads the legacy PKCS#12 encryption, so ask
   OpenSSL 3 for it (`-legacy`; OpenSSL 1.1.1 writes it by default):

       openssl x509 -inform DER -in developerID_application.cer -out developer-id.pem
       openssl x509 -inform DER -in DeveloperIDG2CA.cer -out developer-id-g2.pem
       $password = [Convert]::ToBase64String([Security.Cryptography.RandomNumberGenerator]::GetBytes(24))
       openssl pkcs12 -export -legacy -inkey developer-id.key -in developer-id.pem -certfile developer-id-g2.pem `
         -name "Developer ID Application: <Your Name> (<TEAMID>)" -out developer-id.p12 -passout "pass:$password"
       Set-Content -NoNewline -Path developer-id.p12.password -Value $password

   Check it: `openssl pkcs12 -legacy -in developer-id.p12 -nokeys -passin "pass:$password" | Select-String subject`
   shows the certificate and the intermediate.

## 2. The App Store Connect API key

In [App Store Connect](https://appstoreconnect.apple.com/access/integrations/api), **Users and Access**,
**Integrations**, **App Store Connect API**, **Team Keys**: generate a key with the **Developer** role (enough for
notarytool). Note the **Key ID** and the **Issuer ID** shown above the list, and download `AuthKey_<KEYID>.p8`. Apple
lets you download it once.

## 3. The repository secrets

On GitHub, the repository's **Settings**, **Secrets and variables**, **Actions**, **New repository secret**, one per
name. Each PowerShell line below puts the value on the clipboard (base64 on one line, no line break); paste it:

- `MACOS_CERT_P12_BASE64`:

      [Convert]::ToBase64String([IO.File]::ReadAllBytes("$PWD\developer-id.p12")) | Set-Clipboard

- `MACOS_CERT_PASSWORD`: `Get-Content -Raw developer-id.p12.password | Set-Clipboard`
- `ASC_KEY_ID`: the Key ID. `ASC_ISSUER_ID`: the Issuer ID.
- `ASC_KEY_P8_BASE64`:

      [Convert]::ToBase64String([IO.File]::ReadAllBytes("$PWD\AuthKey_<KEYID>.p8")) | Set-Clipboard

- `MACOS_KEYCHAIN_PASSWORD`: optional; the job makes a random one when it is not set.

The workflow reads them only through `env:` in the steps that use them, masks what it derives from them, and puts
the identity in a keychain made for the run and deleted at its end. With GitHub's CLI instead of the web page:

    $p12 = [Convert]::ToBase64String([IO.File]::ReadAllBytes("$PWD\developer-id.p12"))
    gh secret set MACOS_CERT_P12_BASE64 --body $p12

## 4. What to keep offline, and revoking

- Keep `developer-id.key`, `developer-id.p12`, its password and `AuthKey_<KEYID>.p8` offline (an encrypted drive or
  a password manager), never in the repository or a shared folder. The `.csr`, `.cer` and `.pem` files are public.
- After the secrets are set, delete the working copies you do not keep.
- A leaked identity: revoke the certificate at developer.apple.com (Certificates, the certificate, **Revoke**), make
  a new one by section 1, replace `MACOS_CERT_P12_BASE64` and `MACOS_CERT_PASSWORD`, and publish newly signed
  packages: Gatekeeper may refuse programs signed with a revoked certificate.
- A leaked API key: revoke it in App Store Connect (the key, **Revoke**), generate another, and replace `ASC_KEY_ID`
  and `ASC_KEY_P8_BASE64`.
- Removing a secret from the repository turns signing off: the next run uploads unsigned packages and says so.
