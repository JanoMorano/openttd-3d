# Fixture license manifest

SPDX-License-Identifier: GPL-2.0-only

The JSON identity fixtures and the W02-011 cursor transport specification in
this directory were authored for this repository. They contain no copied
NewGRF or OpenGFX pixels and are distributed under the repository's GNU
General Public License version 2 terms.

| Fixture bundle | Origin | Network required | Binary NewGRF |
| --- | --- | --- | --- |
| `fixtures.json` | Repository-authored deterministic data | No | No |
| `w02-011-cursor-alpha.spec.json` + `.sha256` | Repository-authored one-sprite source contract | No | Generated only in the W02-011 probe directory |

The W02-011 generator emits one container-v2 GRF with Action 8 and one Action
A replacement of base sprite 0. It is a deterministic transport fixture for a
physical cursor-alpha probe, not a shipped baseset asset or broad NewGRF
coverage. Binary NewGRF loading and rendering coverage remains W28; the JSON
identity cases define the mapped, unmapped and invalid outcomes that those
later fixtures must use.

Its specification labels OpenTTD's `GRFGetSizeOfDataSection` / `CalcGRFMD5Sum`
digest as `production_data_section_md5`; `full_file_md5` and
`full_file_sha256` are complete-file provenance hashes and are not loader
identities.
