# Continuous integration

CI applies [testing.md](testing.md) and
[CONTRIBUTING.md](../CONTRIBUTING.md). Workflow files under
`.github/workflows/` are canonical for job details.

## Main paths

| Event | Workflow | Purpose |
|---|---|---|
| Pull request to `main` or `develop` | `pr_checks.yml` | Sanity checks, then Windows, Ubuntu and macOS Debug builds and tests |
| Push to `develop` | `develop_cache.yml` | Debug builds that fill the compiler cache for new pull requests |
| Push to `main` | `build.yml` | Build Windows and macOS Release artifacts |
| Completed `Builds` run | `test.yml` | Sanity checks and native tests against those exact Release artifacts; a run that did not succeed fails the workflow |
| Completed `Tests` run | `deploy.yml` | For main, build, publish, and deploy images for the tested commit; a run that did not succeed fails the workflow |
| Manual dispatch | selected workflow | Build, CodeQL, container, or explicit-SHA deploy work |

`runner_build.yml` owns the reusable CMake build. `runner_test.yml` owns the
reusable CTest, `bahamut_test`, MariaDB, and startup check sequence.

## Build handoff

The build artifact name includes the OS, source commit and configuration. Main
tests check out the commit recorded by the completed `Builds` run and download
the artifact from that exact run. Tests do not rebuild Release.

Pull requests build and test Debug on all three native platforms in one
workflow. Every required build must succeed before the test matrix starts.
Each test consumes its matching build artifact. Several test jobs per platform
each run one part of `bahamut_test`, and part 1 also runs CTest and Startup
Checks. A separate Linux `Modules
Build` job compiles with the `example` content module listed and uploads
nothing. Matrix failures retain sibling
results. Main Tests records one tested-commit marker only after sanity and every
required Windows/macOS Release test leg succeed.

## Test reporting

The runner executes CTest helpers, then runs `bahamut_test` through
`tools/parallel_tests.py` with keep-going, five retries for Lua/runtime cases,
and one CTRF report per Lua process. The CTRF reporter publishes the summary, annotations, status check, and report artifact. The reporter step
continues on error because a pull request from a fork has a read-only token.
The test steps decide the job result. Native Catch2
failures are not retried. The `bahamut_test` step ends before the job limit so its logs
still upload.

The reusable test runner provisions MariaDB, Connector/C, Python dependencies
and native runtime libraries before the suite. It creates a dedicated schema
for each hosted job and exports its name through the canonical SQL environment
variable. The test account can create the seed suite's separate scratch schema.
Cleanup drops only the schema recorded as created by that job, including after
suite or startup failures. The disposable hosted runner owns MariaDB's lifetime.

After both suites pass in part 1, Startup Checks launches the service stack and headless
protocol smoke with at most three attempts of ten minutes. It stops its owned service children.
The runner restores downloaded Unix executable permissions before tests.
CTRF and native log artifact names include the OS, configuration and source
commit. Logs retain the CTest result, each test process's output and
service/headless startup boundaries.

## Runners and caches

Builds through `runner_build.yml` use sccache on every platform. Container
builds use Actions cache entries for the BuildKit CMake and ccache mounts. Cache state can change run time, but never
the tested commit or selected checks.

The PR matrix selects Windows/MSVC, Ubuntu/GCC and macOS/AppleClang Debug.
The CI presets compile Debug with optimization to keep test time down.
Assertions stay on, and Windows keeps the debug runtime but not the `/RTC1`
checks. `SOL_IN_DEBUG_DETECTED` keeps the sol2 debug checks on in optimized
Linux and macOS builds.
Main builds and tests select Windows and macOS Release. Sanity checks use
Ubuntu. The reusable jobs provision each selected native platform, and their
platform branches define job configuration.
Native platform acceptance requires observed build, complete suite and startup
smoke results on the matching runner.

## Repository checks

`python -m tools.ci.sanity_checks` owns formatting, Python lint, generated
tables, retained data parity, Lua structure and binding usage, Markdown, SQL,
and basic text checks. ShellCheck runs only when a deployment shell script
changes. Lua formatting uses CodeFormat 1.6.0 and checks all tracked, authored
Lua files, including native fixtures under `src/test/tests/fixtures`. Generated
outputs are excluded. Both sanity workflows explicitly install the pinned
formatter before running the full check, so formatter configuration changes
also exercise the complete authored Lua scope.

Actions normally use readable release tags. The test reporter and the Docker
login, Buildx and BuildKit cache actions are pinned to full commit SHAs, as is
any action that has no suitable release. Job timeouts are set per job in each
workflow file, so a hung job is cancelled rather than running to the hosted
default.

## Other workflows

| Workflow | Purpose |
|---|---|
| `docker_build.yml` | Build, accept the exact assembled candidates, and optionally publish images |
| `codeql_analysis.yml` | Run the daily or manual C++ and Python CodeQL matrix |
| `pr_labels.yml` | Fail a pull request that carries a blocking label |

`docker_build.yml` is reusable. A caller may publish a specific image tag and
pin checkout to an exact commit. Before any push, its isolated Docker gate runs
the full native/real-sol2 and Python suite and four-service headless startup
against the loaded image IDs. It rejects missing Git identity, runtime assets
or libraries, Git metadata in image layers, and startup or suite failures.
Acceptance logs are retained as a Linux Release artifact for the checked-out
commit. Pushed tags must still resolve to the accepted IDs. See
[Docker](../docker/README.md#revision-and-candidate-checks) for non-publishing
checks.

## Pull request title and labels

The sanity checks in `pr_checks.yml` validate the pull request title, passed
to the check in the `BAHAMUT_PR_TITLE` environment variable, against the
`type: imperative summary` form in [CONTRIBUTING.md](../CONTRIBUTING.md). Editing
the title reruns the workflow. The title check runs whenever
`BAHAMUT_PR_TITLE` is set and is skipped only when it is unset, so
`python -m tools.ci.sanity_checks` does not fail locally on it by default.

A pull request that carries any of the labels `hold`, `squash`, `audit` or
`invalid` fails the `pr_labels.yml` check. Maintainers apply these labels to
stop a merge. The failure clears when a maintainer removes the label, and the
change itself needs no fix. The label set is defined in `pr_labels.yml`.

## Deploy workflow

A pull request from `develop` merged into `main` runs Builds, then Tests, then
Deploy in a chain. Deploy builds the compose images and pushes them to GHCR as
`ghcr.io/bahamutxiv/bahamut-{auth,lobby,world,map,tools}`, tagged both `latest`
and `sha-<commit>`. It then connects to the deploy host over SSH and runs
`tools/deploy.sh` there. `workflow_run` and `schedule` triggers run from the
default branch, so `main` must be the repository's default branch for this
chain to fire. If the GitHub organization restricts GHCR packages, allow the
repository to publish packages before the first deploy. Host requirements, the
steps `deploy.sh` performs, and rollback are in
[deployment.md](operations/deployment.md).

Deploy reads its target and credentials from repository secrets and variables.
Set the SSH key, host, user and known-hosts values before the first push to
`main`; otherwise that run publishes images and then fails at the deploy
configuration check. Every job is guarded by the repository owner, so the workflow does
nothing in a fork.

| Name | Kind | Holds | Example |
|---|---|---|---|
| `DEPLOY_SSH_KEY` | secret | Private half of the deploy SSH key | key file contents |
| `DEPLOY_SSH_HOST` | variable | Deploy host address | `deploy.example.com` |
| `DEPLOY_SSH_PORT` | variable | SSH port on the deploy host | `22` |
| `DEPLOY_SSH_USER` | variable | SSH user on the deploy host | `admin` |
| `DEPLOY_DIR` | variable | Deploy directory relative to the remote home. Optional, defaults to `bahamut-deploy` | `bahamut-deploy` |
| `DEPLOY_KNOWN_HOSTS` | variable | Known-hosts entry for the deploy host | keyscan output |

Generate a dedicated ed25519 keypair for deployment. Put the public half in the
deploy user's `authorized_keys` file. Put the private half only in the
`DEPLOY_SSH_KEY` secret. Produce `DEPLOY_KNOWN_HOSTS` with
`ssh-keyscan -p <port> <host>`. The SSH port must accept connections from
GitHub hosted runners.

Deploy also accepts `workflow_dispatch`. Provide the `commit_sha` input as the
full 40-character lowercase SHA of a commit whose `sha-<SHA>` image already
exists, to redeploy it without rebuilding. The workflow checks only the SHA
format and the repository owner, not the branch. The redeploy checks out that commit and ships that commit's
compose files and deploy script, so the deployment tooling matches the images it
runs.

## Merge criterion

A pull request is ready to merge when its required GitHub checks pass. Local
results do not replace those checks.
