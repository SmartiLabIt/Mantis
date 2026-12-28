[Home](../../README.md) · [Documentation](../README.md)

# totp - two-factor (TOTP) codes

Shows the six-digit two-factor codes of your accounts, like Google Authenticator, on the device. It
keeps a few accounts (a name and a base32 secret), saved on the device, and uses the real-time clock
for the time. Source: [`src/tools/totp/`](../../src/tools/totp/).

## How it works

Each account is a shared secret you get from a service when you turn on 2FA (the base32 string behind
its QR code). The device decodes it, and every 30 seconds computes the code with HMAC-SHA1 over the
current time (RFC 6238). The maths is in lib/MantisCore (`mantis_totp`), checked against the RFC 6238
test vectors (`test/test_totp`). The **clock must be set** (Modules -> Clock), since the
codes depend on the time.

The secrets are saved on the device (NVS). Add them from the console.

## Command `totp`

| Command | What it does |
|---------|--------------|
| `totp` | Shows the current code of each account, and the seconds left |
| `totp add <name> <secret>` | Adds an account (the secret is base32) |
| `totp del <name>` | Removes an account |
| `totp clear` | Removes all accounts |

```
mantis> totp add GitHub JBSWY3DPEHPK3PXP
  added GitHub
mantis> totp
  18 seconds left
  GitHub           123456
```

## Screen

**TOTP**, in the **Utilities** interface. A bar across the top counts down the seconds to the next
code; each account shows its name and its current code (two groups of three). The codes refresh every
second.

## Notes

The secret is the key to your second factor - keep it to accounts you own. The device only holds it
and shows the codes. See [responsible use](../responsible-use.md).
