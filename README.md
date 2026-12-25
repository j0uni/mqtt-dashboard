# MQTT Dashboard

See what your MQTT devices report, and how it changes. A native desktop app for home automation and
hobby projects, written in C++20 with Qt 6.

![A selected topic with its values, a graph and earlier messages](docs/screenshots/topics.png)

## Features

- Every topic in one list with its current value and how long ago it arrived
- For each topic: the latest value, what it was before, a graph and up to 100 earlier messages
- JSON messages shown as a table of names and values, with the changes marked
- A dashboard of the values you pin, including ON/OFF states
- A command line for sending messages, which completes topics and earlier values and says in plain
  words what will be sent
- Search in topic names and messages, and a pause button for reading without the screen moving
- Light and dark appearance, adjustable text size, and an example that needs no broker
- MQTT 3.1.1 over TCP or WebSocket, with optional TLS, a custom certificate authority and client
  certificates

## Download

Get the latest version from [Releases](https://github.com/j0uni/mqtt-dashboard/releases). Qt is included.

| System | File | To start |
|---|---|---|
| macOS 12 or later, Apple Silicon and Intel | `MQTT-Dashboard-macos-universal.zip` | Unpack and move **MQTT Dashboard** to Applications |
| Linux, 64-bit Intel or AMD | `MQTT-Dashboard-linux-x64.tar.gz` | Unpack and run `MQTT-Dashboard/bin/mqtt-dashboard` |
| Windows 10 or later, 64-bit | `MQTT-Dashboard-windows-x64.zip` | Unpack and run `mqtt-dashboard.exe` in `MQTT-Dashboard\bin` |

The downloads are not signed with a paid developer certificate, so the system warns the first time:

- **macOS:** open the app once, then go to **System Settings → Privacy & Security** and choose **Open
  Anyway**.
- **Windows:** choose **More info**, then **Run anyway**.

If the application does not start on Debian or Ubuntu, install the system libraries it uses:

```bash
sudo apt install libegl1 libgl1 libopengl0 libgbm1 libfontconfig1 libdbus-1-3 \
  libxcb-cursor0 libxcb-icccm4 libxcb-keysyms1 libxcb-shape0 libxcb-xkb1 libxkbcommon-x11-0
```

## Building from source

You need:

- CMake 3.25 or later and a C++20 compiler
- Qt 6.8 or later (Widgets, Network and Test)
- The `openssl` command, used only by the tests

Every change is built and tested on macOS, Linux and Windows. Daily use has been on macOS with Apple
Silicon only.

On macOS with [Homebrew](https://brew.sh):

```sh
brew install cmake qtbase
git clone https://github.com/j0uni/mqtt-dashboard.git
cd mqtt-dashboard
cmake -S . -B build
cmake --build build --parallel 4
build/bin/mqtt-dashboard
```

If CMake does not find Qt, add `-DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/platform` to the first `cmake`
command.

## Usage

To look around without a broker, choose **Example** and press **Open the example**. For your own broker,
choose **This computer** or **New connection**, fill in the address and press **Connect**. A connection
that works is remembered. Press **Save** to keep the password too. **More options** holds WebSocket, the
topics to follow, the client ID and certificates.

| To | Do this |
|---|---|
| Find a topic | Type in the search field, or just start typing while the topic list is active. |
| Follow a value | Open the topic and choose **Pin to dashboard**. |
| See what changed | Select an earlier message. Select it again to go back. |
| Send a message | Use the command line at the bottom, or choose **Send to this topic**. |
| Clear a stored value | Open the **…** menu of a topic. You confirm the topics first. |
| Keep your place | Pick a topic. It stays where it is while others come and go. Escape lets go of it. |
| Read without interruptions | Press **Pause**. New messages wait until you resume. |

### Sending messages

Press Command/Control + K to go to the command line. Type a topic, a space and the message:

```text
workshop/lights/bench ON
workshop/lights/bench --retain OFF
"living room/lamp" {"state": "ON", "brightness": 120}
```

![The command line suggesting earlier messages and options](docs/screenshots/command.png)

Tab accepts a suggestion, Enter sends, Shift + Enter starts a new line and the up arrow brings back
earlier commands. Options go between the topic and the message:

| Option | Meaning |
|---|---|
| `--retain` | The broker stores the message as the topic's latest value |
| `--confirm` | The broker confirms the message (QoS 1) |
| `--once` | The message is delivered exactly once (QoS 2) |
| `--empty` | Send an empty message. With `--retain`, this clears the stored value |

Sending messages and clearing stored values affect everyone who uses the broker, so check the topic
first.

![The dashboard with five pinned values](docs/screenshots/dashboard.png)

## Limitations

- MQTT 5 is not supported.
- Client keys must be unencrypted RSA or EC keys in PEM format. Certificate and key files must be
  between 128 and 16,384 bytes.
- Passwords are saved only on macOS, in Keychain. On other platforms, the rest of the connection is
  saved and the password is kept until you quit.
- Memory use is bounded: 8 MiB per message, 50,000 topics and groups, 192 MiB of encoded history,
  32 dashboard cards with 500 messages each, and 250,000 messages while paused.
- The macOS download uses Apple's TLS, which accepts a broker certificate only if it is meant for servers
  (`extendedKeyUsage=serverAuth`) and valid for at most 825 days. Certificates you made yourself may need
  to be remade.
- Only the first 64 KB of a message is shown. Copying gives all of it.
- A topic's history is also limited to 20,000 encoded bytes, so large messages leave fewer entries.
- Keychain access, client certificates and external brokers are not covered by the automated tests.

See [SECURITY.md](SECURITY.md) for security notes and how to report a problem.

## Development

```sh
ctest --test-dir build --parallel 4 --output-on-failure
```

The tests use temporary sockets on the local machine and need no broker. Options for the first `cmake`
command:

| Option | Default | Purpose |
|---|---|---|
| `ENABLE_SANITIZERS` | `OFF` | Build with AddressSanitizer and UndefinedBehaviorSanitizer |
| `WARNINGS_AS_ERRORS` | `OFF` | Treat compiler warnings as errors |

Set `SCREENSHOT_DIR` to an existing folder when running the tests to save pictures of the main screens
there.

| Path | Contents |
|---|---|
| `src/core.*` | Connection settings, history, topic filters, value parsing and the command syntax |
| `src/mqtt.*` | MQTT and WebSocket protocol client |
| `src/theme.*` | Colours, icons and shared controls |
| `src/setup.*` | Connections page |
| `src/window.*`, `src/live.cpp` | Main window and live updates |
| `src/topic_view.*` | Page of the selected topic |
| `src/charts.*` | Graphs and dashboard |
| `src/command.*` | Command line |
| `src/keychain.mm` | Password storage on macOS |
| `src/tests.cpp` | Tests |

Issues and pull requests are welcome. Format the code with `clang-format` and run the tests before
sending a change.

## Licence

MQTT Dashboard is available under the [MIT License](LICENSE). Some graph calculations follow
d3-array and d3-shape, see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
