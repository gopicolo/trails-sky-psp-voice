# Publishing a release

1. Check that no game data is tracked: `git ls-files` should show only source, documentation and the files in `games/`.
2. Build an ISO with the release program and test it as described in [CONTRIBUTING](../CONTRIBUTING.md).
3. Update `CHANGELOG.md`, commit and push.
4. On GitHub, create a release with a new tag such as `v0.1.0`, or `v0.1.0-beta.1` marked as a pre-release for a beta. The workflow builds the Windows program and adds it to the release in a few minutes.
