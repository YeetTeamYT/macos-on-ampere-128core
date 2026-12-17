# Malum files for the Altra

The parts of [Project Malum](https://github.com/Cam396/ProjectMalum) this repo builds, plus the Altra target. Nothing here is sent to Malum.

- **Source:** `e7290cadae` on Malum's `main` (2026-12-15), imported byte for byte in its own commit, at the same relative paths.
- **License:** MIT, © 2026 cam396 ([LICENSE](LICENSE)). Our additions here are MIT too.

| File | Status |
|---|---|
| `malum-xlate/malum_el2.c`, `malum-xlate/malum_el2.S` | Modified: `TARGET_ALTRA` added; Pi 5 and QEMU builds stay byte-identical |
| `malum-xlate/malum_handoff.h`, `malum-xlate/pack_altra.py`, `tests/test_pack_altra.py` | New |
| Everything else except this README | Unmodified |

To see our changes to Malum's files, with the submodule checked out:

```bash
diff -r -x __pycache__ third_party/ProjectMalum/malum-xlate malum/malum-xlate | grep -v '^Only in third_party'
```

To run the tests (needs `gcc` on arm64 Linux): `cd malum && python3 -m unittest discover -s tests`.

When importing another file or a newer Malum version, copy it unmodified in its own commit, then change it in the next, and update this page.
