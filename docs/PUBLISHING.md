# Publishing PebbleDB on GitHub

The source tree contains an MIT license, build and hardware instructions,
GitHub Actions for host tests and Arduino Uno compilation, and an experiment
area with a video script and honest physical results. `build/`, sensor database
files, and local video captures are excluded from Git.

This workspace has an empty, read-only `.git` placeholder, so it is not a
usable Git checkout. Create a clean, staged Git repository from the source
files with:

```sh
sh tools/export_github_source.sh
cd build/github-source
git status --short
```

The export script refuses to overwrite an existing destination. It includes
the source, documentation, tests, CI workflow, and license, then runs
`git init`, `git add`, and a whitespace check. It does not commit or publish.
The default export lives under `build/`, which is intentionally ignored by the
original tree and may be removed during build cleanup. Pass a permanent
destination path as the first argument for a long-lived checkout.

To publish, create an empty GitHub repository, then from the exported tree run:

```sh
git commit -m "Initial PebbleDB release"
git branch -M main
git remote add origin <your-repository-url>
git push -u origin main
```

Use your own Git identity and repository URL. Review
[`experiments/redboard/RESULTS.md`](../experiments/redboard/RESULTS.md) before
publishing any physical-test claims. The source export does not include the
local `sensor-readings.pdb` file or staged Arduino build output.
