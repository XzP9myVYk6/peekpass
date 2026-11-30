# PeekPass

Quick-access desktop vault client that searches, views, and securely copies credentials from local password-manager CLIs.

## Language

### Vault & Providers

**Vault Provider**:
A password-manager backend (Bitwarden or Proton Pass) capable of authenticating, syncing, listing, and resolving secrets for PeekPass.
_Avoid_: Backend client, CLI wrapper, provider service

**Vault Item**:
A single canonical credential record returned by a **Vault Provider**, carrying its **Item Kind**, provider identity, searchable metadata, and secret fields.
_Avoid_: VaultItemDetails, entry, record

**Item Kind**:
The semantic category of a **Vault Item** (Login, Secure Note, Card, Identity, SSH Key, Alias, Wi-Fi, Custom), independent of any **Vault Provider** wire code.
_Avoid_: typeCode, item type int

**Auth Flow**:
The user-facing authentication shape required by a **Vault Provider** (credential login, browser/external login, or master-password unlock).
_Avoid_: Login mode, provider type branch

**Vault Status**:
The canonical authentication state reported by any **Vault Provider** (Unknown, Unauthenticated, Locked, Unlocked), with the signed-in account and server.
_Avoid_: BwClient::VaultStatus, ProtonPassClient::Status, provider status enum

**Vault Auth Descriptor**:
Data describing how to render one **Auth Flow** for the active **Vault Provider** and stage (login or unlock): which fields appear, labels, and whether submit only re-checks the connection.
_Avoid_: Provider type checks in UI, capability flags

**Vault Session**:
The live authentication state, cached **Vault Item** snapshot, cache retention window, and background sync/recovery lifecycle for the active **Vault Provider**.
_Avoid_: Watcher state, window cache, preload flags

### User Actions & Desktop Lifecycle

**Item Action**:
A user-initiated operation on a **Vault Item** (copy password, copy username, copy TOTP, or open details) executed only after **Vault Session** verification settles.
_Avoid_: Copy callback, pending row action

**Secure Clipboard**:
A clipboard write marked sensitive with automatic timed expiry and immediate wipe whenever the **Vault Session** locks, logs out, or invalidates its cache.
_Avoid_: Clipboard timer, copy helper

**Detail Presentation**:
The ordered, masked sections and fields derived from a **Vault Item** for display in the detail dialog.
_Avoid_: Detail widgets, dialog rows

**Release Updater**:
The end-to-end release check, trusted-host enforcement, SHA-256 verification, and installer staging workflow for PeekPass updates.
_Avoid_: Update dialog logic, update checker singleton

**Desktop Lifecycle**:
The coordination of single-instance activation, system tray actions, global hotkey suspension/restoration, and ordered application shutdown.
_Avoid_: Main lambdas, quit handlers
