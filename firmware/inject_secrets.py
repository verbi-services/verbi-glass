# PlatformIO pre-build script: compiles the glasses' secrets in from ../keys/, so they live in
# files outside the source tree and never in a header.
#   keys/glass.key       a Verbi API key (vb_sk_…)
#   keys/wifi.txt        Wi-Fi networks, two lines each: name, then password (2.4 GHz networks only).
#                        Up to 3 networks, tried in this order; the first one in range is joined.
#   keys/openrouter.key  optional: an OpenRouter key for caption translation (first non-empty line, sk-or-…).
#                        Without it (and without keys/relay.txt) the build shows captions as heard only.
#   keys/mirror.txt      optional: a token of your own choosing (8 to 40 letters and digits). With it the
#                        firmware includes the prism mirror, and tools/mirror.py must present the same token.
import os

Import("env")  # noqa: F821  (provided by PlatformIO)

keys = os.path.join(env["PROJECT_DIR"], "..", "keys")  # noqa: F821

key = open(os.path.join(keys, "glass.key")).read().strip()
if not key.startswith("vb_sk_"):
    raise SystemExit("keys/glass.key does not hold a Verbi key")

lines = [l.rstrip("\r") for l in open(os.path.join(keys, "wifi.txt")).read().split("\n")]
while lines and not lines[-1]:
    lines.pop()
if len(lines) < 2 or not lines[0]:
    raise SystemExit("keys/wifi.txt needs a network name on line 1 and its password on line 2")
nets = [(lines[i], lines[i + 1]) for i in range(0, len(lines) - 1, 2) if lines[i]][:3]

or_path = os.path.join(keys, "openrouter.key")
or_key = next((l.strip() for l in open(or_path) if l.strip()), "") if os.path.exists(or_path) else ""
if or_key and not or_key.startswith("sk-or-"):
    raise SystemExit("keys/openrouter.key does not hold an OpenRouter key (first line, sk-or-…)")

# keys/relay.txt (optional): line 1 the relay's URL, line 2 the glasses' token. With it the glasses translate
# through relay/ instead of calling OpenRouter themselves (for a network that cannot reach OpenRouter).
tr_url, tr_auth = "https://openrouter.ai/api/v1/chat/completions", or_key
relay = os.path.join(keys, "relay.txt")
if os.path.exists(relay):
    r = [l.strip() for l in open(relay) if l.strip()]
    if len(r) >= 2:
        tr_url, tr_auth = r[0], r[1]
if not tr_auth:
    tr_url = ""
    print("inject_secrets: no keys/openrouter.key: this build shows captions as heard, without translation")

defines = [
    ("VERBI_KEY", env.StringifyMacro(key)),  # noqa: F821
    ("TR_URL", env.StringifyMacro(tr_url)),  # noqa: F821
    ("TR_AUTH", env.StringifyMacro(tr_auth)),  # noqa: F821
    ("OPENROUTER_KEY", env.StringifyMacro(or_key)),  # noqa: F821
    ("WIFI_COUNT", len(nets)),
]
for i, (ssid, pw) in enumerate(nets):
    defines.append((f"WIFI_SSID_{i}", env.StringifyMacro(ssid)))  # noqa: F821
    defines.append((f"WIFI_PASSWORD_{i}", env.StringifyMacro(pw)))  # noqa: F821
mirror = os.path.join(keys, "mirror.txt")
if os.path.exists(mirror):
    token = next((l.strip() for l in open(mirror) if l.strip()), "")
    if not (8 <= len(token) <= 40 and token.isascii() and token.isalnum()):
        raise SystemExit("keys/mirror.txt: the token must be 8 to 40 letters and digits")
    defines.append(("MIRROR_TOKEN", env.StringifyMacro(token)))  # noqa: F821
env.Append(CPPDEFINES=defines)  # noqa: F821
