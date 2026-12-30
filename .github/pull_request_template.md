## Summary

<!-- Why this exists. Keep it small: no speculative fallbacks, no dead code. -->

## Test plan

Run the checks this can break:

- [ ] DSP: `./script/test-dsp.sh`, and `./script/test-studio.sh` for `studio/` (or N/A)
- [ ] UI: `UiTestbed --selftest`, and a `--capture` before/after diff for visual changes (or N/A: no `plugin/ui/` change; see `plugin/ui/README.md`)
- [ ] Host validators, if you touched the processor, editor, or plugin wrappers: `./script/validate-plugin.sh` ([pluginval](https://github.com/Tracktion/pluginval) strictness 10 for VST3/AU, and clap-validator)
- [ ] Host smoke (DAW + format + sample rate), if this is user-visible

If you changed DSP behavior on purpose, update the GoogleTest in the same commit and say why.

## Compatibility

Saved projects and presets depend on these. Leave unchecked only if this does not touch them.

- [ ] AU parameter version hints in `Processor.cpp` are not reused or renumbered
- [ ] The CLAP ID in `plugin/CMakeLists.txt` is unchanged
- [ ] State format is unchanged, or `kStateSchemaVersion` is bumped and the old tree is handled explicitly
- [ ] README / `plugin/docs/` updated if the public build or behavior changed
