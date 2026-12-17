# M5Stick-Yes

AI coding agents run tools on the host: shell commands, file edits, web
requests. Most agents ask for approval before a tool call runs. The
prompt appears on the host and is answered with a key press.

This device is a physical approval button for those prompts:

- The big button accepts the prompt; hold it down to deny.
- The side button jumps to the agent asking for user confirmation in
  Herdr, the herd terminal multiplexer and agent manager.

One press answers a prompt without reaching for the keyboard. The device
is generic: any application whose prompts are decided by one or two keys
can be driven the same way. The exact keys are listed under Key profiles.

Supported hardware:

- M5Stick-C Plus 1.1
- M5Stack StickS3

The stick appears as a Bluetooth keyboard named `M5Stick-Yes-XXXX`, with
`XXXX` derived from the BLE MAC so each stick has a unique name and
several can be paired to the same host at the same time. The screen shows
the battery level (also reported to the host over BLE), the Bluetooth
connection status and the active profile with its key hints.

Install from the browser: <https://oschwand.github.io/m5stick-yes/>, or
build from source (see Building).

Pair the stick from the host's Bluetooth settings. After re-flashing
firmware that changed the BLE name or pairing mode, remove the old entry
on the host and pair again.

## Key profiles

What the buttons send is not fixed in the firmware: it comes from a
`settings.json` file stored on the stick, holding any number of named
key profiles plus a few device settings. The default file ships two
profiles, `claude-herdr` and `crush-herdr`, which differ only in the big
button's short press:

| Input | Fires | Default |
|---|---|---|
| Big button, short press | on release | `enter` (claude-herdr) or `q`, which lands as `a` on an AZERTY host (crush-herdr) |
| Big button, long press | on release | `esc` |
| Big button, double press | on the second release | disabled |
| Side button, short press | on release | `ctrl+b`, `g`, `b`, `enter` (Herdr: jump to the agent asking for confirmation) |
| Side button, long press | on release | disabled |
| Side button, double press | on the second release | disabled |
| Side button, triple press | on the third release | switch to the next profile |

Every action fires when the button is released, never while it is held.
A press that follows the previous release within 350 ms counts as a
double (or triple) press, and holding the first press past 500 ms fires
the long press immediately. A gesture with an empty sequence in the
profile is disabled and sends nothing.

**Switching profiles:** a triple press on the side button cycles through
the profiles in the file. The screen inverts for a moment, a two-tone
chirp plays, and the new profile's name and key hints are shown. The
choice is remembered across reboots and re-flashes. Note that with more
than one profile, the side button's single press fires only after the
350 ms double-press window has passed.

### File format

```json
{
  "schema": 1,
  "power": {
    "screenoff": 5,
    "deepsleep": 15,
    "poweroff": 60
  },
  "beep": {
    "enabled": true,
    "freq": 3200,
    "duration": 60,
    "volume": 128
  },
  "screen": {
    "brightness": 16
  },
  "profiles": [
    {
      "name": "crush-herdr",
      "labels": { "short": "Accept", "long": "Deny", "side": "Next" },
      "front": {
        "short": [ { "key": "q" } ],
        "long": [ { "key": "esc" } ],
        "double": []
      },
      "side": {
        "short": [
          { "mods": [ "ctrl" ], "key": "b" },
          { "key": "g" },
          { "key": "b" },
          { "key": "enter" }
        ],
        "long": [],
        "double": []
      }
    }
  ]
}
```

- `profiles`: the named key profiles; the stick remembers the selected
  one and a fresh flash starts at the first. Up to 16 profiles, 16 steps
  per action and 4096 bytes per file.
- `front` and `side`: the big and the side button, each with a `short`,
  `long` and `double` sequence. An empty or missing sequence disables
  that gesture.
- Each step has a `key` and optional `mods`. A `key` is either a single
  character (`"q"`; uppercase auto-shifts) or a name: `enter`, `esc`,
  `backspace`, `tab`, `space`, `capslock`, `delete`, `insert`,
  `printscreen`, `home`, `end`, `pgup`, `pgdn`, `up`, `down`, `left`,
  `right`, `f1` to `f24`. A character names the key at its QWERTY
  position and the host's layout applies on top, so `"q"` lands as `a`
  on an AZERTY host. Mods: `ctrl`, `shift`, `alt`, `gui`, `altgr`,
  `rctrl`, `rshift`, `rgui`.
- `labels`: optional hint strings for the screen rows (`short`, `long`,
  `side`, up to 11 characters).
- `power`: the idle times in seconds — `screenoff` blanks the screen
  while the stick stays awake and connected (waking instantly on motion
  or a key press), `deepsleep` sleeps it until it is moved (a button
  press does not wake it; waking reboots the stick and hosts reconnect
  on their own within a few seconds), `poweroff` turns it off fully
  (only the power button or plugging USB revive it). `0` disables a
  stage.
- `beep`: the click feedback — `enabled`, `freq` in Hz, `duration` in
  ms, `volume` 0-255.
- `screen`: `brightness`, 0-100.

A file the stick cannot use — an unknown key or modifier name, a step
without a `key`, an out-of-range setting — is rejected as a whole: every
key is then disabled, the screen shows "no settings", and the `[cfg]`
line on the serial console names the problem.

### Changing the profiles

The easiest path is the flasher page's **Configuration** tab: edit the
file in the browser (the shipped default is preloaded) or load your own,
then write it. Only the settings partition is touched — the firmware,
the Bluetooth pairing and the remembered profile are left alone, and
the page validates the file before writing it.

The command-line path: edit `data/settings.json` in the repository and
upload it with `pio run -e <environment> -t uploadfs` (see Building).
Both `uploadfs` and a full browser re-flash rewrite the whole settings
partition, resetting the stick to whatever `data/settings.json` holds;
flashing the firmware alone leaves the settings in place. The Bluetooth
pairing survives all of these.

## Building

Requires PlatformIO. `pio run` builds both environments.

```sh
pio run                                # build both targets
pio run -e m5stick-c -t upload         # flash a C Plus (CP210x, /dev/ttyUSB0)
pio run -e m5stack-sticks3 -t upload   # flash a StickS3 (USB-CDC, /dev/ttyACM0)
pio run -e m5stick-c -t uploadfs       # write the settings image (same for StickS3)
```

Flash the firmware and the settings as **separate commands**. When `uploadfs`
appears among the targets of a single `pio run`, the espressif32 build swaps
the whole upload step into filesystem mode, so a combined
`pio run -t upload -t uploadfs` writes the settings image twice and never
updates the firmware.

## AI disclaimer

The firmware and documentation in this repository were entirely produced
with the assistance of AI coding agents, with manual engineering and
planning.

## License

MIT. See [LICENSE](LICENSE).
