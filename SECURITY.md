# Security

## Reporting a vulnerability

Report it privately — do not open a public issue.

Email **security@klamsy.app** with what you found, how to reproduce it, and what an attacker
could do with it. You can also report through GitHub's private vulnerability reporting on this
repository.

What happens next:

1. We acknowledge the report within 7 days.
2. We check it and tell you whether we treat it as a vulnerability, and how and when we plan
   to fix it.
3. We keep it private until a fixed version is published, and agree with you when to make it
   public. We credit you, unless you prefer not.

## Check that your copy is genuine

Anyone can rebuild Klamsy from this source and hand the APK around, with changes you cannot
see. Install Klamsy only from this repository's Releases page (or a store listing that the
Releases page links to). Every release lists the SHA-256 of the APK and of the certificate it is
signed with. To check a downloaded APK with the Android SDK's `apksigner`:

```sh
apksigner verify --print-certs klamsy-<version>.apk
```

The line `Signer #1 certificate SHA-256 digest` must match the certificate SHA-256 in the
release notes. Android also refuses to update an installed Klamsy with an APK signed by another
key; if it asks you to uninstall first, stop and check where the APK came from.

## Scope

The app in this repository: the Android and desktop builds, model pack loading and the annotation
export. Cloud models and **Send images** pass photos to Roboflow, Hugging Face or your own server;
report problems with those services to them.

Wrong or missed recognitions are not security vulnerabilities, but tell us about them in an
issue, and do not rely on the app for decisions where a wrong answer can hurt someone.
