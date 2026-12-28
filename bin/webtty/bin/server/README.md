# Native WebTTY server

The native server runs commands under a local OS account. Start with the
[loopback walkthrough](../../../../docs/013-webtty.md), then configure
the listener, endpoint trust and execution account for your deployment.

## Choose a listener

| Mode | Select it with |
| --- | --- |
| Direct | `--uri` provides a TCP or other supported listener address. Use a bearer token for direct WebSocket. Set `--allow-unauthenticated` only for isolated local tests. |
| Lightweight tunnel | `--rstream` creates the tunnel and advertises its WebTTY paths and transport. Use `--no-publish` for private access or `--publish` for public WebSocket. Lightweight plain WebTTY uses a private bytestream. |
| Registered | `--server-id` selects `~/.rstream/webtty/enrollments/<server-id>.yaml`. Use `--server-enrollment` to give the full path. The Engine authenticates registered traffic. |

The server supports plain and WebSocket. It advertises
`rstream.webtty.transport` so clients can choose the matching transport.
Use the Go server for WebTransport.

To require a bearer token on direct WebSocket, provide a file containing the
token or inject it as `RSTREAM_WEBTTY_AUTH_TOKEN`. Plain WebTTY has
no HTTP bearer layer.

```sh
rstream-webtty-server --uri 127.0.0.1:6002 --transport websocket --auth-token-file ./webtty.token
```

## Set endpoint trust

| Option or variable | Purpose |
| --- | --- |
| `--identity` | Select a named identity in `~/.rstream/webtty/identities`. |
| `--identity-file`, `RSTREAM_WEBTTY_IDENTITY_FILE` | Load an endpoint identity JSON file. |
| `RSTREAM_WEBTTY_IDENTITY` | Supply the endpoint identity as inline JSON. |
| `--e2e` | Require encrypted terminal payloads and signed client proof with the selected or default identity. |

Selecting an identity enables end-to-end encryption and requires client proof.
For explicit-key trust, use
[endpoint identity setup](https://rstream.io/docs/webtty/end-to-end-encryption).
The default authorized-client file for an identity is
`~/.rstream/webtty/authorized_clients/<server-identity>.json`.
The server reads it when a session opens. For a provisioned service, use
`--authorized-clients-file` or `RSTREAM_WEBTTY_AUTHORIZED_CLIENTS_FILE`
for a JSON file. Use `--authorized-client-key` or
`RSTREAM_WEBTTY_AUTHORIZED_CLIENT_KEYS` to supply explicit client keys.

For a workspace-managed server, use [device approval](https://rstream.io/docs/webtty/registered-servers).
The enrollment provides the trust material to verify each client's workspace
credential. Use that trust path for workspace-managed clients.

For [suite selection](../../../../docs/013-webtty.md#suite-selection)
use `--keyring` for the local private file and `--authorized-client-keyring`
for the verified public history of the peer. Keep these options separate
from fixed identity files and registered server enrollment.

The server verifies the public history and the current key pairs when
loading an identity. A selective rotation preserves the other keys and
their expiry. A revoked recipient is unavailable for replay. Reload the
verified files after updates. A change of primary signing algorithm
requires a new enrollment.

## Approve multiple clients

`--authorized-client-keyring` accepts a single public keyring or a JSON
array of up to 64 approvals in the same file. Each array entry has a
`keyring` containing the verified public document and an `authentication`
rule. For example, combine two independently verified public files with
`jq` before starting the server.

```sh
jq -s '[{keyring: .[0], authentication: "required"},
        {keyring: .[1], authentication: "disabled"}]' \
  operator.pub.json compatibility.pub.json > clients.json
```

The first identity must use composite signatures. The second can use
only its classical session keys. Use `preferred` to approve all signing
keys of a verified identity. A server-wide requirement still applies to every
client. Use `--key-exchange required` to require X-Wing for both sessions.

Protect the approval file against modification. The server rejects duplicate
identities, shared signing keys and inactive approvals at startup. Expiry is
checked again at admission. After a key change, rebuild the list from
verified histories and reload the server.

### Time-limited session approvals

An unregistered listener can accept a signed admission file issued with
`rstream webtty identity keyring approve-session`. Pin the independently
verified workspace signing key ID with `--session-authority` or
`e2e.sessionAuthority`. Set `--key-exchange required`, provide the local
keyring with `--keyring` and pass the signed file to
`--authorized-client-keyring`. The server needs a composite key and a
separate ECDSA key matching the client. Each approval binds the exact
server and client revisions to one suite, 7 for P-384 or 3 for P-256.

The offline check limits new admissions to the approved window of at most
15 minutes. Stop the listener to withdraw access immediately. Expiry and
workspace changes do not terminate an existing offline session. Registered
workspace-managed servers retain their own live authorization checks.

## Choose the execution account

Use `spawn` for a child process under the server's account. Registered
servers default to `login`. Set `--login-user` to an existing OS
account on the server. Run `id -un` on macOS or Linux or read
`$env:USERNAME` on Windows to check the account. Use
`--allow-client-user` when callers are permitted to supply the account.

On POSIX, switching to a different user needs the corresponding service
privileges. On Windows, login mode uses the server's account. Login sessions
have a restricted environment and do not inherit forwarding credentials by
default.

## Run a persistent server

Use `--webtty-config` for an operator-managed YAML file. Both runtime and
enrollment files contain one document. In runtime YAML, `server.listen`
sets the native listener URI. The C++ parser rejects Go-specific
`server.host` and `filesystem` settings.

Direct endpoints serve their own sessions. The Engine coordinates managed
reader attachment and control transfer. Native termination acts on the
session's Unix process group or Windows Job Object. On Unix, descendants
that leave the process group are outside that cleanup. Stopping one session
leaves other sessions available.
