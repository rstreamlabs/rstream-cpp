# WebTTY with the C++ SDK

WebTTY lets an operator open a terminal or run a command on a remote
machine. The native server runs the process under a configured operating
system account. The client carries terminal input and output, and can verify
the server's endpoint identity before sending terminal data.

## Run a local command

Use the client and server from [the native utilities](012-command-line-tools.md#obtain-the-tools)
on the same machine. To build these two executables after configuring the
checkout, run:

```sh
cmake --build --preset conan-debug --target rstream-webtty-client rstream-webtty-server
```

On macOS or Linux, find them in `bin/webtty/bin/client/` and
`bin/webtty/bin/server/` inside the build directory. On Windows with MSVC,
use the executables under the build directory's `bin/`. Run each command
using that executable path or add the appropriate directory to the
terminal's path.

This test binds to loopback, runs under your current account and uses direct
plain WebTTY. Use a shell without WebTTY token or identity overrides.

```sh
rstream-webtty-server --uri 127.0.0.1:6002 --transport plain --allow-unauthenticated
```

In a second terminal, run:

```sh
rstream-webtty-client --uri 127.0.0.1:6002 --transport plain -- whoami
```

The command prints the account running the server. On a host with PTY
support, omit `-- whoami` to open an interactive shell and enter `exit`
to close it. Stop the server with Ctrl+C. Before letting other machines reach it, choose a trusted deployment.

## Choose how the terminal is reached

| Mode | When to use it |
| --- | --- |
| Direct plain or WebSocket | A native client connects to a known listener. Protect direct WebSocket with a bearer token, and configure endpoint identities for end-to-end protection. |
| Lightweight tunnel | Start the server with a configured Engine context. A plain tunnel is private. WebSocket can use private dialing or a published endpoint if the project permits it. |
| Registered server | An authorized operator enrolls the server and approves workspace-managed devices. Use the [registered server workflow](https://rstream.io/docs/webtty/registered-servers). |

The C++ tools support plain and WebSocket connections. Use the reference
Go implementation for WebTransport. Network or Engine admission controls
who can reach the server. WebTTY endpoint trust controls who can exchange
terminal content.

## End-to-end encryption

Choose an endpoint identity on each host and exchange the public
identities over a trusted channel. Keep each private file on its owner’s
host. Use `--identity-file` to load a single identity or a versioned
WebTTY keyring. The current generation must be valid at load time.

| Server encryption key | Session key protection | Terminal data |
| --- | --- | --- |
| X-Wing | Hybrid HPKE with X25519 and ML-KEM-768 | AES-256-GCM |
| X25519 | Classical HPKE | AES-256-GCM |
| P-256 | ECDH and HKDF-SHA-256 | AES-256-GCM with a nonce prefix |

All recipients of a session key must support the same envelope format.
For mutual authentication, provision both peers with the same signing
algorithm. A composite identity requires both ML-DSA-65 and ECDSA P-384
signatures on the session proof. Classical signatures use an independent
ECDSA key with P-384 and SHA-384 or P-256 and SHA-256.
Verify the signing key and encryption key together when enrolling a peer.

The P-256 envelope format allows interoperability with restricted peers.
It does not establish FIPS validation of the native executable.

## Suite selection

A newly generated standard endpoint uses X-Wing and composite signatures.
For a fixed identity, both endpoints must use matching algorithms. Use
`--keyring` to negotiate among several provisioned keys. The server
takes the trusted operator history in `--authorized-client-keyring`.
The client takes the verified server history in `--known-server-keyring`.
Each side checks the active generation at handshake time.

Use `--key-exchange` and `--authentication` to set independent constraints.
`required` requires the hybrid mechanism, `disabled` allows only the classical
mechanism and `preferred` ranks hybrid choices first. With the same key
exchange, the server prefers composite signatures, then P-384, then P-256.
Use `--crypto-suites=4,7` to require X-Wing and exclude P-256 signatures.

| Key exchange | Composite | ECDSA P-384 | ECDSA P-256 |
| --- | --- | --- | --- |
| X-Wing | 4 | 7 | 3 |
| X25519 | 5 | 8 | 1 |
| ECDH P-256 | 6 | 9 | 2 |

Both endpoints authenticate the offers and selection. An incompatible
policy or invalid proof stops the connection before command execution.
If WebTTY reports `no compatible WebTTY crypto suite`, compare the active
keys and the allowed suites at both endpoints. A common suite must satisfy
both the key exchange and authentication requirements.

## Client and server configuration

| Role | Reference |
| --- | --- |
| Server | [Listener, authorization and execution account](../bin/webtty/bin/server/README.md). |
| Client | [Transport, trust and client identity](../bin/webtty/bin/client/README.md). |
| SDK contributor | [Process and I/O engineering](../bin/webtty/README.md). |
