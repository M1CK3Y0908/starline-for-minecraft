# AGENTS.md

Instructions for AI coding agents working in this repository.

## Push policy

After finishing the changes of **every** conversation / working session, commit
them and push to the publish repository:

- remote: `origin`
- url: `https://github.com/M1CK3Y0908/starline-for-minecraft`
- branch: `main`

`upstream` points at the original `hy1flyn/Slinky` fork and is read-only for
this project — never push there.

```sh
git add -A
git commit -m "<what changed>"
git push origin main
```

Never force-push. `build/` and `dist/` are gitignored on purpose: they hold
local build output and must stay out of the repository.

## Branching rule

Keep `main` linear and fast-forwardable onto `origin/main`; rebase rather than
merging unrelated histories.

## Builds

- Client DLL: `./build.ps1 -Client` -> `build/cmake/StarlineNative.dll`
- Injector:   `./build.ps1 -Injector` -> `dist/Starline.exe`
- Local injector: `./build.ps1 -Local` -> `dist/StarlineLocal.exe`
- Both:       `./build.ps1`

Toolchain: llvm-mingw (`clang++`; `build.ps1` creates the `clang-cl` /
`lld-link` wrappers it needs), CMake 3.20+, Ninja. No MSVC and no Windows SDK
are required.

## Naming

The product is **Starline**. Do not reintroduce the old names (`Slinky`,
`Mofunox`) anywhere in code, data, file names or documentation.
