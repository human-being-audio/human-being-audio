# Security principles

A project can contain an unreleased record, a film under embargo or a client’s voice. Opening it should never surprise its owner with a transfer, a charge or a change to the original files.

## Keep the session local

Our instruments and effects work offline. Keep playback, recall and export independent of sign-in, licence checks, update requests and usage reporting. An About link opens the browser only when the user follows it. Update the [public privacy notice](../web/app/privacy/page.tsx) before shipping any change to what leaves the computer.

For an online feature, show who receives what, which action sends it and whose account pays. Send only what that action requires. Treat track names, MIDI, prompts and timing as private alongside recorded audio. Make retries that can send material again or incur another charge explicit.

In [Afterbar](../products/afterbar/README.md#connecting-to-openai), recording, editing and auditioning stay local. Requesting analysis or generation can send selected material to OpenAI. Loading a project must never repeat that request. Test ordinary workflows offline with a substitute service. Keep [paid trials](../products/afterbar/README.md#optional-online-trials) opt-in and use only material we have permission to share.

## Give each part only the access it needs

- **Keys.** Keep user keys in memory for the session or in the operating system’s credential store when the user chooses to save them. Keep secrets out of projects, presets, exports, logs, screenshots and test fixtures. Test refusal, replacement and removal with a [test credential store](../products/afterbar/tests/AccountTests.cpp).
- **Local connections.** In [Stage](../products/stage/README.md#what-the-plug-ins-send), keep the plug-in link to Stage Screen one-way, authenticated and confined to loopback. A generated scene gets performance inputs without access to the app’s credentials, privileged operations or the wider network.
- **Website and store.** Keep vendor credentials behind the [server boundary](../web/AGENTS.md). Scope each token to its job. Keep customer details and private download links out of public responses, analytics and logs. Joining the mailing list takes a separate choice. Follow the [support procedure](../factory/release/README.md#answer-a-buyer) to verify a purchase before restoring access.

## Protect the last good copy

Treat dropped samples, presets, host state, MIDI, model output and service replies as untrusted input. Check format, lengths, ranges and resource limits before committing a change. Bound decoding work and keep non-finite values out of the signal path. A failed import should leave the previous sound playable and explain what went wrong.

Write only where the user intended. Before overwriting a file, check that it is still the one the user agreed to replace. Test with [bad audio files](../modules/plugin-host/tests/AudioFileLoaderTests.cpp) and [preset collisions and failed writes](../modules/plugin-host/tests/PresetFilesTests.cpp). Verify the contents left behind as well as the error shown.

## Deliver the build we verified

Pin [native dependencies](../cmake/StudioDependencies.cmake) by digest and third-party workflow actions by full commit. Keep signing, store and archive credentials in the [release environment](../factory/release/README.md#signing-credentials-and-access), away from pull request code. Keep paid installers out of public artifacts.

Follow the [release workflow](../factory/release/README.md). Check source revision, product identity, stage, tier, signatures and attestations as applicable. Verify the delivered bytes against the qualified files. If they differ or their origin is uncertain, stop publication. [Recover the verified originals](../factory/release/README.md#recover-a-stopped-publication) or qualify a new version.

## Reporting a concern

Use the email address on the [support page](https://humanbeingaudio.com/support) for a private report. Include the affected product, version, platform and a minimal description. Leave out credentials, private sessions and customer data. Keep sensitive details out of public issues.
