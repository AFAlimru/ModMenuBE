# Optional Windows native entry

The general overlay, F8 shortcut, existing input guard and settings screens do
not depend on this extension. Exact native admission runs on a separate worker.
An unsupported image, failed installation or pending MouseTweaks dependency
disables the native entry only. It cannot stop overlay initialization.

Native scene admission applies only to the native Mods button (including the
resource-pack event). Its queued request carries the exact main/pause origin;
the render thread validates it again, and a different/invalid origin closes
that button-opened menu. Hotkey and public API opening remain available in any
foreground game screen, including the world, regardless of native readiness or
scene eligibility. Their menus are not closed when the native scene changes.

Both paths retain foreground checks, clear presses/drag/capture on focus loss,
and require physical inputs to be released before resuming. The user's
game-input blocking preference remains effective. Without native admission the
upstream general overlay remains available; this fallback makes no claim to
know a Bedrock scene's identity.

## Provenance and boundary

The profile/guard/definition implementation originates from the MIT-licensed
[XuanDiNa/ModMenuBedrock](https://github.com/XuanDiNa/ModMenuBedrock/tree/10f80f266523d3196e1af1f212375abadfa7c9a1/editions/vanilla)
at commit `10f80f266523d3196e1af1f212375abadfa7c9a1`. The notice is retained in
[integration/ModMenuBedrock-LICENSE.txt](../integration/ModMenuBedrock-LICENSE.txt).
`NativeBridge.cpp` is a narrow adapter, without the previous UI renderer or old
pointer/Workspace hooks. It installs only the six definition/JSON/context/
Down/Up/controller hooks. The public ModMenu API is unchanged.

Each Minecraft build (1.26.45.01, 1.26.51.01, 1.26.52.03, 1.26.60.05)
has independently reviewed game code, entry bytes, RVA mappings and layout.
The first three builds retain exact PE identities and complete-file hashes.
The checked-in authorities are
[`NativeCompatibility.inl`](../src/compat/NativeCompatibility.inl) and
[`NativeGuards.inl`](../src/compat/NativeGuards.inl); the RVA/layout/guard values are preserved
from the reviewed source. Address keys are lookup keys, never permission to use
an unreviewed address on a different game build. There is no pattern scanner,
EXE modification or cross-version address inference.

### Stable game-content admission for 26.60

26.60 launcher/PreLoader rewrites no longer require adding a complete-file hash
for every loader build. [`NativeGame60.inl`](../src/compat/NativeGame60.inl)
pins the full SHA-256 and complete section header of all eight original game
sections: `.text`, `.rdata`, `.data`, `.pdata`, `.tls`, `.xbld`, `.rsrc`, `.reloc`.
This protects native tables/data as well as code. The original entrypoint RVA,
entry bytes, game timestamp, machine, preferred image base, alignment, fixed
optional-header fields and non-loader directories remain verified. A checksum
or section count alone cannot select a build; initialization receives the build
only from successful content verification.

Only GUI/CUI subsystem selection, loader-maintained code/data totals, image size,
checksum, and import/bound-import/IAT/security directories may differ. The fixed
header prefix is hashed after explicitly normalizing those fields. Import/IAT
directories must fit one file-backed readable section; security data must fit
the file (this is not Authenticode validation). All other directories remain exact.
Original headers still occupy `0x400` bytes. Additional sections must be aligned,
ordered, bounded, and nonoverlapping in both file and virtual memory, after the
original game. Image size must equal the final aligned mapped extent. Appended
file data and virtual extent are each limited to 16 MiB beyond the game baseline.
Larger or structurally different rewrites require a separate review.

Loader payload bytes and trailing certificate/overlay bytes are deliberately
not game identity. They do not grant new native addresses. This is compatibility
validation of an already running executable, **not authentication of arbitrary
loaders, a malware check, or a sandbox**. In-memory headers must still match the
actual disk image (only ASLR base is normalized); every retained live entry and
companion audit remains enforced. No broad already-hooked exception was added.
Only the original eight sections may supply native virtual tables; a readable
loader section cannot become a game-table authority.
Expected optional refusal logs WARN and leaves overlay/hotkey available.

`Native60VariantsTests` checks local original/launcher/PreLoader forms, private
game-content mutations, and a synthetic eleven-section loader layout. That
synthetic layout is not a reconstruction of a player executable. A maintainer
reported an 11-section LL 26.60.13 image with SHA-256 starting `CCA5479E`; its
full file has not been supplied, so its native-button acceptance remains pending.
No claim is made about all LL versions from a single report.

`Native60MappingTests` writes its own temporary loader-shaped fixture and maps
it with `DONT_RESOLVE_DLL_REFERENCES`. It exercises actual profile initialization
with an unknown checksum and refuses a loader-owned virtual table even when its
entry points to valid game code. The temporary fixture is removed afterwards;
installed game files are never changed. `NativeInstallTests --refused-image`
checks the real refusal path, zero hook creation, and WARN output.

`NativeProfile` verifies disk identity, loaded headers (only the ASLR ImageBase
is compared in normalized form), live entry bytes and virtual-table ownership.
The shared Down/Up hook exceptions are the two explicit MouseTweaks file
hashes in `NativeBridge.cpp`; an unknown owner is refused. Companion readiness
waits occur on the optional worker, not the overlay thread.

The 26.52 HUD dependencies also have one explicit coexistence policy for the frozen
SodiumExtra 0.11.1-diag1 DLL (549,888 bytes, SHA-256
`C80F4F91FD0883D4424D72CEED5D984B90249FAB20AE2701302EC5A46D7CB044`).
Admission requires its ready HUD capability, a pinned module, the exact owned
scene-wrapper destination and its 22 live code bytes, the pop-wrapper destination
and all 69 live bytes (both return-address branches), and an unchanged complete
game function after each five-byte detour. The scene body includes the context
publication callsite. The retained binary's four-entry detour table, scene
forwarding helper and pop dispatcher were checked against source. Pop calls the
original with the same context exactly once before private HUD handling; menu
scenes cannot enter that HUD handling.

The complete companion HUD set was intersected with the ModMenu guards. Scene
and pop overlap; image/label do not. Text/fill/flush are unhooked dependencies and
remain subject to ordinary checks. The bridge covers both audited
overlaps and revalidates both live entry snapshots, relay destinations, wrappers
and full remaining function bodies before publishing a scene. Other builds,
owners, wrappers or body changes do not receive this exception. The default
profile verifier still rejects modified entries unless the bridge explicitly
supplies this audit. Successful native definition insertion is logged once per
main/pause namespace to distinguish native admission from actual button insertion.

## Resource packs and graphics

See [resource-pack integration](../integration/RESOURCE_PACKS.md) for the opt-in
`button.modmenu.open` event. The exact parser caller, controller and definition
ownership are checked before automatic insertion. On 26.60 the callback changed:
a bounded 216-byte record plus an exact vanilla payload hash supplies ownership.
Modified/layered definitions must provide their own explicit pack entry.

Public DXGI factory observation starts before slow profile work, and associates
a swapchain with its actual creation queue. No first-seen queue guess is used.
If creation observation is unavailable, initialization still attempts the
independent Present hooks. D3D11 rendering remains available; an unobserved D3D12
swapchain is forwarded without overlay drawing because its queue is unknown.
This fallback neither takes over another hook nor changes the game's renderer.
D3D12 entry points are resolved at runtime so a D3D11-only system can load the
DLL. F11 publishes an invalidation flag; resource cleanup stays on the serialized
render/resize path. A queue fence (D3D12) or event query (D3D11) must prove GPU
completion before release. A bounded failure retains resources, refuses resize
and disables overlay drawing/input rather than releasing in-flight buffers.
Original Present forwarding is outside the overlay resource mutex.

Input follows the foreground output window rather than permanently retaining
the first auxiliary swapchain's window. Later auxiliary Presents cannot steal
that binding. Per-window procedure predecessors preserve a later plugin's
subclass chain. Destroyed-window bindings are cleared before an HWND can be
reused. Release-gate maintenance runs with the menu closed, so returning focus
and releasing inputs does not require an already-open ImGui frame.
Diagnostics record the selected window class and at most eight attempts of the
configured opening key; they do not record text or unrelated keystrokes.

## Verification

`StartupTests` executes production initialization with inert platform services;
`MenuInputTests` executes production UI input methods. Native tests validate
exact profiles and mutation refusal against locally supplied game images.
`OverlayQueueTests.ps1` uses the actual overlay with a hidden independent graphics
host to check D3D11/D3D12 queues, failed probes, F11, resize and forwarding.
These checks do not start Minecraft and do not prove a reported player freeze or
NVIDIA access violation is repaired. Fullscreen, scene transitions and gameplay
acceptance remain manual tests. Private EXEs, IDA databases and dumps are not
included. Android does not compile this Windows native extension.

`NativeSharedEntryTests` and `NativeCoexistenceTests` use inert loader mappings
and copy-on-write pages to exercise the production profile/companion audit.
Neither game entrypoints nor companion initialization run. The companion
capability accessor is replaced privately by a six-byte inert fixture; no
original companion accessor is called. These tests do not verify SodiumExtra's
gameplay behavior. The full-set regression installs all four inert HUD detours.
All six native hooks are queued before one activation transaction, so the
definition loader cannot become active before its JSON reader. The native
worker starts before the hidden graphics probe. An already loaded exact
SodiumExtra companion may publish readiness later than two seconds. The worker
polls the owned capability with a 120-second total bound, then repeats complete
profile validation. It does not repeatedly hash the full game while waiting
or admit an unready/unknown owner. Queue failures and partial activation have
rollback regressions; pristine unowned dependencies remain checked at runtime.

Internal candidate reports and manual acceptance records are maintained outside
the public source tree. Offline regressions and gameplay acceptance are separate.
