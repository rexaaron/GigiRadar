# Repository instructions

## Privacy is mandatory

Never commit, push, upload, publish or otherwise expose the owner's personal data, computer details, network information or any other potentially sensitive information. This applies to private repositories too.

- Protect names, email addresses, account identifiers, home directories, machine names, local paths, serial ports, device identifiers, network names and addresses, saved locations, Wi-Fi credentials, access tokens, private keys, pairing codes and local settings. Use generic examples, public airport samples and reserved documentation addresses.
- Keep secrets, flash dumps, logs, screenshots, telemetry, temporary files, build directories, device state and personal configuration outside version control. The firmware may contain its public verification key only. Never copy a private signing key into Git, Actions, release assets or logs.
- Review filenames, full staged changes, generated content, binary metadata, author and committer fields, commit messages, tags and every outgoing commit before publishing. Use a project-only identity without personal metadata. Check workflow logs, release notes and artifacts for the same risks. Use explicit file lists and run the privacy check. Never rely on ignore rules or an automated scan alone.
- If anything could disclose sensitive information, stop publication. Remove or replace it everywhere in the outgoing content, recheck, and only then proceed. Never bypass these safeguards or print sensitive values in a report.

## Firmware checks

Run the build and offline tests before releases. Keep the physical and browser firmware sources aligned. Use USB only for board testing. Preserve NVS, touch calibration, Wi-Fi settings and the rollback safety checks.

## Navigation

Define new screen transitions in `src/navigation.h`. Route input through the active screen and use `go(Event)` for navigation. Keep rendering free of screen changes. Extend the touch tests in `tests/navigation.cpp` for every new route, including Back, cancel and connection loss. Run `make navigation-test` before publishing UI changes.
