# Secret Prompts for Noctalia

A [Noctalia](https://github.com/noctalia-dev/noctalia) plugin that answers GnuPG
`pinentry` and OpenSSH `SSH_ASKPASS` prompts in a shell panel instead of a separate
GTK/Qt dialog.

Noctalia keeps secrets out of the shell core
([noctalia#4951](https://github.com/noctalia-dev/noctalia/pull/4951)). In this plugin
the shell only draws the panel. Two small clients speak the protocols and keep the
secret out of the shell's IPC:

- `noctalia-pinentry`: an Assuan pinentry for `gpg-agent`. It supports `GETPIN`,
  `CONFIRM`, `MESSAGE`, `SETREPEAT` (passphrase changes) and `SETTIMEOUT`.
- `noctalia-askpass`: `SSH_ASKPASS` for `ssh`, `ssh-add` and `git`. It covers the
  secret, `confirm` and `none` modes of `SSH_ASKPASS_PROMPT`.

## How it works

1. The client creates a private directory,
   `$XDG_RUNTIME_DIR/noctalia-secret-prompts/<random id>/`, with mode `0700`.
2. It sends only the prompt text over the shell's IPC socket. This is the same as
   `noctalia msg plugin lbssousa/secret-prompts:service all request <json>`.
3. The plugin's service queues the request, writes `ack` into that directory and opens
   the panel. The panel writes the answer to `reply`, a new file with mode `0600`.
4. The client reads the answer, removes the directory and returns the answer to
   `gpg-agent` or `ssh`.

If `gpg-agent` or `ssh` gives up, the client tells the plugin, which closes the prompt.
The client also handles the shell going away mid-prompt.

The shell might not be running, or the plugin might not answer within 3 seconds. In
that case:

- `noctalia-pinentry` runs `$NOCTALIA_PINENTRY_FALLBACK`, for example
  `pinentry-curses`. If that variable is not set, it reports an error to `gpg-agent`.
- `noctalia-askpass` runs `$NOCTALIA_ASKPASS_FALLBACK`. If that variable is not set,
  it exits with status 1.

## Saved passphrases

The panel can save a key's passphrase in your keyring, and the clients then answer
without asking. The option is off for every prompt until you turn it on.

- **Keyrings:** anything that provides the Secret Service (`org.freedesktop.secrets`):
  oo7, GNOME Keyring, KWallet. The clients reach it through libsecret's `secret-tool`.
  Without a keyring, the panel asks as usual.
- **Shared entries:** GnuPG entries are the same as `pinentry-gnome3`'s, and SSH entries
  the same as those of GNOME's SSH agent (`gcr-ssh-agent`). Each uses what the other saved.
- **Only key passphrases:** smartcard and FIDO PINs, server passwords and git passwords
  are never saved. For SSH, the prompt must be about an existing key file. `ssh` cuts
  long paths in its prompt, so the option doesn't show for paths of 100 bytes or more;
  `ssh-add` doesn't cut them.
- **Wrong passphrases, SSH:** `noctalia-askpass` tries the passphrase on the key
  (`ssh-keygen -y`) before saving it, and again before using a saved one. If a saved one no
  longer works, the panel asks, and saving replaces it.
- **Wrong passphrases, GnuPG:** `gpg-agent` checks the passphrase before
  `noctalia-pinentry` saves it. The exception is the last of its three tries: a wrong one
  can be saved. A wrong saved passphrase makes one operation fail, and `gpg-agent` then
  deletes it.
- **Forget one:** delete its "GnuPG: n/…" or "Unlock password for: …" entry in your
  keyring's app, or run one of:

  ```sh
  secret-tool clear xdg:schema org.gnupg.Passphrase keygrip n/<keygrip>   # gpg -K --with-keygrip
  secret-tool clear xdg:schema org.freedesktop.Secret.Generic unique ssh-store:<path of the key>
  ```

  `gpg-agent` keeps its own copy for a while: `gpgconf --reload gpg-agent` drops it.
- **Turn it off:** set `NOCTALIA_SECRET_TOOL` to nothing (`NOCTALIA_SECRET_TOOL=`) in the
  clients' environment. For GnuPG only, add `no-allow-external-cache` to
  `~/.gnupg/gpg-agent.conf` and reload the agent. Do this if your KWallet wallet is
  encrypted with GPG: opening the wallet would need the passphrase that is looked up in it.

The option needs version 1.1.0 of both the plugin and the clients. With only one of them
updated, prompts work as before and the option doesn't show.

## Installation

### The plugin

```sh
noctalia msg plugins source add secret-prompts git https://github.com/lbssousa/noctalia-secret-prompts
noctalia msg plugins enable lbssousa/secret-prompts
```

The plugin needs Noctalia with plugin API 42 or newer.

### The clients

These need meson, ninja and a C++23 compiler to build, and Python 3 and `ssh-keygen` for the
tests. To save passphrases they run `/usr/bin/secret-tool` (libsecret) and
`/usr/bin/ssh-keygen` (OpenSSH). The meson options `secret_tool` and `ssh_keygen` set other
paths, and so do `$NOCTALIA_SECRET_TOOL` and `$NOCTALIA_SSH_KEYGEN` at run time. The Nix
package sets them.

```sh
meson setup build client
meson test -C build
meson install -C build
```

With Nix, use `nix build github:lbssousa/noctalia-secret-prompts`, or add
`overlays.default` to your nixpkgs to get `pkgs.noctalia-secret-prompts`.

### Wiring

`~/.gnupg/gpg-agent.conf`:

```
pinentry-program /path/to/noctalia-pinentry
```

Then run `gpg-connect-agent reloadagent /bye`. To keep a terminal fallback, point
`pinentry-program` at a wrapper that exports
`NOCTALIA_PINENTRY_FALLBACK=/usr/bin/pinentry-curses`.

For SSH, set `SSH_ASKPASS=/path/to/noctalia-askpass` in your session environment. Add
`SSH_ASKPASS_REQUIRE=prefer` to use the panel even when a terminal is attached.

On NixOS:

```nix
programs.gnupg.agent.pinentryPackage = pkgs.noctalia-secret-prompts; # mainProgram: noctalia-pinentry
programs.ssh = {
  enableAskPassword = true;
  askPassword = "${pkgs.noctalia-secret-prompts}/bin/noctalia-askpass";
};
```

## Security notes

- The secret never goes through the shell's IPC, its logs or the plugin's shared state.
  It goes only into the `0600` reply file inside the client's `0700` directory.
- The service accepts only alphanumeric request ids, and the plugin builds the reply
  path itself. The client cannot choose the path.
- GnuPG prompts are always masked, whatever the request says.
- Passphrases are saved only when you ask. They go to `secret-tool` and `ssh-keygen` over
  pipes, never as arguments. Once saved, any program running as you can read them while the
  keyring is unlocked.

## License

MIT
