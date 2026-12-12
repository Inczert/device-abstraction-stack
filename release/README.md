# DAS release process

DAS keeps physical qualification manual and release mechanics automatic.

The root `VERSION` file is the single source of truth for the project version, CMake package version and release tag:

```text
VERSION = 0.1.0
tag     = v0.1.0
```

Changing `VERSION` on `develop` does **not** create a tag. Tagging automation runs only after a successful CI run caused by a push to `main`.

## Human release gate

Before a release candidate is merged or pushed to `main`:

Verify that the **exact committed** `develop` candidate is checked out and clean:

```bash
git switch develop
git pull --ff-only
git status --short
git rev-parse HEAD
git -C /path/to/STM32CubeH7 rev-parse HEAD
```

`git status --short` must produce no output. For the v0.1.0 baseline, STM32CubeH7 must resolve to `f5c0b7a2b1f6eb26fde150f72edb2d7deb647066`. If you are working with a different checkout, select the qualified dependency revision first. The final accepted campaign archive must record the DAS candidate SHA and the dependency SHA.


1. finish code, documentation, changelog and release notes on `develop`;
2. set the intended release number in `VERSION`;
3. require normal `develop` CI to pass;
4. run the **single, mandatory release qualification command** for the current v0.2.0 development candidate:

   ```bash
   ./scripts/stm32h755_test_campaign.sh \
       /path/to/STM32CubeH7 \
       --release --clean \
       --eth-iface <linux-interface> \
       --uart-device /dev/serial/by-id/<adapter>
   ```

   The `--release` mode verifies clean DAS/CubeH7 Git trees and refuses `--no-build`. One command rebuilds CM7/CM4, runs four host/API regression cases and **all 46 registered static/physical acceptance cases** (40 baseline + 2 HSEM + 1 autonomous CM4 boot + 2 CM7/CM4 IWDG reboot/reset-cause + 1 external UART), including UART interrupt-buffering/overflow, FPU and Ethernet (focused scripts are invoked internally as needed, not manually). For the current v0.2.0 feature candidate:

5. require exactly:

   ```text
   PASS: 50
   FAIL: 0
   EXPECTED: 50
   OVERALL: PASS
   Exit code: 0
   ```

   The v0.1.0 historical campaign was 40 PASS, and the UART-only increment passed 44, each on their own exact source tree. The CM4/HSEM increment previously passed 47/47 on exact qualified source. The watchdog/reset-cause and gated-boot increment passed 49/49 plus a separate 1/1 gated profile on qualified source. The external UART candidate now requires 50/50; neither CI nor earlier campaign evidence qualifies the new external traffic case. As new features enter subsequent release candidates, they must be integrated into this **same campaign** and the expected count updated. No separate peripheral script is a substitute for this release gate.

6. keep the generated evidence archive and its `.sha256`;
7. promote the qualified `develop` candidate through a **`develop -> main` pull request** using a normal merge commit, without changing the tested source content. Check the resulting merge against the tested tree; its SHA will differ from the tested `develop` SHA, but its source tree must not differ. Do not use a direct push or an unrelated branch as the release entry point.

GitHub-hosted runners do not own the NUCLEO fixture, so automation cannot honestly perform or infer this HIL step. The human decision to promote the tested candidate to `main` is the explicit release authorization.

If a conflict resolution or any other edit changes release source content after the campaign, rerun the full campaign before promotion.

## Automatic path after main

Normal CI already runs for every push to `main`.

After that CI run succeeds, `.github/workflows/tag-release.yml`:

1. verifies the successful CI run belongs to the current `main` commit;
2. reads `VERSION`;
3. validates the matching changelog entry and `release/v<VERSION>.md`;
4. derives the tag as `v<VERSION>`;
5. for a **new** release, requires GitHub to identify exactly one merged `develop -> main` PR whose merge commit is the successful `main` CI commit;
6. creates and pushes the annotated tag only if that version has not already been tagged;
7. invokes the reusable packaging workflow.

If the same `VERSION` is already tagged, later `main` CI runs do nothing. A new release therefore requires an intentional version change on `develop`. New-tag creation fails closed for a direct `main` push, missing PR association or an unrelated PR. The repository's `main` and `develop` branches still require branch protection in GitHub settings; workflow validation cannot prevent an invalid direct push from landing.

## Packaging flow

`.github/workflows/release.yml` is called automatically by the tag workflow. It validates that the tag points at the expected source revision, then builds target-specific Release packages for CM7 and CM4.

For v0.1.0 the published assets are:

```text
das-0.1.0-stm32h755-cm7.tar.gz
das-0.1.0-stm32h755-cm4.tar.gz
libdas-0.1.0-stm32h755-cm7.a
libdas-0.1.0-stm32h755-cm4.a
SHA256SUMS
```

Each full package contains the static library, public headers, CMake package files, selected linker script, Apache-2.0 license, ABI/compiler build metadata and release revision metadata.

The GitHub tag/source archive remains authoritative. The standalone `.a` files are convenience assets for consumers that do not need the full CMake installation tree.

## Automation retry behavior

GitHub does not start a second workflow merely because a workflow using `GITHUB_TOKEN` pushed a tag. The tag workflow therefore calls the packaging workflow directly after creating the tag.

If tagging succeeds but packaging fails before the GitHub Release is created, rerunning CI for that same `main` commit lets the tag workflow detect the existing tag and missing release and retry packaging.

## Version lifecycle

For the next release:

1. change `VERSION` on `develop`;
2. add/update the corresponding changelog and `release/v<VERSION>.md`;
3. complete normal development and CI;
4. perform the manual hardware release gate;
5. promote to `main`.

No manual tag command and no manual release-dispatch form are part of the normal flow.
