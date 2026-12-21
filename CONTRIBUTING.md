# Contributing

Thank you for contributing to this educational Falcon v1.2 (Round 3) C99 implementation.

## Engineering Rules

1. **No placeholders:** `TODO`, `FIXME`, `XXX`, stubs, `#if 0`, empty bodies, mocked crypto, and skipped/disabled tests are rejected by `tools/audit.sh`.
2. **Tests first:** Write failing tests before implementing behavior changes.
3. **Never weaken tests or tolerances:** Fix the underlying code, not the test.
4. **Zero heap, pure C99:** Stick to `-std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off` with zero compiler extensions (`__int128`, AVX2).
5. **Preserve raw evidence:** Never edit existing files under `docs/evidence/`.
6. **Do not commit third-party spec artifacts:** Keep `refs/` and `docs/falcon.txt` out of git.

## Required Checks Before Opening a PR

```bash
make test
make san
make test-params
make interop
make audit-fast
make docs-check
```

For changes touching `src/` or `include/`, also run:

```bash
make test-long
make audit
```

See [docs/REPRODUCE.md](docs/REPRODUCE.md) for platform setup instructions.
