# Publishing a release

1. Check that no game data is tracked: `git ls-files` should show only source, documentation and the files in `games/`.
2. Build an ISO with the release program and test it as described in [CONTRIBUTING](../CONTRIBUTING.md).
3. Update `CHANGELOG.md`, commit, and push a tag such as `v0.1.0`. The workflow builds the Windows program and creates a draft release.
4. Publish the draft.
