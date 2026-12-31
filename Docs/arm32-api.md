# ARM32 mod API comparison

These results cover the upstream-layout integration build. This repository carries the same API fixes in its existing directory layout.

Baseline: Bunny Loader 0.5.17-beta at [2342eed](https://github.com/JonataOliveiraa/Bunny-Loader/commit/2342eed2542410d596bd6425a344dc71ec46b63f). Both builds used the same game reference assemblies. The comparison looks for upstream signatures missing from ARM32. It does not check runtime behavior or the reverse direction.

| Reported by tools/abi | Before | After |
| --- | ---: | ---: |
| Types | 78 | 11 |
| Members | 179 | 21 |
| Total | 257 | 32 |

The final run checked 47,937 public types and 311,521 public or protected members. All 225 differences outside the two layout groups were resolved.

## What changed

- Restore upstream tile, world, framing and vine drawing wrappers. Resolve tile memory through runtime offsets.
- Keep the upstream binary compatibility getters, including the original by-reference shader getter.
- Match the native and managed ARMv7 call frames at 56 words for matrix and projection calls. The ARM64 frame is unchanged.
- Preserve the upstream event name when ARMv7 supports additional overloads. This restores 21 event pairs and their original and hook delegates.

## Layout differences

The raw comparison still exits with a failure. The [exact list](../Tests/ARM32/arm64-layout.txt) contains 11 generated ARM64 return buffers and 21 offset-based fields on GamePadCapabilities, JoystickCapabilities and JoystickState. ARMv7 uses its own value layouts. A mod that directly references those generated names may still need a rebuild. Use the named input properties instead of binding to byte offsets.

## Repeat the check

Use two Release assemblies built from the same game metadata. Pass the upstream DLL first. Run from the repository root.

```sh
dotnet run -c Release --project Tools/abi -- --old "$ARM64_DLL" --new "$ARM32_DLL" --no-hints > abi.log || test "$?" = 1 || exit 1
python3 Tests/ARM32/check-api.py abi.log
```

The checker rejects incomplete reports and unlisted differences. Review any new signature before changing the list.
